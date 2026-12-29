// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QCursor>
#include <QObject>
#include <QSize>
#include <QUrl>
#include <QVariant>

#include <cstdint>
#include <memory>

class QEvent;
class QInputMethodQueryEvent;
class QAccessibleInterface;
class QPointF;
class QQmlComponent;
class QQmlEngine;
class QQuickItem;
class QQuickWindow;
class QRhiRenderPassDescriptor;
class QRhiTexture;
class QRhiTextureRenderTarget;
class QWindow;

namespace AfterglowRender {
class GpuDevice;
}

namespace Afterglow {

class ChromeController;
class ChromeEngine;
class ChromeIncubator;
class ChromeRenderControl;

/// The window chrome: a QML scene rendered by QQuickRenderControl into a
/// texture on the shared GpuDevice, which the window composites over the
/// terminal. No second GPU device or context is involved.
///
/// The scene is made in the background: the window's own engine loads the
/// type on the QML loader thread before the window opens (ChromeEngines), and
/// each layer incubates its objects in short slices of the event loop from
/// the moment its window is made. The first frame that shows chrome then only
/// renders it. A frame that needs the chrome before it is made finishes it.
class ChromeLayer : public QObject
{
    Q_OBJECT

public:
    /// @p engine is the window's own engine, with the chrome type loading or
    /// loaded. The layer keeps it until the scene is gone.
    ChromeLayer(AfterglowRender::GpuDevice& device, QWindow* host, std::unique_ptr<ChromeEngine> engine,
                ChromeController* controller);
    ~ChromeLayer() override;

    /// The chrome scene, by its URL in the module's resources. A component
    /// loaded from the module by name is created as a C++ type when its
    /// load ended before an incubator asks for it, and Qt 6.12 then makes no
    /// object and crashes; the document's URL always loads as QML.
    static QUrl sceneUrl();

    /// Re-renders the scene if it changed or the size did. Must be called
    /// outside any QRhi frame: Qt Quick records its own offscreen frame.
    void renderIfNeeded(const QSize& pixelSize);

    QRhiTexture* texture() const;
    bool isInitialized() const noexcept
    {
        return m_initialized;
    }
    /// Changes whenever the texture object is replaced.
    std::uint64_t serial() const noexcept
    {
        return m_serial;
    }

    /// True if the chrome handles the pointer at @p pos (window coordinates).
    /// @p event, when given, lets the chrome leave wheel events to the panes
    /// where it takes only presses (the history scrollbar).
    bool wantsPointer(const QPointF& pos, const QEvent* event = nullptr) const;
    /// Whether @p pos is on a panel of the open context menu.
    bool menuOverPanel(const QPointF& pos) const;
    /// Runs the menu item under @p pos, for the release that ends a drag
    /// from the press that opened the menu. True when an item ran.
    bool menuReleaseAt(const QPointF& pos);
    /// Tab insertion slot index (0..tabCount) at horizontal coordinate @p x in logical pixels.
    int tabDropSlot(qreal x) const;
    /// Sends an input event to the QML scene.
    void deliver(QEvent* event);
    /// Releases any stale Qt Quick mouse grab after a native QDrag finishes.
    void cancelPointerGrab();
    /// Whether a scene handles a key or a button of the user now: true
    /// only inside deliver() for a key, a mouse button or a touch. What a
    /// scene starts outside it is no choice of the user at the keyboard or
    /// the mouse. The press action of an accessibility client is such a
    /// start, and any program on the accessibility bus of the session can
    /// send it. GUI thread.
    static bool handlesUserPress() noexcept;
    void queryInputMethod(QInputMethodQueryEvent* event) const;
    QQuickItem* rootItem() const
    {
        return m_root.get();
    }
    QQuickItem* focusedItem() const;
    /// The pointer the chrome asks for at @p pos (logical pixels): the
    /// cursor of the topmost item there that sets one, an arrow otherwise.
    QCursor cursorAt(const QPointF& pos) const;

Q_SIGNALS:
    /// The scene needs rendering; the host schedules a frame.
    void updateRequested();

private:
    /// The component loaded (or failed): starts incubating the scene.
    void componentStatusChanged();
    /// Sets the tokens of the engine that cost something to change once the
    /// scene is made: followDesktop of Theme from the chrome scheme, so that
    /// a window with colors of its own never shows those of the shell, and the
    /// interface font and the look of the chrome, so that the scene is laid out
    /// once.
    void setTokensBeforeTheScene();
    /// Gives the radius, the density, the animations and the text size of
    /// ChromeController::chromeStyle() to Metrics and Motion. A value that the
    /// desktop does not give is the one that the engine started with.
    void applyStyle();
    /// The incubator finished (or failed): puts the scene in its window.
    void sceneCreated(bool ready);
    /// Gives the scene the keyboard focus, once it has a window.
    void focusScene();
    /// Puts the scene's offscreen window on the host window's screen, where
    /// the host window is, at @p size (logical pixels). Qt Quick's
    /// accessibility maps the items to the screen through the offscreen
    /// window, as it does for a QQuickWidget.
    void placeScene(const QSize& size);
    /// Finishes the scene now, for a frame that shows chrome before the
    /// background made it.
    void completeScene();
    /// Gives the scene its GPU device. Needs the scene and the device.
    bool initialize();
    /// Frees the render target and the texture: after a failed allocation,
    /// and from the destructor once the scene graph is invalidated.
    void releaseResources();
    /// Invalidates QQuickRenderControl and frees all QRhi resources before
    /// GpuDevice tears down and recreates QRhi after device loss.
    void releaseDeviceResources();

    AfterglowRender::GpuDevice& m_device;
    QWindow* m_host;
    // Before every object of the scene, so that it goes after them.
    std::unique_ptr<ChromeEngine> m_chromeEngine;
    QQmlComponent& m_component;
    QQmlEngine& m_engine;
    ChromeController* m_controller;
    QVariant m_designCorners; ///< Metrics.corners before the first applyStyle()
    QVariant m_designDensity; ///< Metrics.density, the same
    QVariant m_designTextScale; ///< Metrics.textScale, the same

    std::unique_ptr<ChromeIncubator> m_incubator;
    std::unique_ptr<ChromeRenderControl> m_control;
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QQuickItem> m_root;
    std::unique_ptr<QRhiTexture> m_texture;
    std::unique_ptr<QRhiRenderPassDescriptor> m_renderPass;
    std::unique_ptr<QRhiTextureRenderTarget> m_target;
    QSize m_size;
    QSize m_failedSize;
    qreal m_dpr = 0;
    bool m_dirty = true;
    bool m_wanted = false; ///< a frame needed the chrome before it was made
    bool m_initialized = false;
    bool m_failed = false;
    std::uint64_t m_serial = 0;
};

} // namespace Afterglow
