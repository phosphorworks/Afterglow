// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <AfterglowRender/FontSet.h>
#include <AfterglowRender/GlyphCache.h>
#include <AfterglowRender/GraphMemory.h>
#include <AfterglowRender/GraphProgram.h>
#include <AfterglowRender/GraphTimePolicy.h>
#include <AfterglowRender/afterglowrender_export.h>

#include <AfterglowVt/Graphics.h>

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVulkanInstance>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

class QRhi;
class QRhiResourceUpdateBatch;
class QRhiTexture;
class QRhiSampler;
class QWindow;

namespace AfterglowRender {

/// Fonts, glyph cache and atlas textures for one device pixel ratio.
struct FontResources
{
    FontResources();
    ~FontResources();

    std::unique_ptr<FontSet> fonts;
    GlyphCache glyphs;
    std::vector<std::unique_ptr<QRhiTexture>> grayTextures, colorTextures;
    /// Changes whenever a texture object is replaced; bindings must be rebuilt.
    /// Unique across all FontResources, so a reused address never aliases.
    std::uint64_t textureGeneration = 0;
    /// When a window last asked for these resources, or let them go.
    std::chrono::steady_clock::time_point lastUsed;
    /// The windows that draw with these resources now (GpuDevice::holdFonts()).
    int holders = 0;
};

/// The font of a FontSpec without its gamma, which is only a shader input:
/// two specs that differ only in gamma share their font resources.
AFTERGLOWRENDER_EXPORT std::size_t fontSpecHash(const FontSpec& spec) noexcept;

/// The single GPU context of the application: one Vulkan instance, one QRhi
/// device, and the font and glyph resources every window and pane shares.
/// Construct after QGuiApplication, destroy after every window.
class AFTERGLOWRENDER_EXPORT GpuDevice : public QObject
{
    Q_OBJECT

public:
    enum class Backend {
        Vulkan,
        Null,
    };
    enum class RecoveryState {
        Ready,
        Recovering,
        Failed,
    };

    explicit GpuDevice(const FontSpec& fontSpec, QObject* parent = nullptr);
    GpuDevice(const FontSpec& fontSpec, Backend backend, QObject* parent = nullptr);
    ~GpuDevice() override;

    Backend backend() const noexcept
    {
        return m_backend;
    }
    RecoveryState recoveryState() const noexcept
    {
        return m_recoveryState;
    }
    /// Bumped each time a QRhi device is created (initial creation and each recovery).
    std::uint64_t deviceGeneration() const noexcept
    {
        return m_deviceGeneration;
    }

    /// Whether the machine has Vulkan: an instance of the API version this
    /// device asks for can be made, and it lists a physical device. The
    /// device's own API version is not checked. A caller that could not make
    /// a device uses it to tell a machine without Vulkan (a test skips) from
    /// a device that failed (a test fails). Call it after QGuiApplication:
    /// QVulkanInstance needs the platform plugin.
    static bool vulkanAvailable();

    QVulkanInstance* vulkanInstance() noexcept
    {
        return m_backend == Backend::Vulkan ? &m_vulkan : nullptr;
    }
    /// The shared device, created on first use. @p window picks a queue that
    /// can present to it. Returns null while recovering from or after a fatal
    /// device loss.
    QRhi* rhi(QWindow* window);
    QRhi* rhi() const noexcept
    {
        return m_rhi.get();
    }
    /// Reports that the active QRhi device is lost (QRhi::FrameOpDeviceLost).
    /// Tears down attached renderers, chrome layers, and device GPU resources
    /// in strict dependency order. Recreates QRhi immediately, or uses a
    /// bounded backoff timer while the GPU resets.
    void notifyDeviceLost(QWindow* window = nullptr);
    /// Tears down and recreates QRhi immediately. Returns true on success.
    [[nodiscard]] bool recreate(QWindow* window = nullptr);
    /// Tracks live windows so recovery can pick a surviving window if the
    /// triggering window closed while waiting for the GPU reset.
    void registerWindow(QWindow* window);
    void unregisterWindow(QWindow* window);

    /// Default retry delays in milliseconds after the immediate recreate()
    /// attempt fails during GPU reset: 100 ms, 250 ms, 500 ms, 1 s, 1 s, 2 s.
    static constexpr std::array<int, 6> DefaultRecoveryBackoffMs{100, 250, 500, 1000, 1000, 2000};
    /// For the tests: overrides the retry delays (empty = no retries after the immediate attempt).
    void setRecoveryBackoffForTest(std::vector<int> delaysMs);
    using RhiFactory = std::move_only_function<std::unique_ptr<QRhi>(QWindow*)>;
    /// For the tests: overrides QRhi creation (return null to simulate a failed creation).
    void setRhiFactoryForTest(RhiFactory factory);
    bool recoveryTimerActive() const noexcept
    {
        return m_recoveryTimer.isActive();
    }
    QRhiSampler* atlasSampler() const noexcept
    {
        return m_sampler.get();
    }
    /// Starts to wake the memory of a discrete GPU for a frame that is on
    /// its way. A frame writes its vertices to video memory (QRhi's dynamic
    /// buffers), and after some idle time the first write of the CPU there
    /// waits until that memory is awake, about 0.3 ms on a Radeon RX 9070.
    /// This one write goes as soon as a frame is asked for, so that the
    /// wake overlaps the frame's preparation. It is a write only: a read
    /// would wait for the wake. Nothing when the device has no such memory.
    void wakeMemory() noexcept
    {
        if (m_wakeWord)
            *m_wakeWord = ++m_wakeCount;
    }
    /// Whether wakeMemory() writes: a discrete GPU with host-visible video memory.
    bool wakesMemory() const noexcept
    {
        return m_wakeWord != nullptr;
    }

    /// The resources of @p spec at @p devicePixelRatio, made on first use.
    /// Each different font (the spec without its gamma, with its size
    /// rounded to a hundredth of a point) has a set of its own, so windows
    /// can show different fonts. A window holds the set that it draws with
    /// (holdFonts()); a set that no window holds is freed
    /// fontsUnusedFor() after its last use, also when no window draws a
    /// frame. A window compares FontSet::identity(), not the address, to
    /// see that its set changed.
    FontResources& fontResources(double devicePixelRatio, const FontSpec& spec);
    /// fontResources() of fontSpec(), for a renderer with no font of its own.
    FontResources& fontResources(double devicePixelRatio)
    {
        return fontResources(devicePixelRatio, m_fontSpec);
    }
    /// A window draws with @p res now, and lets it go later with
    /// releaseFonts(). A held set is never freed.
    void holdFonts(FontResources& res) noexcept;
    void releaseFonts(FontResources& res);
    static constexpr std::chrono::seconds FontResourcesUnusedFor{30};
    std::chrono::milliseconds fontsUnusedFor() const noexcept
    {
        return m_fontsUnusedFor;
    }
    /// For the tests: a shorter time than FontResourcesUnusedFor.
    void setFontsUnusedFor(std::chrono::milliseconds unusedFor);
    /// Frees each set that no window holds and that nothing used in
    /// fontsUnusedFor() before @p now.
    void pruneFonts(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    /// The font sets that exist now, held or not.
    std::size_t fontSetCount() const noexcept
    {
        return m_fonts.size();
    }
    /// Creates or grows the atlas textures and records pending glyph uploads.
    void prepareAtlases(FontResources& res, QRhiResourceUpdateBatch* updates);

    /// Texture for an image frame, uploaded on first use and shared by every
    /// window. @p serial receives an id that changes if the texture is replaced.
    /// For a frame backed by a LiveImageSource, reuses one texture across
    /// generation updates while keeping @p serial stable unless the dimensions
    /// change, and returns null before the first frame (generation 0).
    /// Null when the frame is larger than the GPU allows, the texture cannot
    /// be made, or the frame has no whole RGBA data (an indexed frame that the
    /// snapshot did not color): the image is not drawn.
    QRhiTexture* imageTexture(const AfterglowVt::FramePtr& frame, QRhiResourceUpdateBatch* updates,
                              std::uint64_t& serial);
    QRhiSampler* imageSampler() const noexcept
    {
        return m_imageSampler.get();
    }
    /// Releases textures of frames nobody references any more, and font
    /// resources no window uses (pruneFonts()). Call once per frame.
    void pruneUnused();

    const FontSpec& fontSpec() const noexcept
    {
        return m_fontSpec;
    }
    /// The font of a renderer with no font of its own, and in the
    /// application the font of all windows, whose size font_bigger_all
    /// changes. Emits fontsChanged() only for a change. The sets of the
    /// font before stay until no window uses them.
    void setFontSpec(const FontSpec& spec);
    void adjustFontSize(float deltaPoints);
    /// Changes with each change of fontSpec() in more than its gamma.
    std::uint64_t fontSerial() const noexcept
    {
        return m_fontSerial;
    }

    /// The GPU memory of the render graphs of every window: their targets,
    /// and their storage buffers with the staging copies of Qt
    /// (GraphProgram::memory()). One limit for the process.
    GraphMemory& graphMemory() noexcept
    {
        return m_graphMemory;
    }
    /// The storage buffers that one graph pass may read on this device: its
    /// count for each stage, less the pane cards, at most 4
    /// (GraphLimits::StoragePerPass). 0 before the device exists.
    int graphStoragePerPass() const noexcept
    {
        return m_graphCaps.storagePerPass;
    }
    /// What graphs can have on this device: the storage count above, and the
    /// compute limits (QRhi::resourceLimit()). compute is false before the
    /// device exists, on a device without compute, and while
    /// setGraphCompute() turns it off.
    GraphCaps graphCaps() const noexcept
    {
        GraphCaps caps = m_graphCaps;
        caps.compute = caps.compute && m_graphCompute;
        return caps;
    }
    /// Shaders.compute: false keeps every graph with a compute pass from
    /// running, for a GPU or a driver whose compute is slow or broken.
    void setGraphCompute(bool on) noexcept
    {
        m_graphCompute = on;
    }
    /// The GPU time that the script graphs of each window may take
    /// (Scripts.graphGpuBudget and Scripts.graphGpuFrameLimit).
    const GraphTimeLimits& graphTimeLimits() const noexcept
    {
        return m_graphTimeLimits;
    }
    void setGraphTimeLimits(const GraphTimeLimits& limits) noexcept
    {
        m_graphTimeLimits = limits;
    }

    /// Mono, low-to-high logarithmic spectrum (50 Hz–10 kHz), 64 bars.
    static constexpr int AudioBars = 64;
    void setAudioSpectrum(std::span<const float> spectrum);
    void prepareAudio(QRhiResourceUpdateBatch* updates);
    QRhiTexture* audioTexture() const noexcept
    {
        return m_audioTexture.get();
    }
    const std::array<float, 4>& audioLevels() const noexcept
    {
        return m_audioLevels;
    }
    int audioSpectrumSize() const noexcept
    {
        return m_audioSize;
    }

Q_SIGNALS:
    void audioChanged();
    void fontsChanged();
    /// Emitted synchronously before GpuDevice releases its own GPU resources
    /// and destroys the current QRhi. Attached renderers and chrome layers
    /// must release every QRhi resource in their slots.
    void deviceAboutToReset();
    /// Emitted after GpuDevice creates a new QRhi and shared GPU resources.
    /// Open windows schedule a new frame to rebuild their swapchains.
    void deviceRecreated();
    /// Emitted when all bounded device-loss recovery retries are exhausted.
    void deviceRecoveryFailed();

private:
    void createWakeMemory();
    void readGraphLimits();
    void releaseWakeMemory();
    void releaseGpuResources();
    bool createRhiAndResources(QWindow* window);
    void scheduleRecoveryRetryOrFail();
    void attemptRecovery();
    QWindow* pickRecoveryWindow(QWindow* preferred);

    Backend m_backend = Backend::Vulkan;
    RecoveryState m_recoveryState = RecoveryState::Ready;
    bool m_inReset = false;
    std::uint64_t m_deviceGeneration = 0;
    std::size_t m_recoveryAttempt = 0;
    std::vector<int> m_recoveryBackoff{DefaultRecoveryBackoffMs.begin(), DefaultRecoveryBackoffMs.end()};
    QTimer m_recoveryTimer;
    RhiFactory m_rhiFactory;
    QPointer<QWindow> m_lastWindow;
    std::vector<QPointer<QWindow>> m_windows;

    GraphMemory m_graphMemory;
    /// The limits of the device: none until it exists.
    GraphCaps m_graphCaps{.storagePerPass = 0, .compute = false};
    bool m_graphCompute = true;
    GraphTimeLimits m_graphTimeLimits;
    VkDeviceMemory m_wakeMemory = VK_NULL_HANDLE;
    volatile std::uint32_t* m_wakeWord = nullptr;
    std::uint32_t m_wakeCount = 0;
    std::array<float, AudioBars> m_audioSpectrum{};
    std::array<float, 4> m_audioLevels{};
    int m_audioSize = 0;
    bool m_audioDirty = true;
    FontSpec m_fontSpec;
    QVulkanInstance m_vulkan;
    std::unique_ptr<QRhi> m_rhi;
    std::unique_ptr<QRhiTexture> m_audioTexture;
    std::unique_ptr<QRhiSampler> m_sampler;
    std::unique_ptr<QRhiSampler> m_imageSampler;

    struct ImageTexture
    {
        std::weak_ptr<const AfterglowVt::ImageFrame> frame;
        std::unique_ptr<QRhiTexture> texture;
        std::uint64_t serial = 0;
        std::uint64_t liveGeneration = 0;
    };
    std::unordered_map<const AfterglowVt::ImageFrame*, ImageTexture> m_imageTextures;
    bool m_imageLimitWarned = false;
    bool m_imageFormatWarned = false;
    /// The font sets, by device pixel ratio * 100 and the spec with its
    /// gamma at 1 and its size rounded (fontResources()).
    struct FontKey
    {
        int dpr = 0;
        FontSpec spec;
        bool operator==(const FontKey&) const = default;
    };
    struct FontKeyHash
    {
        std::size_t operator()(const FontKey& key) const noexcept;
    };
    std::unordered_map<FontKey, std::unique_ptr<FontResources>, FontKeyHash> m_fonts;
    std::chrono::milliseconds m_fontsUnusedFor = FontResourcesUnusedFor;
    /// Frees the sets that nothing holds when their time is up, also when
    /// no window draws (pruneFonts()).
    QTimer m_fontPrune;
    void schedulePrune();
    std::uint64_t m_textureSerial = 0;
    std::uint64_t m_fontSerial = 1;
};

} // namespace AfterglowRender
