// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

// Deterministic CPU/Null-RHI tests for GPU device-loss recovery (workspace#305).
// Uses GpuDevice::Backend::Null and QT_QPA_PLATFORM=offscreen: touches no real GPU.

#include <AfterglowRender/GpuDevice.h>
#include <AfterglowRender/GraphProgram.h>
#include <AfterglowRender/GridRenderer.h>
#include <AfterglowRender/ShaderProgram.h>
#include <AfterglowRender/Snapshot.h>
#include <AfterglowVt/Graphics.h>
#include <AfterglowVt/Terminal.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QWindow>
#include <rhi/qrhi.h>
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

using namespace AfterglowRender;

namespace {

class NullHost : public AfterglowVt::ITerminalHost
{
public:
    void writeToPty(std::string_view) override
    {
    }
};

bool waitFor(const std::function<bool()>& ready, int timeoutMs = 5000)
{
    const QDeadlineTimer deadline(timeoutMs);
    while (!ready() && !deadline.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    return ready();
}

ShaderProgramPtr compileScriptGraph(std::uint64_t graphId)
{
    GraphSpec spec;
    spec.id = QStringLiteral("device_lost_test_%1").arg(graphId);
    GraphTarget trail;
    trail.feedback = true;
    trail.scale = 0.5f;
    spec.targets[QStringLiteral("trail")] = trail;

    GraphPass step;
    step.name = QStringLiteral("step");
    step.output = QStringLiteral("trail");
    step.code = "vec4 pTerminal(vec2 uv) { return texture(in_last, uv) * 0.9; }";
    GraphInput prev;
    prev.kind = GraphInput::Kind::Target;
    prev.target = QStringLiteral("trail");
    prev.previous = true;
    step.inputs[QStringLiteral("last")] = prev;

    GraphPass out;
    out.name = QStringLiteral("show");
    out.output = QStringLiteral("out");
    out.code = "vec4 pTerminal(vec2 uv) { return max(texture(in_term, uv), texture(in_trail, uv)); }";
    out.inputs[QStringLiteral("term")] = GraphInput{};
    GraphInput cur;
    cur.kind = GraphInput::Kind::Target;
    cur.target = QStringLiteral("trail");
    out.inputs[QStringLiteral("trail")] = cur;

    spec.passes = {step, out};
    QString error;
    ShaderProgramPtr program = ShaderProgram::compileGraph(spec, graphId, &error);
    EXPECT_NE(program, nullptr) << error.toStdString();
    return program;
}

struct WindowFixture
{
    QWindow window;
    std::unique_ptr<WindowRenderer> renderer;
    NullHost host;
    AfterglowVt::Terminal terminal{20, 4, host};
    PaneSnapshot snapshot;

    explicit WindowFixture(GpuDevice& device, const QSize& size = QSize(320, 200))
    {
        window.resize(size);
        window.create();
        renderer = std::make_unique<WindowRenderer>(device, &window);
        const FontMetrics& m = renderer->fonts().fonts->metrics();
        terminal.resize(20, 4, m.cellWidth, m.cellHeight);
        terminal.feed("hello afterglow");
        snapshot.capture(terminal);
    }

    WindowRenderer::FrameResult drawFrame()
    {
        WindowRenderer::Pane pane;
        pane.snapshot = &snapshot;
        pane.params.id = 1;
        pane.params.rect = QRect(QPoint(0, 0), renderer->pixelSize());
        pane.params.focused = true;
        return renderer->render({pane}, {}, snapshot.defaultBg);
    }
};

} // namespace

TEST(DeviceLost, FrameOpDeviceLostRecordsGraphStrikesAndRecovers)
{
    int aboutToResetCount = 0;
    int recreatedCount = 0;
    bool rhiAliveDuringAboutToReset = false;
    bool swapChainReleasedDuringAboutToReset = false;

    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    WindowFixture win(device);

    const ShaderProgramPtr graph = compileScriptGraph(42);
    ASSERT_NE(graph, nullptr);
    WindowGraphs wg;
    wg.window = {graph};
    win.renderer->setWindowGraphs(std::move(wg));

    ASSERT_TRUE(win.renderer->ensureSwapChain());
    ASSERT_EQ(device.deviceGeneration(), 1u);
    ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
    ASSERT_EQ(win.renderer->submittedFrames(), 1u);

    QObject::connect(&device, &GpuDevice::deviceAboutToReset, &device, [&] {
        ++aboutToResetCount;
        // Renderer slot runs before this slot (connected earlier), while QRhi is still alive.
        rhiAliveDuringAboutToReset = device.rhi() != nullptr;
        swapChainReleasedDuringAboutToReset = win.renderer->pixelSize().isEmpty();
    });
    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        ++recreatedCount;
    });

    // Simulate FrameOpDeviceLost during endFrame().
    win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);

    EXPECT_EQ(aboutToResetCount, 1);
    EXPECT_TRUE(rhiAliveDuringAboutToReset);
    EXPECT_TRUE(swapChainReleasedDuringAboutToReset);
    EXPECT_EQ(recreatedCount, 1);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_EQ(device.deviceGeneration(), 2u);
    EXPECT_NE(device.rhi(), nullptr);
    EXPECT_FALSE(win.renderer->isDeviceLost());

    // GraphStrikes recording must remain intact and drain once.
    EXPECT_EQ(win.renderer->takeDeviceLostGraphs(), (std::vector<std::uint64_t>{42}));
    EXPECT_TRUE(win.renderer->takeDeviceLostGraphs().empty());
    // PostChain must report the script graph reset.
    EXPECT_EQ(win.renderer->takeGraphResets(), (std::vector<std::uint64_t>{42}));

    // Subsequent frames rebuild the swapchain and present cleanly again.
    ASSERT_TRUE(win.renderer->ensureSwapChain());
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
    EXPECT_EQ(win.renderer->submittedFrames(), 2u);

    // A second device loss (this time on beginFrame) also recovers cleanly.
    win.renderer->injectDeviceLostForTest(/*onBegin=*/true);
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);
    EXPECT_EQ(device.deviceGeneration(), 3u);
    EXPECT_EQ(win.renderer->takeDeviceLostGraphs(), (std::vector<std::uint64_t>{42}));
    ASSERT_TRUE(win.renderer->ensureSwapChain());
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
    EXPECT_EQ(win.renderer->submittedFrames(), 3u);
}

TEST(DeviceLost, MultiWindowDetachesAllRenderersAndRecoversBoth)
{
    bool bothDetachedBeforeRhiReset = false;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    WindowFixture win1(device, QSize(320, 200));
    WindowFixture win2(device, QSize(400, 240));

    WindowGraphs wg1;
    wg1.window = {compileScriptGraph(101)};
    ASSERT_NE(wg1.window.front(), nullptr);
    win1.renderer->setWindowGraphs(std::move(wg1));

    WindowGraphs wg2;
    wg2.window = {compileScriptGraph(202)};
    ASSERT_NE(wg2.window.front(), nullptr);
    win2.renderer->setWindowGraphs(std::move(wg2));

    ASSERT_TRUE(win1.renderer->ensureSwapChain());
    ASSERT_TRUE(win2.renderer->ensureSwapChain());
    ASSERT_EQ(win1.drawFrame(), WindowRenderer::FrameResult::Presented);
    ASSERT_EQ(win2.drawFrame(), WindowRenderer::FrameResult::Presented);
    ASSERT_FALSE(win1.renderer->pixelSize().isEmpty());
    ASSERT_FALSE(win2.renderer->pixelSize().isEmpty());

    QObject::connect(&device, &GpuDevice::deviceAboutToReset, &device, [&] {
        bothDetachedBeforeRhiReset =
            device.rhi() != nullptr && win1.renderer->pixelSize().isEmpty() && win2.renderer->pixelSize().isEmpty();
    });

    // Window 1 hits FrameOpDeviceLost. Both windows must detach and recover.
    win1.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win1.drawFrame(), WindowRenderer::FrameResult::DeviceLost);
    EXPECT_TRUE(bothDetachedBeforeRhiReset);
    EXPECT_EQ(device.deviceGeneration(), 2u);

    // Both windows recorded their in-flight script graphs for GraphStrikes.
    EXPECT_EQ(win1.renderer->takeDeviceLostGraphs(), (std::vector<std::uint64_t>{101}));
    EXPECT_EQ(win2.renderer->takeDeviceLostGraphs(), (std::vector<std::uint64_t>{202}));

    // Both windows rebuild swapchains and present frames again.
    ASSERT_TRUE(win1.renderer->ensureSwapChain());
    ASSERT_TRUE(win2.renderer->ensureSwapChain());
    EXPECT_EQ(win1.drawFrame(), WindowRenderer::FrameResult::Presented);
    EXPECT_EQ(win2.drawFrame(), WindowRenderer::FrameResult::Presented);
}

TEST(DeviceLost, SurvivingWindowRecoversWhenTriggeringWindowClosesMidBackoff)
{
    bool recreated = false;
    int factoryCalls = 0;
    QWindow* recoveredWithWindow = nullptr;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({5, 10, 20});

    device.setRhiFactoryForTest([&](QWindow* window) -> std::unique_ptr<QRhi> {
        ++factoryCalls;
        // Call 1: initial creation. Call 2: immediate retry fails. Call 3: succeeds.
        if (factoryCalls == 2) {
            return nullptr;
        }
        recoveredWithWindow = window;
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    auto win1 = std::make_unique<WindowFixture>(device, QSize(320, 200));
    WindowFixture win2(device, QSize(400, 240));
    ASSERT_TRUE(win1->renderer->ensureSwapChain());
    ASSERT_TRUE(win2.renderer->ensureSwapChain());
    ASSERT_EQ(win1->drawFrame(), WindowRenderer::FrameResult::Presented);
    ASSERT_EQ(win2.drawFrame(), WindowRenderer::FrameResult::Presented);

    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        recreated = true;
    });

    win1->renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win1->drawFrame(), WindowRenderer::FrameResult::DeviceLost);
    ASSERT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);

    // Destroy the triggering window while the backoff timer is pending.
    win1.reset();

    ASSERT_TRUE(waitFor([&] {
        return recreated;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_EQ(recoveredWithWindow, &win2.window);
    ASSERT_TRUE(win2.renderer->ensureSwapChain());
    EXPECT_EQ(win2.drawFrame(), WindowRenderer::FrameResult::Presented);
}

TEST(DeviceLost, BoundedBackoffRecoversAfterTransientFailures)
{
    int recoveryAttempts = 0;
    bool initialCreated = false;
    int recreatedSignals = 0;
    int failedSignals = 0;

    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({5, 10, 15, 20});

    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        if (!initialCreated) {
            initialCreated = true;
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        ++recoveryAttempts;
        // Fail the immediate attempt and the first 2 backoff retries. Succeed on the 4th attempt.
        if (recoveryAttempts < 4) {
            return nullptr;
        }
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    WindowFixture win(device);
    ASSERT_TRUE(win.renderer->ensureSwapChain());
    ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
    ASSERT_EQ(device.deviceGeneration(), 1u);

    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        ++recreatedSignals;
    });
    QObject::connect(&device, &GpuDevice::deviceRecoveryFailed, &device, [&] {
        ++failedSignals;
    });

    win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);

    // Mid-recovery: rhi() is null, timer is armed, render/ensureSwapChain fail cleanly without throwing.
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);
    EXPECT_EQ(device.rhi(), nullptr);
    EXPECT_EQ(device.rhi(&win.window), nullptr);
    EXPECT_TRUE(device.recoveryTimerActive());
    EXPECT_FALSE(win.renderer->ensureSwapChain());
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Failed);

    ASSERT_TRUE(waitFor([&] {
        return recreatedSignals == 1;
    }));
    EXPECT_EQ(recoveryAttempts, 4);
    EXPECT_EQ(failedSignals, 0);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_FALSE(device.recoveryTimerActive());
    EXPECT_EQ(device.deviceGeneration(), 2u);
    EXPECT_NE(device.rhi(), nullptr);

    ASSERT_TRUE(win.renderer->ensureSwapChain());
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
}

TEST(DeviceLost, BoundedBackoffStopsCleanlyAfterMaxRetries)
{
    int recoveryAttempts = 0;
    bool initialCreated = false;
    int recreatedSignals = 0;
    int failedSignals = 0;

    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({2, 4, 8});

    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        if (!initialCreated) {
            initialCreated = true;
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        ++recoveryAttempts;
        return nullptr;
    });

    WindowFixture win(device);
    WindowGraphs wg;
    wg.window = {compileScriptGraph(77)};
    ASSERT_NE(wg.window.front(), nullptr);
    win.renderer->setWindowGraphs(std::move(wg));

    ASSERT_TRUE(win.renderer->ensureSwapChain());
    ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);

    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        ++recreatedSignals;
    });
    QObject::connect(&device, &GpuDevice::deviceRecoveryFailed, &device, [&] {
        ++failedSignals;
    });

    win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);

    ASSERT_TRUE(waitFor([&] {
        return failedSignals == 1;
    }));

    // Let the event loop spin briefly to verify no additional retries fire.
    const QDeadlineTimer settle(30);
    while (!settle.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }

    EXPECT_EQ(recoveryAttempts, 4); // 1 immediate + 3 backoff retries
    EXPECT_EQ(recreatedSignals, 0);
    EXPECT_EQ(failedSignals, 1);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);
    EXPECT_FALSE(device.recoveryTimerActive());
    EXPECT_EQ(device.rhi(), nullptr);
    EXPECT_EQ(device.rhi(&win.window), nullptr);
    EXPECT_FALSE(win.renderer->ensureSwapChain());
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Failed);
    // In-flight script graphs remain recorded even when all recovery retries fail.
    EXPECT_EQ(win.renderer->takeDeviceLostGraphs(), (std::vector<std::uint64_t>{77}));
    EXPECT_TRUE(win.renderer->takeDeviceLostGraphs().empty());
}

TEST(DeviceLost, ReentryAndDuplicateNotificationsAreIgnored)
{
    int aboutToResetCount = 0;
    int failedCount = 0;
    bool initialCreated = false;

    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({15});
    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        if (!initialCreated) {
            initialCreated = true;
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        return nullptr;
    });

    WindowFixture win1(device);
    WindowFixture win2(device);
    ASSERT_TRUE(win1.renderer->ensureSwapChain());
    ASSERT_TRUE(win2.renderer->ensureSwapChain());

    QObject::connect(&device, &GpuDevice::deviceAboutToReset, &device, [&] {
        ++aboutToResetCount;
        // Recursive notification during reset must be ignored.
        device.notifyDeviceLost(&win2.window);
    });
    QObject::connect(&device, &GpuDevice::deviceRecoveryFailed, &device, [&] {
        ++failedCount;
    });

    device.notifyDeviceLost(&win1.window);
    EXPECT_EQ(aboutToResetCount, 1);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);
    EXPECT_TRUE(device.recoveryTimerActive());

    // Duplicate notification from a second window while Recovering is a no-op.
    device.notifyDeviceLost(&win2.window);
    EXPECT_EQ(aboutToResetCount, 1);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);

    ASSERT_TRUE(waitFor([&] {
        return failedCount == 1;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);

    // Notification while Failed is also a no-op.
    device.notifyDeviceLost(&win2.window);
    EXPECT_EQ(aboutToResetCount, 1);
    EXPECT_EQ(failedCount, 1);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);
}

TEST(DeviceLost, DestroyingDeviceWithArmedRecoveryTimerIsSafe)
{
    int factoryCalls = 0;
    auto device = std::make_unique<GpuDevice>(FontSpec{}, GpuDevice::Backend::Null);
    device->setRecoveryBackoffForTest({10, 20});
    device->setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        ++factoryCalls;
        if (factoryCalls == 1) {
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        return nullptr;
    });

    ASSERT_NE(device->rhi(nullptr), nullptr);
    device->notifyDeviceLost();
    ASSERT_EQ(device->recoveryState(), GpuDevice::RecoveryState::Recovering);
    ASSERT_TRUE(device->recoveryTimerActive());
    const int callsBeforeDestroy = factoryCalls;

    device.reset();

    // Spin the event loop past the armed timer interval to verify clean cancellation.
    const QDeadlineTimer settle(35);
    while (!settle.hasExpired()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    EXPECT_EQ(factoryCalls, callsBeforeDestroy);
}

TEST(DeviceLost, FontImageAndAudioResourcesReuploadAfterRecovery)
{
    bool recreated = false;
    int factoryCalls = 0;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({5, 10});
    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        ++factoryCalls;
        if (factoryCalls == 2) {
            return nullptr;
        }
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    WindowFixture win(device);
    FontResources* const fontsBefore = &win.renderer->fonts();
    ASSERT_TRUE(win.renderer->ensureSwapChain());
    ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
    ASSERT_FALSE(fontsBefore->grayTextures.empty());
    const std::uint64_t fontGenBefore = fontsBefore->textureGeneration;

    // Upload an audio spectrum texture and an image texture on the first device.
    std::array<float, GpuDevice::AudioBars> spectrum{};
    spectrum.fill(0.5f);
    device.setAudioSpectrum(spectrum);

    auto frame = std::make_shared<AfterglowVt::ImageFrame>();
    frame->width = 2;
    frame->height = 2;
    frame->rgba.assign(16, 255);

    std::uint64_t imageSerialBefore = 0;
    {
        QRhi* rhi = device.rhi();
        ASSERT_NE(rhi, nullptr);
        QRhiCommandBuffer* cb = nullptr;
        ASSERT_EQ(rhi->beginOffscreenFrame(&cb), QRhi::FrameOpSuccess);
        QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
        device.prepareAudio(updates);
        QRhiTexture* imgTex = device.imageTexture(frame, updates, imageSerialBefore);
        ASSERT_NE(imgTex, nullptr);
        cb->resourceUpdate(updates);
        ASSERT_EQ(rhi->endOffscreenFrame(), QRhi::FrameOpSuccess);
    }
    ASSERT_NE(device.audioTexture(), nullptr);
    ASSERT_GT(imageSerialBefore, 0u);

    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        recreated = true;
    });

    win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);
    ASSERT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);

    // Mid-recovery: GPU textures are released while FontResources CPU cache survives.
    EXPECT_EQ(device.audioTexture(), nullptr);
    EXPECT_TRUE(fontsBefore->grayTextures.empty());
    EXPECT_TRUE(fontsBefore->colorTextures.empty());
    EXPECT_GT(fontsBefore->textureGeneration, fontGenBefore);
    EXPECT_EQ(&win.renderer->fonts(), fontsBefore);

    ASSERT_TRUE(waitFor([&] {
        return recreated;
    }));
    ASSERT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);

    // After recovery: font atlases, audio texture, and image texture re-upload cleanly.
    ASSERT_TRUE(win.renderer->ensureSwapChain());
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
    EXPECT_FALSE(fontsBefore->grayTextures.empty());

    std::uint64_t imageSerialAfter = 0;
    {
        QRhi* rhi = device.rhi();
        ASSERT_NE(rhi, nullptr);
        QRhiCommandBuffer* cb = nullptr;
        ASSERT_EQ(rhi->beginOffscreenFrame(&cb), QRhi::FrameOpSuccess);
        QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
        device.prepareAudio(updates);
        QRhiTexture* imgTex = device.imageTexture(frame, updates, imageSerialAfter);
        ASSERT_NE(imgTex, nullptr);
        cb->resourceUpdate(updates);
        ASSERT_EQ(rhi->endOffscreenFrame(), QRhi::FrameOpSuccess);
    }
    EXPECT_NE(device.audioTexture(), nullptr);
    EXPECT_GT(imageSerialAfter, imageSerialBefore);
}

TEST(DeviceLost, PostChainPointerMapsAndOverviewPickSurviveReset)
{
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    WindowFixture win(device, QSize(320, 200));

    ShaderProgramSource pointerSrc;
    pointerSrc.id = QStringLiteral("mirror_pointer_map");
    pointerSrc.code =
        "vec4 pTerminal(vec2 uv) { return terminalTexel(uv); }\n"
        "vec2 pPointerMap(vec2 uv) { return vec2(1.0 - uv.x, uv.y); }\n";
    QString error;
    const ShaderProgramPtr pointerProg = ShaderProgram::compile(pointerSrc, &error);
    ASSERT_NE(pointerProg, nullptr) << error.toStdString();
    ASSERT_TRUE(pointerProg->hasPointerMap());

    ShaderProgramSource overviewSrc;
    overviewSrc.id = QStringLiteral("overview_card_pick");
    overviewSrc.code =
        "vec4 pTerminal(vec2 uv) { return vec4(1.0); }\n"
        "float pOverviewCard(vec2 p) { return p.x < iResolution.x * 0.5 ? 1.0 : 2.0; }\n";
    const ShaderProgramPtr overviewProg = ShaderProgram::compile(overviewSrc, &error);
    ASSERT_NE(overviewProg, nullptr) << error.toStdString();
    ASSERT_TRUE(overviewProg->hasOverviewCard());

    ShaderChains chains;
    chains.window = {pointerProg};
    chains.overview = {overviewProg};
    win.renderer->setShaderChains(std::move(chains));
    ASSERT_TRUE(win.renderer->hasPointerMaps());
    ASSERT_TRUE(win.renderer->hasOverviewCardMap());

    ASSERT_TRUE(win.renderer->ensureSwapChain());
    ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);

    WindowRenderer::Overview ov;
    ov.open = true;
    ov.amount = 1.0f;
    win.renderer->setOverview(ov);
    const std::uint64_t serialBefore = win.renderer->requestOverviewCard({50, 50});
    ASSERT_GT(serialBefore, 0u);
    ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);

    // Trigger device loss while pointer maps and overview pick are active.
    win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);
    EXPECT_EQ(device.deviceGeneration(), 2u);
    EXPECT_FALSE(win.renderer->overviewCardPickPending());
    EXPECT_FALSE(win.renderer->takeOverviewCard().has_value());
    EXPECT_TRUE(win.renderer->hasPointerMaps());
    EXPECT_TRUE(win.renderer->hasOverviewCardMap());

    // After recovery, both overview pick requests and pointer-map frames work cleanly.
    ASSERT_TRUE(win.renderer->ensureSwapChain());
    const std::uint64_t serialAfter = win.renderer->requestOverviewCard({240, 100});
    EXPECT_GT(serialAfter, serialBefore);
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
    win.renderer->setOverview({});
    EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);
}

TEST(DeviceLost, RecreateFailureDrivesBoundedBackoffAndFailsWhenExhausted)
{
    int recreatedCount = 0;
    int failedCount = 0;
    int factoryCalls = 0;
    bool failAlways = false;

    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({5, 10});
    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        ++factoryCalls;
        if (failAlways || factoryCalls == 2) {
            return nullptr;
        }
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        ++recreatedCount;
    });
    QObject::connect(&device, &GpuDevice::deviceRecoveryFailed, &device, [&] {
        ++failedCount;
    });

    ASSERT_NE(device.rhi(nullptr), nullptr);
    ASSERT_EQ(device.deviceGeneration(), 1u);

    // First recreate() fails immediately and arms the backoff timer instead of wedging.
    EXPECT_FALSE(device.recreate());
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);
    EXPECT_TRUE(device.recoveryTimerActive());
    EXPECT_EQ(failedCount, 0);

    ASSERT_TRUE(waitFor([&] {
        return recreatedCount == 1;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_FALSE(device.recoveryTimerActive());
    EXPECT_EQ(device.deviceGeneration(), 2u);

    // When all retries fail, recreate() drives backoff to Failed and emits deviceRecoveryFailed().
    failAlways = true;
    device.setRecoveryBackoffForTest({2, 4});
    EXPECT_FALSE(device.recreate());
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);
    EXPECT_TRUE(device.recoveryTimerActive());

    ASSERT_TRUE(waitFor([&] {
        return failedCount == 1;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);
    EXPECT_FALSE(device.recoveryTimerActive());

    // With empty backoff, recreate() fails immediately and emits deviceRecoveryFailed().
    device.setRecoveryBackoffForTest({});
    EXPECT_FALSE(device.recreate());
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);
    EXPECT_FALSE(device.recoveryTimerActive());
    EXPECT_EQ(failedCount, 2);
}

TEST(DeviceLost, RecreateHandlesWindowDestroyedInAboutToReset)
{
    QWindow* lastFactoryWindow = nullptr;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRhiFactoryForTest([&](QWindow* window) -> std::unique_ptr<QRhi> {
        lastFactoryWindow = window;
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    auto win1 = std::make_unique<WindowFixture>(device, QSize(320, 200));
    WindowFixture win2(device, QSize(400, 240));
    ASSERT_TRUE(win1->renderer->ensureSwapChain());
    ASSERT_TRUE(win2.renderer->ensureSwapChain());
    ASSERT_EQ(win1->drawFrame(), WindowRenderer::FrameResult::Presented);
    ASSERT_EQ(win2.drawFrame(), WindowRenderer::FrameResult::Presented);

    QWindow* const destroyedWindow = &win1->window;
    QObject::connect(&device, &GpuDevice::deviceAboutToReset, &device, [&] {
        win1.reset();
    });

    // recreate() receives a raw pointer to win1's window, which deviceAboutToReset()
    // destroys and unregisters synchronously; recreation must fall back to win2.
    EXPECT_TRUE(device.recreate(destroyedWindow));
    EXPECT_EQ(lastFactoryWindow, &win2.window);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_EQ(device.deviceGeneration(), 2u);
    ASSERT_TRUE(win2.renderer->ensureSwapChain());
    EXPECT_EQ(win2.drawFrame(), WindowRenderer::FrameResult::Presented);
}

TEST(DeviceLost, CancelInFlightCaptureDuringDeviceLossPreventsCallback)
{
    // Case 1: cancelling an in-flight capture inside deviceAboutToReset() suppresses capture.done.
    {
        GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
        WindowFixture win(device);
        ASSERT_TRUE(win.renderer->ensureSwapChain());
        ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);

        int cancelledCalls = 0;
        int survivingCalls = 0;
        QImage survivingImage(4, 4, QImage::Format_ARGB32);
        const std::uint64_t cancelledTicket = win.renderer->captureNextFrame([&](QImage) {
            ++cancelledCalls;
        });
        (void)win.renderer->captureNextFrame([&](QImage image) {
            ++survivingCalls;
            survivingImage = std::move(image);
        });

        QObject::connect(&device, &GpuDevice::deviceAboutToReset, &device, [&] {
            win.renderer->cancelCapture(cancelledTicket);
        });

        win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
        EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);
        EXPECT_EQ(cancelledCalls, 0);
        EXPECT_EQ(survivingCalls, 1);
        EXPECT_TRUE(survivingImage.isNull());
    }

    // Case 2: cancelling an in-flight capture inside deviceRecoveryFailed() (synchronous
    // permanent failure with empty backoff) also suppresses capture.done.
    {
        bool initialCreated = false;
        bool recoveryFailed = false;
        GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
        device.setRecoveryBackoffForTest({});
        device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
            if (!initialCreated) {
                initialCreated = true;
                QRhiNullInitParams params;
                return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
            }
            return nullptr;
        });

        WindowFixture win(device);
        ASSERT_TRUE(win.renderer->ensureSwapChain());
        ASSERT_EQ(win.drawFrame(), WindowRenderer::FrameResult::Presented);

        int cancelledCalls = 0;
        int survivingCalls = 0;
        QImage survivingImage(4, 4, QImage::Format_ARGB32);
        const std::uint64_t cancelledTicket = win.renderer->captureNextFrame([&](QImage) {
            ++cancelledCalls;
        });
        (void)win.renderer->captureNextFrame([&](QImage image) {
            ++survivingCalls;
            survivingImage = std::move(image);
        });

        QObject::connect(&device, &GpuDevice::deviceRecoveryFailed, &device, [&] {
            recoveryFailed = true;
            win.renderer->cancelCapture(cancelledTicket);
        });

        win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
        EXPECT_EQ(win.drawFrame(), WindowRenderer::FrameResult::DeviceLost);
        EXPECT_TRUE(recoveryFailed);
        EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);
        EXPECT_EQ(cancelledCalls, 0);
        EXPECT_EQ(survivingCalls, 1);
        EXPECT_TRUE(survivingImage.isNull());
    }
}

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_PLATFORMTHEME", "generic");
    const QTemporaryDir config;
    if (config.isValid()) {
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(config.path()));
    }
    QGuiApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
