// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Deterministic CPU/Null-RHI tests for ChromeLayer GPU device-loss recovery
// (workspace#305). Runs with QT_QPA_PLATFORM=offscreen and QRhi::Null: touches
// no real GPU or display.

#include "TerminalWindow.h"
#include "app/Services.h"
#include "audio/AudioController.h"
#include "chrome/ChromeController.h"
#include "chrome/ChromeEngine.h"
#include "chrome/ChromeLayer.h"
#include "config/Settings.h"
#include "scripting/ScriptHost.h"
#include "shaders/ShaderLibrary.h"

#include <AfterglowRender/GpuDevice.h>
#include <AfterglowRender/GridRenderer.h>
#include <AfterglowRender/Snapshot.h>
#include <AfterglowVt/Terminal.h>
#include <PhosphorAudio/IAudioSpectrumProvider.h>
#include <PhosphorFsLoader/ReleaseNotes.h>
#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QImage>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStringList>
#include <QTemporaryDir>
#include <QWindow>
#include <QtQml/QQmlExtensionPlugin>
#include <rhi/qrhi.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

Q_IMPORT_QML_PLUGIN(Phosphor_DesignPlugin)
Q_IMPORT_QML_PLUGIN(Phosphor_StylePlugin)

namespace Afterglow {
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

struct ChromeWindowFixture
{
    QWindow host;
    ChromeController controller;
    std::unique_ptr<AfterglowRender::WindowRenderer> renderer;
    std::unique_ptr<ChromeLayer> chrome;
    QStringList warnings;
    NullHost vtHost;
    AfterglowVt::Terminal terminal{40, 12, vtHost};
    AfterglowRender::PaneSnapshot snapshot;

    explicit ChromeWindowFixture(AfterglowRender::GpuDevice& device, const QSize& size = QSize(640, 400))
    {
        // "dark" avoids querying a desktop shell over D-Bus.
        controller.setChromeScheme(QStringLiteral("dark"));
        controller.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 0, 36);
        host.resize(size);
        host.create();

        renderer = std::make_unique<AfterglowRender::WindowRenderer>(device, &host);
        const AfterglowRender::FontMetrics& m = renderer->fonts().fonts->metrics();
        terminal.resize(40, 12, m.cellWidth, m.cellHeight);
        terminal.feed("chrome recovery test");
        snapshot.capture(terminal);

        auto engine = std::make_unique<ChromeEngine>();
        QObject::connect(engine->component().engine(), &QQmlEngine::warnings, &controller,
                         [this](const QList<QQmlError>& list) {
                             for (const QQmlError& error : list) {
                                 warnings.append(error.toString());
                             }
                         });
        chrome = std::make_unique<ChromeLayer>(device, &host, std::move(engine), &controller);
    }

    ~ChromeWindowFixture()
    {
        chrome.reset();
        renderer.reset();
    }

    AfterglowRender::WindowRenderer::FrameResult drawWithChrome()
    {
        if (!renderer->ensureSwapChain()) {
            return AfterglowRender::WindowRenderer::FrameResult::Failed;
        }
        chrome->renderIfNeeded(renderer->pixelSize());
        if (renderer->pixelSize().isEmpty()) {
            return AfterglowRender::WindowRenderer::FrameResult::DeviceLost;
        }
        AfterglowRender::WindowRenderer::Pane pane;
        pane.snapshot = &snapshot;
        pane.params.id = 1;
        pane.params.rect = QRect(QPoint(0, 0), renderer->pixelSize());
        pane.params.focused = true;
        return renderer->render({pane}, {}, snapshot.defaultBg, chrome->texture(), chrome->serial());
    }
};

TEST(ChromeDeviceLost, ChromeLayerSurvivesDeviceResetAndBackoffRecovery)
{
    using AfterglowRender::FontSpec;
    using AfterglowRender::GpuDevice;
    using AfterglowRender::WindowRenderer;

    bool recreated = false;
    int recoveryAttempts = 0;
    bool initialCreated = false;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({5, 10, 20});

    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        if (!initialCreated) {
            initialCreated = true;
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        ++recoveryAttempts;
        // Fail immediate attempt so we observe the mid-recovery state, then succeed on first retry.
        if (recoveryAttempts == 1) {
            return nullptr;
        }
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    ChromeWindowFixture win(device);
    win.controller.setPaletteOpen(true);
    ASSERT_EQ(win.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    ASSERT_TRUE(win.chrome->isInitialized());
    ASSERT_NE(win.chrome->texture(), nullptr);
    QQuickItem* const rootBefore = win.chrome->rootItem();
    ASSERT_NE(rootBefore, nullptr);
    ASSERT_TRUE(win.controller.paletteOpen());
    const std::uint64_t serialBeforeLoss = win.chrome->serial();
    ASSERT_GT(serialBeforeLoss, 0u);

    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        recreated = true;
    });

    win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win.drawWithChrome(), WindowRenderer::FrameResult::DeviceLost);

    // Mid-recovery: ChromeLayer is detached and has no dangling texture, while QML scene and overlay stay intact.
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);
    EXPECT_FALSE(win.chrome->isInitialized());
    EXPECT_EQ(win.chrome->texture(), nullptr);
    EXPECT_EQ(win.chrome->rootItem(), rootBefore);
    EXPECT_TRUE(win.controller.paletteOpen());
    const std::uint64_t serialDuringReset = win.chrome->serial();
    EXPECT_GT(serialDuringReset, serialBeforeLoss);

    // Calling renderIfNeeded while rhi() is null is a safe no-op and does not drop the QML scene.
    win.chrome->renderIfNeeded(QSize(640, 400));
    EXPECT_FALSE(win.chrome->isInitialized());
    EXPECT_EQ(win.chrome->texture(), nullptr);
    EXPECT_EQ(win.chrome->rootItem(), rootBefore);

    ASSERT_TRUE(waitFor([&] {
        return recreated;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_EQ(device.deviceGeneration(), 2u);

    // After recovery, ChromeLayer re-initializes QQuickRenderControl and keeps the same root and open overlay.
    EXPECT_EQ(win.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    EXPECT_TRUE(win.chrome->isInitialized());
    EXPECT_NE(win.chrome->texture(), nullptr);
    EXPECT_EQ(win.chrome->rootItem(), rootBefore);
    EXPECT_TRUE(win.controller.paletteOpen());
    EXPECT_GT(win.chrome->serial(), serialDuringReset);
    EXPECT_TRUE(win.chrome->wantsPointer(QPointF(20, 12)));
    EXPECT_TRUE(win.warnings.isEmpty()) << win.warnings.join(QLatin1Char('\n')).toStdString();
}

TEST(ChromeDeviceLost, MultiWindowChromeLayersBothRecover)
{
    using AfterglowRender::FontSpec;
    using AfterglowRender::GpuDevice;
    using AfterglowRender::WindowRenderer;

    bool bothChromeDetachedBeforeRhiReset = false;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    ChromeWindowFixture win1(device, QSize(640, 400));
    ChromeWindowFixture win2(device, QSize(720, 440));

    ASSERT_EQ(win1.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    ASSERT_EQ(win2.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    ASSERT_TRUE(win1.chrome->isInitialized());
    ASSERT_TRUE(win2.chrome->isInitialized());
    ASSERT_NE(win1.chrome->texture(), nullptr);
    ASSERT_NE(win2.chrome->texture(), nullptr);

    const std::uint64_t serial1Before = win1.chrome->serial();
    const std::uint64_t serial2Before = win2.chrome->serial();

    QObject::connect(&device, &GpuDevice::deviceAboutToReset, &device, [&] {
        bothChromeDetachedBeforeRhiReset = device.rhi() != nullptr && !win1.chrome->isInitialized()
            && !win2.chrome->isInitialized() && win1.chrome->texture() == nullptr && win2.chrome->texture() == nullptr;
    });

    win1.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win1.drawWithChrome(), WindowRenderer::FrameResult::DeviceLost);
    EXPECT_TRUE(bothChromeDetachedBeforeRhiReset);
    EXPECT_EQ(device.deviceGeneration(), 2u);

    // Both windows rebuild chrome textures and present cleanly.
    EXPECT_EQ(win1.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    EXPECT_EQ(win2.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    EXPECT_TRUE(win1.chrome->isInitialized());
    EXPECT_TRUE(win2.chrome->isInitialized());
    EXPECT_NE(win1.chrome->texture(), nullptr);
    EXPECT_NE(win2.chrome->texture(), nullptr);
    EXPECT_GT(win1.chrome->serial(), serial1Before);
    EXPECT_GT(win2.chrome->serial(), serial2Before);
    EXPECT_TRUE(win1.warnings.isEmpty()) << win1.warnings.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(win2.warnings.isEmpty()) << win2.warnings.join(QLatin1Char('\n')).toStdString();
}

TEST(ChromeDeviceLost, SurvivingChromeWindowRecoversWhenTriggeringWindowClosesMidBackoff)
{
    using AfterglowRender::FontSpec;
    using AfterglowRender::GpuDevice;
    using AfterglowRender::WindowRenderer;

    bool recreated = false;
    int factoryCalls = 0;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({5, 10, 20});
    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        ++factoryCalls;
        if (factoryCalls == 2) {
            return nullptr;
        }
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    auto win1 = std::make_unique<ChromeWindowFixture>(device, QSize(640, 400));
    ChromeWindowFixture win2(device, QSize(720, 440));
    ASSERT_EQ(win1->drawWithChrome(), WindowRenderer::FrameResult::Presented);
    ASSERT_EQ(win2.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    QQuickItem* const root2Before = win2.chrome->rootItem();
    ASSERT_NE(root2Before, nullptr);

    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        recreated = true;
    });

    win1->renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win1->drawWithChrome(), WindowRenderer::FrameResult::DeviceLost);
    ASSERT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);

    // Destroy the triggering window while recovery backoff is pending.
    win1.reset();

    ASSERT_TRUE(waitFor([&] {
        return recreated;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_EQ(win2.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    EXPECT_TRUE(win2.chrome->isInitialized());
    EXPECT_NE(win2.chrome->texture(), nullptr);
    EXPECT_EQ(win2.chrome->rootItem(), root2Before);
    EXPECT_TRUE(win2.warnings.isEmpty()) << win2.warnings.join(QLatin1Char('\n')).toStdString();
}

TEST(ChromeDeviceLost, ChromeLayerHandlesPermanentRecoveryFailureCleanly)
{
    using AfterglowRender::FontSpec;
    using AfterglowRender::GpuDevice;
    using AfterglowRender::WindowRenderer;

    bool recoveryFailed = false;
    bool initialCreated = false;
    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({2, 4});

    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        if (!initialCreated) {
            initialCreated = true;
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        return nullptr;
    });

    ChromeWindowFixture win(device);
    ASSERT_EQ(win.drawWithChrome(), WindowRenderer::FrameResult::Presented);
    ASSERT_TRUE(win.chrome->isInitialized());

    QObject::connect(&device, &GpuDevice::deviceRecoveryFailed, &device, [&] {
        recoveryFailed = true;
    });

    win.renderer->injectDeviceLostForTest(/*onBegin=*/false);
    EXPECT_EQ(win.drawWithChrome(), WindowRenderer::FrameResult::DeviceLost);
    ASSERT_TRUE(waitFor([&] {
        return recoveryFailed;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);
    EXPECT_FALSE(win.chrome->isInitialized());
    EXPECT_EQ(win.chrome->texture(), nullptr);

    // Safe no-op render and clean destruction with no warnings or crashes.
    win.chrome->renderIfNeeded(QSize(640, 400));
    EXPECT_EQ(win.chrome->texture(), nullptr);
    EXPECT_TRUE(win.warnings.isEmpty()) << win.warnings.join(QLatin1Char('\n')).toStdString();
}

class NullAudioProvider : public PhosphorAudio::IAudioSpectrumProvider
{
public:
    bool isAvailable() const override
    {
        return false;
    }
    void start() override
    {
    }
    void stop() override
    {
    }
    bool isRunning() const override
    {
        return false;
    }
    PhosphorAudio::SpectrumOptions options() const override
    {
        return m_options;
    }
    void setOptions(const PhosphorAudio::SpectrumOptions& options) override
    {
        m_options = options;
    }
    QVector<float> spectrum() const override
    {
        return {};
    }

private:
    PhosphorAudio::SpectrumOptions m_options;
};

class UpdateRequestCounter : public QObject
{
public:
    int count = 0;

    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() == QEvent::UpdateRequest) {
            ++count;
        }
        return false;
    }
};

struct TerminalWindowFixture
{
    QTemporaryDir tempDir;
    SettingsStore settings;
    ChromeEngines chromeEngines;
    ShaderLibrary shaders;
    ScriptHost scripts;
    AudioController audio;
    PhosphorFsLoader::ReleaseNotesStore whatsNew;
    Services services;
    std::unique_ptr<TerminalWindow> window;

    explicit TerminalWindowFixture(AfterglowRender::GpuDevice& device)
        : settings(tempDir.filePath(QStringLiteral("config.json")),
                   QJsonObject{
                       {QStringLiteral("Window"),
                        QJsonObject{{QStringLiteral("colorScheme"), QStringLiteral("dark")},
                                    {QStringLiteral("tabBar"), QStringLiteral("always")}}},
                       {QStringLiteral("Terminal"), QJsonObject{{QStringLiteral("cursorBlink"), false}}},
                   })
        , shaders(tempDir.path())
        , scripts(ScriptHost::Callbacks{})
        , audio(std::make_unique<NullAudioProvider>())
        , whatsNew(PhosphorFsLoader::ReleaseNotesStoreOptions{
              .stateFilePath = tempDir.filePath(QStringLiteral("whatsnew.json")),
              .releaseFilePath = QStringLiteral(":/whatsnew.json"),
              .appVersion = QStringLiteral(AFTERGLOW_VERSION),
              .category = nullptr,
          })
        , services{device, settings, chromeEngines, shaders, scripts, audio, whatsNew}
    {
        WindowOptions options;
        options.command = {QStringLiteral("cat")};
        window = std::make_unique<TerminalWindow>(services, options);
        window->resize(640, 400);
        window->show();
    }

    ~TerminalWindowFixture()
    {
        window.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
};

TEST(ChromeDeviceLost, TerminalWindowRecoversFromBackoffWithoutRedrawLoop)
{
    using AfterglowRender::FontSpec;
    using AfterglowRender::GpuDevice;

    int aboutToResetCount = 0;
    int recreatedCount = 0;
    int recoveryAttempts = 0;
    bool initialCreated = false;

    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({15, 25, 40});
    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        if (!initialCreated) {
            initialCreated = true;
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        ++recoveryAttempts;
        if (recoveryAttempts == 1) {
            return nullptr;
        }
        QRhiNullInitParams params;
        return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
    });

    TerminalWindowFixture fixture(device);
    ASSERT_TRUE(fixture.tempDir.isValid());
    ASSERT_TRUE(waitFor([&] {
        return fixture.window->isExposed() && fixture.window->submittedFrames() >= 1;
    }));
    const std::uint64_t framesBeforeLoss = fixture.window->submittedFrames();

    QObject::connect(&device, &GpuDevice::deviceAboutToReset, &device, [&] {
        ++aboutToResetCount;
    });
    QObject::connect(&device, &GpuDevice::deviceRecreated, &device, [&] {
        ++recreatedCount;
    });

    UpdateRequestCounter updates;
    fixture.window->installEventFilter(&updates);

    device.notifyDeviceLost(fixture.window.get());
    EXPECT_EQ(aboutToResetCount, 1);
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);
    EXPECT_TRUE(fixture.window->framePixels().isEmpty());

    ASSERT_TRUE(waitFor([&] {
        return recreatedCount == 1;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Ready);
    EXPECT_EQ(device.deviceGeneration(), 2u);

    // onDeviceRecreated() schedules a redraw that rebuilds swapchain and presents.
    ASSERT_TRUE(waitFor([&] {
        return fixture.window->submittedFrames() > framesBeforeLoss;
    }));
    EXPECT_FALSE(fixture.window->framePixels().isEmpty());

    // Wait for the post-recovery chrome sync to settle, then verify no redraw loop continues firing.
    const QDeadlineTimer idleDeadline(500);
    bool settled = false;
    while (!idleDeadline.hasExpired()) {
        const std::uint64_t before = fixture.window->submittedFrames();
        updates.count = 0;
        const QDeadlineTimer quiet(50);
        while (!quiet.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
        if (fixture.window->submittedFrames() == before && updates.count == 0) {
            settled = true;
            break;
        }
    }
    EXPECT_TRUE(settled);
}

TEST(ChromeDeviceLost, TerminalWindowAbortsPendingAndRejectsPostFailureCapturesOnRecoveryFailure)
{
    using AfterglowRender::FontSpec;
    using AfterglowRender::GpuDevice;

    bool initialCreated = false;
    bool recoveryFailed = false;

    GpuDevice device(FontSpec{}, GpuDevice::Backend::Null);
    device.setRecoveryBackoffForTest({15, 25});
    device.setRhiFactoryForTest([&](QWindow*) -> std::unique_ptr<QRhi> {
        if (!initialCreated) {
            initialCreated = true;
            QRhiNullInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
        }
        return nullptr;
    });

    TerminalWindowFixture fixture(device);
    ASSERT_TRUE(fixture.tempDir.isValid());
    ASSERT_TRUE(waitFor([&] {
        return fixture.window->isExposed() && fixture.window->submittedFrames() >= 1;
    }));
    const std::uint64_t framesBeforeLoss = fixture.window->submittedFrames();

    QObject::connect(&device, &GpuDevice::deviceRecoveryFailed, &device, [&] {
        recoveryFailed = true;
    });

    // Queue a capture right before device loss and another while recovery backoff is running.
    bool preLossDone = false;
    QString preLossError;
    QString preLossCode;
    QImage preLossImage(4, 4, QImage::Format_ARGB32);
    fixture.window->captureFrame(fixture.window->focusedPane(), CaptureScope::Window,
                                 [&](const QString& error, const QString& code, const QImage& image) {
                                     preLossDone = true;
                                     preLossError = error;
                                     preLossCode = code;
                                     preLossImage = image;
                                 });

    device.notifyDeviceLost(fixture.window.get());
    ASSERT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Recovering);
    EXPECT_FALSE(preLossDone);

    bool midBackoffDone = false;
    QString midBackoffError;
    QString midBackoffCode;
    QImage midBackoffImage(4, 4, QImage::Format_ARGB32);
    fixture.window->captureFrame(fixture.window->focusedPane(), CaptureScope::Window,
                                 [&](const QString& error, const QString& code, const QImage& image) {
                                     midBackoffDone = true;
                                     midBackoffError = error;
                                     midBackoffCode = code;
                                     midBackoffImage = image;
                                 });
    EXPECT_FALSE(midBackoffDone);

    ASSERT_TRUE(waitFor([&] {
        return recoveryFailed;
    }));
    EXPECT_EQ(device.recoveryState(), GpuDevice::RecoveryState::Failed);

    // Both pending captures must be aborted with code "failed" when recovery permanently fails.
    EXPECT_TRUE(preLossDone);
    EXPECT_EQ(preLossCode, QStringLiteral("failed"));
    EXPECT_FALSE(preLossError.isEmpty());
    EXPECT_TRUE(preLossImage.isNull());

    EXPECT_TRUE(midBackoffDone);
    EXPECT_EQ(midBackoffCode, QStringLiteral("failed"));
    EXPECT_FALSE(midBackoffError.isEmpty());
    EXPECT_TRUE(midBackoffImage.isNull());

    // Post-failure captureFrame() must fail immediately and synchronously with code "failed".
    bool postFailureDone = false;
    QString postFailureError;
    QString postFailureCode;
    QImage postFailureImage(4, 4, QImage::Format_ARGB32);
    fixture.window->captureFrame(fixture.window->focusedPane(), CaptureScope::Window,
                                 [&](const QString& error, const QString& code, const QImage& image) {
                                     postFailureDone = true;
                                     postFailureError = error;
                                     postFailureCode = code;
                                     postFailureImage = image;
                                 });
    EXPECT_TRUE(postFailureDone);
    EXPECT_EQ(postFailureCode, QStringLiteral("failed"));
    EXPECT_FALSE(postFailureError.isEmpty());
    EXPECT_TRUE(postFailureImage.isNull());

    // Verify no spurious redraw loop runs after permanent failure.
    UpdateRequestCounter updates;
    fixture.window->installEventFilter(&updates);
    const QDeadlineTimer idleDeadline(500);
    bool settled = false;
    while (!idleDeadline.hasExpired()) {
        updates.count = 0;
        const QDeadlineTimer quiet(50);
        while (!quiet.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
        if (fixture.window->submittedFrames() == framesBeforeLoss && updates.count == 0) {
            settled = true;
            break;
        }
    }
    EXPECT_EQ(fixture.window->submittedFrames(), framesBeforeLoss);
    EXPECT_TRUE(settled);
}

} // namespace
} // namespace Afterglow

int main(int argc, char** argv)
{
    PhosphorPaths::setAppDirectoryName(QStringLiteral("afterglow"));
    PhosphorPaths::applyQmlRuntimeFixes();
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "rhi");
    qputenv("QSG_RHI_BACKEND", "null");
    qunsetenv("QT_QPA_PLATFORMTHEME");
    qunsetenv("XDG_CURRENT_DESKTOP");
    QQuickStyle::setStyle(QStringLiteral("Phosphor.Style"));
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Null);
    QGuiApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
