// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowRender/GpuDevice.h>

#include <AfterglowRender/GraphProgram.h>

#include <QLoggingCategory>
#include <QScopeGuard>
#include <QVulkanFunctions>
#include <QVersionNumber>
#include <QWindow>
#include <rhi/qrhi.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

Q_LOGGING_CATEGORY(lcGpu, "afterglow.gpu", QtInfoMsg)

namespace AfterglowRender {

namespace {
const QVersionNumber VulkanApi(1, 2);

void combine(std::size_t& seed, std::size_t value) noexcept
{
    seed ^= value + 0x9E3779B97F4A7C15ull + (seed << 6) + (seed >> 2);
}

void combineStyle(std::size_t& seed, const FontStyleSpec& style) noexcept
{
    combine(seed, std::hash<std::string>{}(style.family));
    combine(seed, std::hash<float>{}(style.weight));
    combine(seed, std::hash<float>{}(style.width));
    combine(seed, std::hash<float>{}(style.slant));
}

/// The size that a font set is made at: a hundredth of a point apart.
float roundedPoints(float points)
{
    return float(std::lround(std::clamp(points, FontSpec::MinPoints, FontSpec::MaxPoints) * 100.0f)) / 100.0f;
}
} // namespace

std::size_t fontSpecHash(const FontSpec& spec) noexcept
{
    std::size_t seed = std::hash<float>{}(spec.sizePoints);
    combineStyle(seed, spec.regular);
    combineStyle(seed, spec.bold);
    combineStyle(seed, spec.italic);
    combineStyle(seed, spec.boldItalic);
    for (const std::string& feature : spec.features)
        combine(seed, std::hash<std::string>{}(feature));
    combine(seed, spec.features.size());
    for (const std::string& family : spec.fallbackFamilies)
        combine(seed, std::hash<std::string>{}(family));
    combine(seed, spec.fallbackFamilies.size());
    for (const SymbolMapEntry& entry : spec.symbolMap) {
        combine(seed, entry.first);
        combine(seed, entry.last);
        combine(seed, std::hash<std::string>{}(entry.family));
    }
    combine(seed, spec.symbolMap.size());
    combine(seed, std::size_t(spec.hinting));
    combine(seed, std::size_t(spec.antialiasing));
    combine(seed, std::hash<float>{}(spec.cellWidthScale));
    combine(seed, std::hash<float>{}(spec.cellHeightScale));
    return seed;
}

std::size_t GpuDevice::FontKeyHash::operator()(const FontKey& key) const noexcept
{
    std::size_t seed = fontSpecHash(key.spec);
    combine(seed, std::size_t(key.dpr));
    return seed;
}

FontResources::FontResources() = default;
FontResources::~FontResources() = default;

bool GpuDevice::vulkanAvailable()
{
    QVulkanInstance instance;
    instance.setApiVersion(VulkanApi);
    if (!instance.create())
        return false;
    std::uint32_t count = 0;
    instance.functions()->vkEnumeratePhysicalDevices(instance.vkInstance(), &count, nullptr);
    return count > 0;
}

GpuDevice::GpuDevice(const FontSpec& fontSpec, QObject* parent)
    : GpuDevice(fontSpec, Backend::Vulkan, parent)
{
}

GpuDevice::GpuDevice(const FontSpec& fontSpec, Backend backend, QObject* parent)
    : QObject(parent)
    , m_backend(backend)
    , m_fontSpec(fontSpec)
{
    m_fontPrune.setSingleShot(true);
    connect(&m_fontPrune, &QTimer::timeout, this, [this] {
        pruneFonts();
    });
    m_recoveryTimer.setSingleShot(true);
    connect(&m_recoveryTimer, &QTimer::timeout, this, &GpuDevice::attemptRecovery);
    if (m_backend == Backend::Vulkan) {
        m_vulkan.setApiVersion(VulkanApi);
        // QRhi can select Wayland surface color spaces that require instance
        // extensions. QVulkanInstance filters out extensions the loader lacks.
        m_vulkan.setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
        if (qEnvironmentVariableIntValue("AFTERGLOW_VULKAN_VALIDATION")) {
            m_vulkan.setLayers({"VK_LAYER_KHRONOS_validation"});
        }
        if (!m_vulkan.create()) {
            throw std::runtime_error("failed to create the Vulkan instance");
        }
    }
}

GpuDevice::~GpuDevice()
{
    m_recoveryTimer.stop();
    m_fontPrune.stop();
    // Every GPU resource goes before the QRhi that made it.
    releaseGpuResources();
    m_fonts.clear();
}

void GpuDevice::releaseGpuResources()
{
    // Keep FontSet and GlyphCache CPU state alive so windows keep valid
    // FontResources* references and metrics. prepareAtlases() re-uploads each
    // existing page onto the recreated QRhi.
    for (auto& [key, res] : m_fonts) {
        res->grayTextures.clear();
        res->colorTextures.clear();
        res->textureGeneration = ++m_textureSerial;
    }
    m_imageTextures.clear();
    m_audioTexture.reset();
    m_audioDirty = true;
    m_imageSampler.reset();
    m_sampler.reset();
    releaseWakeMemory();
    m_graphCaps = {.storagePerPass = 0, .compute = false};
    m_rhi.reset();
}

void GpuDevice::createWakeMemory()
{
    if (!m_rhi || m_rhi->backend() != QRhi::Vulkan)
        return;
    // An integrated GPU's memory is the system's: the CPU waits for nothing.
    const auto* handles = static_cast<const QRhiVulkanNativeHandles*>(m_rhi->nativeHandles());
    if (!handles || !handles->dev || !handles->physDev)
        return;
    QVulkanFunctions* functions = m_vulkan.functions();
    VkPhysicalDeviceProperties properties{};
    functions->vkGetPhysicalDeviceProperties(handles->physDev, &properties);
    if (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
        return;
    VkPhysicalDeviceMemoryProperties memory{};
    functions->vkGetPhysicalDeviceMemoryProperties(handles->physDev, &memory);
    // The memory that QRhi's dynamic buffers take on such a device.
    constexpr VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
        | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    std::uint32_t type = memory.memoryTypeCount;
    for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if ((memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
            type = i;
            break;
        }
    }
    if (type == memory.memoryTypeCount)
        return;
    QVulkanDeviceFunctions* device = m_vulkan.deviceFunctions(handles->dev);
    // The smallest allocation that a driver hands out is a page.
    constexpr VkDeviceSize size = 4096;
    const VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, size, type};
    if (device->vkAllocateMemory(handles->dev, &info, nullptr, &m_wakeMemory) != VK_SUCCESS) {
        m_wakeMemory = VK_NULL_HANDLE;
        return;
    }
    void* mapped = nullptr;
    if (device->vkMapMemory(handles->dev, m_wakeMemory, 0, size, 0, &mapped) != VK_SUCCESS) {
        device->vkFreeMemory(handles->dev, m_wakeMemory, nullptr);
        m_wakeMemory = VK_NULL_HANDLE;
        return;
    }
    m_wakeWord = static_cast<volatile std::uint32_t*>(mapped);
}

void GpuDevice::readGraphLimits()
{
    m_graphCaps = {.storagePerPass = 0, .compute = false};
    if (!m_rhi)
        return;
    m_graphCaps.compute = m_rhi->isFeatureSupported(QRhi::Compute);
    if (m_graphCaps.compute) {
        const auto limit = [this](QRhi::ResourceLimit which, std::uint32_t most) {
            return std::uint32_t(std::clamp<int>(m_rhi->resourceLimit(which), 0, int(most)));
        };
        m_graphCaps.localSize = limit(QRhi::MaxThreadsPerThreadGroup, GraphLimits::LocalSize);
        m_graphCaps.localSizeAxes = {limit(QRhi::MaxThreadGroupX, GraphLimits::LocalSize),
                                     limit(QRhi::MaxThreadGroupY, GraphLimits::LocalSize),
                                     limit(QRhi::MaxThreadGroupZ, GraphLimits::LocalSize)};
        m_graphCaps.groups = limit(QRhi::MaxThreadGroupsPerDimension, GraphLimits::Groups);
    }
    if (m_rhi->backend() != QRhi::Vulkan) {
        m_graphCaps.storagePerPass = GraphLimits::StoragePerPass;
        return;
    }
    // QRhi gives no count of storage buffers for each stage: Vulkan's is at
    // least 4, and every pass of a graph binds the pane cards beside its own.
    const auto* handles = static_cast<const QRhiVulkanNativeHandles*>(m_rhi->nativeHandles());
    if (!handles || !handles->physDev)
        return;
    VkPhysicalDeviceProperties properties{};
    m_vulkan.functions()->vkGetPhysicalDeviceProperties(handles->physDev, &properties);
    const std::uint32_t perStage = properties.limits.maxPerStageDescriptorStorageBuffers;
    m_graphCaps.storagePerPass =
        perStage > 0 ? int(std::min<std::uint32_t>(perStage - 1, GraphLimits::StoragePerPass)) : 0;
}

void GpuDevice::releaseWakeMemory()
{
    if (!m_wakeMemory)
        return;
    if (m_rhi && m_rhi->backend() == QRhi::Vulkan) {
        const auto* handles = static_cast<const QRhiVulkanNativeHandles*>(m_rhi->nativeHandles());
        if (handles && handles->dev) {
            if (QVulkanDeviceFunctions* device = m_vulkan.deviceFunctions(handles->dev)) {
                device->vkUnmapMemory(handles->dev, m_wakeMemory);
                device->vkFreeMemory(handles->dev, m_wakeMemory, nullptr);
            }
        }
    }
    m_wakeMemory = VK_NULL_HANDLE;
    m_wakeWord = nullptr;
}

void GpuDevice::setAudioSpectrum(std::span<const float> spectrum)
{
    std::array<float, AudioBars> next{};
    const int size = spectrum.size() == AudioBars ? AudioBars : 0;
    for (int i = 0; i < size; ++i) {
        next[i] = std::isfinite(spectrum[i]) ? std::clamp(spectrum[i], 0.0f, 1.0f) : 0.0f;
    }
    if (next == m_audioSpectrum && size == m_audioSize) {
        return;
    }
    m_audioSpectrum = next;
    m_audioSize = size;
    // RMS bands preserve narrow transients without a single-bin peak flicker.
    const auto rms = [&next](int begin, int end) {
        float energy = 0;
        for (int i = begin; i < end; ++i) {
            energy += next[i] * next[i];
        }
        return std::sqrt(energy / float(end - begin));
    };
    m_audioLevels = {rms(0, 20), rms(20, 48), rms(48, 64), rms(0, 64)};
    m_audioDirty = true;
    Q_EMIT audioChanged();
}

void GpuDevice::prepareAudio(QRhiResourceUpdateBatch* updates)
{
    if (!m_audioTexture) {
        m_audioTexture.reset(m_rhi->newTexture(QRhiTexture::R32F, QSize(AudioBars, 1)));
        if (!m_audioTexture->create()) {
            throw std::runtime_error("failed to create the audio spectrum texture");
        }
        m_audioDirty = true;
    }
    if (m_audioDirty) {
        const QByteArray bytes(reinterpret_cast<const char*>(m_audioSpectrum.data()), sizeof(m_audioSpectrum));
        updates->uploadTexture(m_audioTexture.get(),
                               QRhiTextureUploadDescription(
                                   {QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(bytes))}));
        m_audioDirty = false;
    }
}

bool GpuDevice::createRhiAndResources(QWindow* window)
{
    std::unique_ptr<QRhi> created;
    if (m_rhiFactory) {
        created = m_rhiFactory(window);
    } else if (m_backend == Backend::Null) {
        QRhiNullInitParams params;
        created.reset(QRhi::create(QRhi::Null, &params));
    } else {
        QRhiVulkanInitParams params;
        params.inst = &m_vulkan;
        params.window = window;
        created.reset(QRhi::create(QRhi::Vulkan, &params, QRhi::EnableTimestamps));
    }
    if (!created) {
        return false;
    }
    m_rhi = std::move(created);
    if (m_rhi->backend() == QRhi::Vulkan) {
        qCInfo(lcGpu) << "Vulkan device:" << m_rhi->driverInfo().deviceName;
        createWakeMemory();
    }
    readGraphLimits();

    m_sampler.reset(m_rhi->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None,
                                      QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
    if (!m_sampler || !m_sampler->create()) {
        releaseGpuResources();
        return false;
    }
    m_imageSampler.reset(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                           QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
    if (!m_imageSampler || !m_imageSampler->create()) {
        releaseGpuResources();
        return false;
    }
    return true;
}

QWindow* GpuDevice::pickRecoveryWindow(QWindow* preferred)
{
    if (preferred) {
        return preferred;
    }
    if (m_lastWindow) {
        return m_lastWindow.data();
    }
    std::erase_if(m_windows, [](const QPointer<QWindow>& w) {
        return w.isNull();
    });
    return m_windows.empty() ? nullptr : m_windows.front().data();
}

void GpuDevice::registerWindow(QWindow* window)
{
    if (!window) {
        return;
    }
    std::erase_if(m_windows, [](const QPointer<QWindow>& w) {
        return w.isNull();
    });
    if (!std::ranges::contains(m_windows, QPointer<QWindow>(window))) {
        m_windows.emplace_back(window);
    }
}

void GpuDevice::unregisterWindow(QWindow* window)
{
    if (!window) {
        return;
    }
    std::erase_if(m_windows, [window](const QPointer<QWindow>& w) {
        return w.isNull() || w.data() == window;
    });
    if (m_lastWindow == window) {
        m_lastWindow = nullptr;
    }
}

void GpuDevice::setRecoveryBackoffForTest(std::vector<int> delaysMs)
{
    m_recoveryBackoff = std::move(delaysMs);
}

void GpuDevice::setRhiFactoryForTest(RhiFactory factory)
{
    m_rhiFactory = std::move(factory);
}

QRhi* GpuDevice::rhi(QWindow* window)
{
    if (window) {
        m_lastWindow = window;
    }
    if (m_rhi) {
        return m_rhi.get();
    }
    // While recovering from or after a fatal device loss, return null instead
    // of throwing or bypassing the recovery backoff timer.
    if (m_recoveryState != RecoveryState::Ready) {
        return nullptr;
    }
    if (!createRhiAndResources(window)) {
        throw std::runtime_error(m_backend == Backend::Null ? "failed to create the Null RHI device"
                                                            : "failed to create the Vulkan device");
    }
    ++m_deviceGeneration;
    return m_rhi.get();
}

void GpuDevice::notifyDeviceLost(QWindow* window)
{
    if (window) {
        m_lastWindow = window;
    }
    if (m_inReset || m_recoveryState == RecoveryState::Recovering || m_recoveryState == RecoveryState::Failed) {
        return;
    }
    qCWarning(lcGpu) << "GPU device lost. Releasing GPU resources and starting recovery";
    m_recoveryState = RecoveryState::Recovering;
    m_recoveryAttempt = 0;
    m_recoveryTimer.stop();

    {
        m_inReset = true;
        const auto resetGuard = qScopeGuard([this] {
            m_inReset = false;
        });
        Q_EMIT deviceAboutToReset();
        releaseGpuResources();
    }

    attemptRecovery();
}

bool GpuDevice::recreate(QWindow* window)
{
    if (window) {
        m_lastWindow = window;
    }
    if (m_inReset) {
        return false;
    }
    m_recoveryTimer.stop();
    if (m_rhi) {
        m_inReset = true;
        const auto resetGuard = qScopeGuard([this] {
            m_inReset = false;
        });
        Q_EMIT deviceAboutToReset();
        releaseGpuResources();
    }
    if (!createRhiAndResources(pickRecoveryWindow(nullptr))) {
        if (m_recoveryState != RecoveryState::Recovering) {
            m_recoveryState = RecoveryState::Recovering;
            m_recoveryAttempt = 0;
        }
        scheduleRecoveryRetryOrFail();
        return false;
    }
    m_recoveryState = RecoveryState::Ready;
    m_recoveryAttempt = 0;
    ++m_deviceGeneration;
    qCInfo(lcGpu) << "GPU device recreated, generation" << m_deviceGeneration;
    Q_EMIT deviceRecreated();
    return true;
}

void GpuDevice::scheduleRecoveryRetryOrFail()
{
    if (m_recoveryAttempt < m_recoveryBackoff.size()) {
        const int delayMs = m_recoveryBackoff[m_recoveryAttempt++];
        qCWarning(lcGpu) << "GPU device recreation attempt" << m_recoveryAttempt << "failed. Retrying in" << delayMs
                         << "ms";
        m_recoveryTimer.start(delayMs);
        return;
    }
    m_recoveryState = RecoveryState::Failed;
    m_recoveryTimer.stop();
    qCCritical(lcGpu) << "GPU device recovery failed after" << (m_recoveryAttempt + 1)
                      << "attempts. Stopping recovery retries";
    Q_EMIT deviceRecoveryFailed();
}

void GpuDevice::attemptRecovery()
{
    if (m_recoveryState != RecoveryState::Recovering || m_inReset) {
        return;
    }
    if (createRhiAndResources(pickRecoveryWindow(nullptr))) {
        const std::size_t retries = m_recoveryAttempt;
        m_recoveryState = RecoveryState::Ready;
        m_recoveryAttempt = 0;
        m_recoveryTimer.stop();
        ++m_deviceGeneration;
        if (retries == 0) {
            qCInfo(lcGpu) << "GPU device recovered immediately, generation" << m_deviceGeneration;
        } else {
            qCInfo(lcGpu) << "GPU device recovered after" << retries
                          << (retries == 1 ? "retry, generation" : "retries, generation") << m_deviceGeneration;
        }
        Q_EMIT deviceRecreated();
        return;
    }
    scheduleRecoveryRetryOrFail();
}

QRhiTexture* GpuDevice::imageTexture(const AfterglowVt::FramePtr& frame, QRhiResourceUpdateBatch* updates,
                                     std::uint64_t& serial)
{
    auto it = m_imageTextures.find(frame.get());
    // The address alone could belong to a freed frame: check it is the same one.
    if (it != m_imageTextures.end() && it->second.frame.lock() != frame) {
        m_imageTextures.erase(it);
        it = m_imageTextures.end();
    }

    if (frame->liveSource) {
        const std::uint64_t liveGen = frame->liveSource->generation();
        if (liveGen == 0) {
            return nullptr;
        }
        if (it != m_imageTextures.end() && it->second.liveGeneration == liveGen) {
            serial = it->second.serial;
            return it->second.texture.get();
        }
        AfterglowVt::LiveImageSource::Snapshot snap = frame->liveSource->acquireLatest();
        if (snap.generation == 0) {
            if (snap.frameId != 0) {
                frame->liveSource->onFrameConsumed(snap.frameId);
            }
            return nullptr;
        }
        if (!snap.rgba || snap.width == 0 || snap.height == 0
            || std::uint64_t(snap.stride) < std::uint64_t(snap.width) * 4u
            || snap.stride > std::uint32_t(std::numeric_limits<int>::max())) {
            if (snap.frameId != 0) {
                frame->liveSource->onFrameConsumed(snap.frameId);
            }
            if (it != m_imageTextures.end() && it->second.texture) {
                serial = it->second.serial;
                return it->second.texture.get();
            }
            return nullptr;
        }
        const int limit = m_rhi->resourceLimit(QRhi::TextureSizeMax);
        if (limit <= 0 || snap.width > std::uint32_t(limit) || snap.height > std::uint32_t(limit)) {
            if (snap.frameId != 0) {
                frame->liveSource->onFrameConsumed(snap.frameId);
            }
            if (!std::exchange(m_imageLimitWarned, true)) {
                qCWarning(lcGpu) << "A live video frame of" << snap.width << "x" << snap.height
                                 << "does not fit on the GPU (limit" << limit << "pixels); it is not drawn";
            }
            return nullptr;
        }
        const QSize size(int(snap.width), int(snap.height));
        struct LiveUploadCleanup
        {
            std::shared_ptr<AfterglowVt::LiveImageSource> source;
            std::shared_ptr<const void> mappingKeepAlive;
            std::uint64_t frameId = 0;
        };
        auto cleanupBox = std::make_unique<LiveUploadCleanup>(
            LiveUploadCleanup{frame->liveSource, std::move(snap.mappingKeepAlive), snap.frameId});
        QImage img(
            snap.rgba, size.width(), size.height(), qsizetype(snap.stride), QImage::Format_RGBA8888,
            [](void* info) {
                std::unique_ptr<LiveUploadCleanup> box(static_cast<LiveUploadCleanup*>(info));
                box->mappingKeepAlive.reset();
                if (box->source && box->frameId != 0) {
                    box->source->onFrameConsumed(box->frameId);
                }
            },
            cleanupBox.get());
        if (img.isNull()) {
            cleanupBox->mappingKeepAlive.reset();
            if (cleanupBox->source && cleanupBox->frameId != 0) {
                cleanupBox->source->onFrameConsumed(cleanupBox->frameId);
            }
            if (it != m_imageTextures.end() && it->second.texture) {
                serial = it->second.serial;
                return it->second.texture.get();
            }
            return nullptr;
        }
        // Ownership transferred to img's cleanup callback.
        cleanupBox.release();

        if (it != m_imageTextures.end() && it->second.texture && it->second.texture->pixelSize() == size) {
            updates->uploadTexture(it->second.texture.get(), img);
            it->second.liveGeneration = snap.generation;
            serial = it->second.serial;
            return it->second.texture.get();
        }
        std::unique_ptr<QRhiTexture> created(m_rhi->newTexture(QRhiTexture::RGBA8, size));
        if (!created || !created->create()) {
            return nullptr;
        }
        QRhiTexture* tex = created.get();
        updates->uploadTexture(tex, img);
        ImageTexture entry{frame, std::move(created), ++m_textureSerial, snap.generation};
        serial = entry.serial;
        m_imageTextures.insert_or_assign(frame.get(), std::move(entry));
        return tex;
    }

    if (it != m_imageTextures.end()) {
        serial = it->second.serial;
        return it->second.texture.get();
    }
    // Only whole RGBA frames reach the GPU: the snapshot colors indexed ones.
    if (frame->indexed() || frame->width == 0 || frame->height == 0
        || frame->rgba.size() != std::size_t(frame->width) * frame->height * 4) {
        if (!std::exchange(m_imageFormatWarned, true))
            qCWarning(lcGpu) << "An image frame of" << frame->width << "x" << frame->height
                             << "pixels has no whole RGBA data; it is not drawn";
        return nullptr;
    }
    const QSize size(int(frame->width), int(frame->height));
    const int limit = m_rhi->resourceLimit(QRhi::TextureSizeMax);
    std::unique_ptr<QRhiTexture> created;
    if (size.width() <= limit && size.height() <= limit) {
        created.reset(m_rhi->newTexture(QRhiTexture::RGBA8, size));
        if (!created->create())
            created.reset();
    }
    if (!created) {
        if (!std::exchange(m_imageLimitWarned, true))
            qCWarning(lcGpu) << "An image of" << size << "does not fit on the GPU (limit" << limit
                             << "pixels); it is not drawn";
        return nullptr;
    }
    QRhiTexture* tex = created.get();
    const QImage img(frame->rgba.data(), size.width(), size.height(), size.width() * 4, QImage::Format_RGBA8888);
    updates->uploadTexture(tex, img);
    ImageTexture entry{frame, std::move(created), ++m_textureSerial};
    serial = entry.serial;
    m_imageTextures.emplace(frame.get(), std::move(entry));
    return tex;
}

void GpuDevice::pruneUnused()
{
    pruneFonts();
    // QRhi defers the native release until in-flight frames are done with it.
    for (auto it = m_imageTextures.begin(); it != m_imageTextures.end();) {
        if (it->second.frame.expired()) {
            it = m_imageTextures.erase(it);
        } else {
            ++it;
        }
    }
}

FontResources& GpuDevice::fontResources(double devicePixelRatio, const FontSpec& spec)
{
    FontKey key{int(std::lround(devicePixelRatio * 100.0)), spec};
    key.spec.sizePoints = roundedPoints(spec.sizePoints);
    // Gamma is read per frame (the grid's uniforms): it makes no set.
    key.spec.gamma = 1.0f;
    auto found = m_fonts.find(key);
    if (found == m_fonts.end()) {
        // Stored only once the fonts loaded: a throw leaves no half-made entry.
        auto made = std::make_unique<FontResources>();
        made->fonts = std::make_unique<FontSet>(key.spec, devicePixelRatio);
        made->lastUsed = std::chrono::steady_clock::now();
        found = m_fonts.emplace(std::move(key), std::move(made)).first;
        // A set that nobody holds goes after its time, also unasked.
        schedulePrune();
    }
    found->second->lastUsed = std::chrono::steady_clock::now();
    return *found->second;
}

void GpuDevice::holdFonts(FontResources& res) noexcept
{
    ++res.holders;
}

void GpuDevice::releaseFonts(FontResources& res)
{
    res.lastUsed = std::chrono::steady_clock::now();
    if (--res.holders <= 0) {
        res.holders = 0;
        schedulePrune();
    }
}

void GpuDevice::setFontsUnusedFor(std::chrono::milliseconds unusedFor)
{
    m_fontsUnusedFor = unusedFor;
    schedulePrune();
}

void GpuDevice::schedulePrune()
{
    // The first set to go decides when the timer fires; pruneFonts() sets it
    // again for the next.
    const auto now = std::chrono::steady_clock::now();
    std::optional<std::chrono::steady_clock::time_point> next;
    for (const auto& [key, res] : m_fonts) {
        if (res->holders > 0)
            continue;
        const auto due = res->lastUsed + m_fontsUnusedFor;
        if (!next || due < *next)
            next = due;
    }
    if (!next) {
        m_fontPrune.stop();
        return;
    }
    const auto wait = std::chrono::ceil<std::chrono::milliseconds>(
        std::max(*next - now, std::chrono::steady_clock::duration::zero()));
    // A little later than the time, so that the set is past it.
    m_fontPrune.start(wait + std::chrono::milliseconds(10));
}

void GpuDevice::pruneFonts(std::chrono::steady_clock::time_point now)
{
    // Sets that no window draws with any more: a window that closed, moved
    // to another screen or took another font.
    bool freed = false;
    for (auto it = m_fonts.begin(); it != m_fonts.end();) {
        if (it->second->holders <= 0 && now - it->second->lastUsed >= m_fontsUnusedFor) {
            it = m_fonts.erase(it);
            freed = true;
        } else {
            ++it;
        }
    }
    if (freed || !m_fontPrune.isActive())
        schedulePrune();
}

void GpuDevice::prepareAtlases(FontResources& res, QRhiResourceUpdateBatch* updates)
{
    auto upload = [&](bool color) {
        auto& textures = color ? res.colorTextures : res.grayTextures;
        const auto count = color ? res.glyphs.colorPageCount() : res.glyphs.grayPageCount();
        while (textures.size() > count) {
            textures.pop_back();
            res.textureGeneration = ++m_textureSerial;
        }
        textures.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            auto& page = color ? res.glyphs.colorPage(i) : res.glyphs.grayPage(i);
            auto& texture = textures[i];
            const QSize size = page.image().size();
            if (!texture || texture->pixelSize() != size) {
                texture.reset(m_rhi->newTexture(color ? QRhiTexture::BGRA8 : QRhiTexture::R8, size));
                if (!texture->create())
                    throw std::runtime_error("glyph atlas GPU allocation failed");
                res.textureGeneration = ++m_textureSerial;
                page.markDirty(page.image().rect());
            }
            const std::vector<QRect> dirty = page.takeDirty();
            if (dirty.empty())
                continue;
            // One entry per new region, not their bounding box across shelves.
            // Each entry carries an image of its region only: QRhi reserves
            // staging memory for an entry's whole source image, so 32 entries
            // over a 4096 px color page would ask for 2 GiB.
            std::vector<QRhiTextureUploadEntry> entries;
            entries.reserve(dirty.size());
            for (const QRect& rect : dirty) {
                QRhiTextureSubresourceUploadDescription sub(rect == page.image().rect() ? page.image()
                                                                                        : page.image().copy(rect));
                sub.setDestinationTopLeft(rect.topLeft());
                entries.emplace_back(0, 0, sub);
            }
            QRhiTextureUploadDescription description;
            description.setEntries(entries.begin(), entries.end());
            updates->uploadTexture(texture.get(), description);
        }
    };
    upload(false);
    upload(true);
}

void GpuDevice::setFontSpec(const FontSpec& spec)
{
    const bool gammaSame = spec.gamma == m_fontSpec.gamma || (std::isnan(spec.gamma) && std::isnan(m_fontSpec.gamma));
    FontSpec sameGamma = spec;
    sameGamma.gamma = m_fontSpec.gamma;
    if (sameGamma == m_fontSpec && gammaSame)
        return;
    // The sets of the old font stay while windows draw with them: QRhi
    // defers the release of their textures until in-flight frames are done.
    if (sameGamma != m_fontSpec)
        ++m_fontSerial;
    m_fontSpec = spec;
    Q_EMIT fontsChanged();
}

void GpuDevice::adjustFontSize(float deltaPoints)
{
    FontSpec spec = m_fontSpec;
    spec.sizePoints = std::clamp(spec.sizePoints + deltaPoints, FontSpec::MinPoints, FontSpec::MaxPoints);
    if (spec.sizePoints != m_fontSpec.sizePoints) {
        setFontSpec(spec);
    }
}

} // namespace AfterglowRender
