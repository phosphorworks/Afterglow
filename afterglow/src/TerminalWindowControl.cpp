// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
// What afterglow ctl and scripts ask of a window: the neighbors and edges
// of its panes, scrolls, its state and size, the font and the opacity, and
// the frames that it captures.
#include "TerminalWindow.h"
#include "app/NotificationCenter.h"
#include "chrome/ChromeController.h"
#include "chrome/ChromeLayer.h"
#include "DockArea.h"
#include "mux/MuxClient.h"

#include <AfterglowRender/FontSet.h>
#include <AfterglowRender/GpuDevice.h>
#include <AfterglowRender/RedactionRules.h>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <signal.h>

namespace Afterglow {

SplitTree* TerminalWindow::laidOutTree(const Pane* pane)
{
    const int tab = pane ? tabOf(pane) : -1;
    if (tab < 0 || !m_tabs[std::size_t(tab)]->splits)
        return nullptr;
    SplitTree& tree = *m_tabs[std::size_t(tab)]->splits;
    // Until a layout, a new pane has an empty rectangle, which lies left of
    // and above every other. The next frame lays the shown tab out anyway;
    // another tab's tree gets the area that it would show in.
    if (tab == m_currentTab)
        ensureLayout();
    else
        tree.layout(paneArea(), dividerPixels());
    return &tree;
}

Pane* TerminalWindow::neighborOf(const Pane* pane, SplitTree::Neighbor direction)
{
    const SplitTree* tree = laidOutTree(pane);
    return tree ? tree->neighbor(pane, direction) : nullptr;
}

std::array<Pane*, 4> TerminalWindow::neighborsOf(const Pane* pane)
{
    std::array<Pane*, 4> out{};
    // One layout for the four.
    if (const SplitTree* tree = laidOutTree(pane)) {
        for (const SplitTree::Neighbor side : {SplitTree::Neighbor::Left, SplitTree::Neighbor::Right,
                                               SplitTree::Neighbor::Up, SplitTree::Neighbor::Down})
            out[std::size_t(side)] = tree->neighbor(pane, side);
    }
    return out;
}

bool TerminalWindow::resizePane(Pane* pane, SplitTree::Neighbor direction, int cells)
{
    SplitTree* tree = cells > 0 ? laidOutTree(pane) : nullptr;
    if (!tree)
        return false;
    // The edges where the user sees them, or would in the pane's tab. A zoom
    // hides them: the resize goes to the tree without it, and the zoom ends,
    // and the tab shows, only when an edge moved. A pane with no edge on
    // that side changes nothing. A change of the zoom clears the dividers
    // until the next layout: none without a zoom, or a refusal leaves the
    // tab with no divider to drag.
    Pane* const zoomed = tree->zoomedPane();
    if (zoomed)
        tree->setZoomedPane(nullptr);
    const auto& metrics = m_renderer->fonts().fonts->metrics();
    const bool vertical = direction == SplitTree::Neighbor::Up || direction == SplitTree::Neighbor::Down;
    const bool changed = tree->resizePane(pane, direction, cells * (vertical ? metrics.cellHeight : metrics.cellWidth),
                                          dividerPixels(), minimumPaneSize(tree));
    if (zoomed)
        tree->setZoomedPane(zoomed);
    if (!changed)
        return false;
    if (const int tab = tabOf(pane); tab != m_currentTab)
        switchTab(tab);
    if (zoomed)
        setPaneZoom(nullptr);
    m_layoutSize = QSize();
    scheduleSessionLayout();
    scheduleRender();
    return true;
}

bool TerminalWindow::scrollsHistory(Pane* pane)
{
    // The alternate screen of a full-screen program has no history: the
    // keys go to the program.
    return pane && !pane->readTerminal([](const AfterglowVt::Terminal& t) {
        return t.modes().altScreen;
    });
}

qint64 TerminalWindow::jumpPrompts(Pane* pane, qint64 count)
{
    // A jump from a key, the menu, a script or afterglow ctl ends a coast.
    stopMomentumOf(pane);
    // One jump for each prompt, to the newest that there is.
    qint64 moved = 0;
    while (moved < std::abs(count) && pane->jumpToPrompt(count < 0 ? -1 : 1))
        ++moved;
    if (moved == 0)
        return 0;
    // Hint labels sit on the rows the view had, as in scrollPane.
    if (m_urlMode.active && m_urlMode.pane == pane)
        stopUrlMode();
    scheduleRender();
    return moved;
}

QString TerminalWindow::scrollFromControl(Pane* pane, const QString& unit, qint64 amount)
{
    Pane* const target = inputPane(pane);
    if (!target)
        return QStringLiteral("no pane");
    // No ID in the words: a client of a session knows the pane by the
    // daemon's.
    if (!scrollsHistory(target))
        return QStringLiteral("the pane shows a full-screen program, which has no scrollback");
    if (unit == QLatin1String("prompt")) {
        if (amount != 0 && jumpPrompts(target, amount) == 0)
            return QStringLiteral("the pane has no prompt %1")
                .arg(amount < 0 ? QStringLiteral("above") : QStringLiteral("below"));
        return {};
    }
    // Rows up are positive in scrollPane.
    double rows = 0;
    if (unit == QLatin1String("lines"))
        rows = -double(amount);
    else if (unit == QLatin1String("pages"))
        rows = -double(amount) * pageRows(target);
    else if (unit == QLatin1String("top"))
        rows = ScrollToEnd;
    else if (unit == QLatin1String("bottom"))
        rows = -ScrollToEnd;
    else
        return QStringLiteral("the unit is lines, pages, prompt, top or bottom");
    // At once, not eased: a read that follows sees the new view, also in a
    // tab that does not show, which no frame scrolls.
    settleScroll(target);
    if (scrollPane(target, rows, false))
        applyScroll(target, motion(target));
    return {};
}

void TerminalWindow::setNextPaneLaunch(bool hold, std::optional<std::string> input)
{
    m_holdNextPane = hold;
    m_inputNextPane = std::move(input);
}

double TerminalWindow::backgroundOpacity() const
{
    return m_opacityOverride.value_or(settings().window.backgroundOpacity);
}

namespace {

float clampedPoints(double points)
{
    return std::clamp(float(points), AfterglowRender::FontSpec::MinPoints, AfterglowRender::FontSpec::MaxPoints);
}

} // namespace

float TerminalWindow::fontPoints() const
{
    return m_fontPoints > 0 ? m_fontPoints : m_device.fontSpec().sizePoints;
}

bool TerminalWindow::hasOwnFontSize() const
{
    return m_fontPoints > 0;
}

float TerminalWindow::profileFontPoints() const
{
    // Font.size of the profile, when it differs from the base config's:
    // otherwise the window follows the size of all windows. A -o override
    // of Font.size wins over the profile, and gives both the same size.
    if (!m_profileSettings)
        return 0;
    const float size = settings().font.sizePoints;
    return size != m_baseSettings.settings().font.sizePoints ? clampedPoints(size) : 0.0F;
}

const AfterglowRender::FontSpec& TerminalWindow::fontSpec() const
{
    return m_renderer->fontSpec();
}

AfterglowRender::FontResources& TerminalWindow::fontResources()
{
    return m_renderer->fonts();
}

void TerminalWindow::applyFont()
{
    // The font of the window's profile, at the window's size. Windows whose
    // fonts are the same share one font set on the device.
    AfterglowRender::FontSpec spec = settings().font;
    spec.sizePoints = fontPoints();
    // The renderer always has the window's spec, so that a change of the
    // size of all windows (the device's) is a change here too.
    if (spec == m_renderer->fontSpec())
        return;
    m_renderer->setFontSpec(spec);
    // The renderer asks the device for this font, and the next layout gives
    // the panes their new cells (layoutStale()).
    scheduleRender();
}

void TerminalWindow::followProfileFont()
{
    // A size that the user chose for the window stays until a reset.
    if (!m_userFontSize)
        m_fontPoints = profileFontPoints();
    applyFont();
}

void TerminalWindow::setFontSize(double points, bool relative)
{
    m_fontPoints = clampedPoints(relative ? double(fontPoints()) + points : points);
    m_userFontSize = true;
    applyFont();
}

void TerminalWindow::resetFontSize()
{
    // The size of the window's profile, else the size of all windows.
    m_userFontSize = false;
    followProfileFont();
}

void TerminalWindow::setFontSizeOfAll(double points, bool relative)
{
    // A window with a size of its own, from the user or from its profile,
    // changes from that size. With a size of all, each window takes it.
    // Each window keeps the family of its profile.
    for (TerminalWindow* window : windows()) {
        if (!window->hasOwnFontSize())
            continue;
        if (relative) {
            window->setFontSize(points, true);
        } else if (window->profileFontPoints() > 0) {
            window->setFontSize(points, false);
        } else {
            window->resetFontSize();
        }
    }
    // The windows without a size of their own follow the device's
    // (GpuDevice::fontsChanged).
    if (relative) {
        m_device.adjustFontSize(float(points));
        return;
    }
    AfterglowRender::FontSpec spec = m_device.fontSpec();
    spec.sizePoints = clampedPoints(points);
    m_device.setFontSpec(spec);
}

void TerminalWindow::resetFontSizeOfAll()
{
    // Each window takes the font of its profile, the others the Font of the
    // config file.
    for (TerminalWindow* window : windows())
        window->resetFontSize();
    m_device.setFontSpec(m_baseSettings.settings().font);
}

void TerminalWindow::setOpacityOverride(double opacity)
{
    m_opacityOverride = std::clamp(opacity, 0.0, 1.0);
    applyWindowEffects();
}

void TerminalWindow::resetOpacityOverride()
{
    if (!std::exchange(m_opacityOverride, std::nullopt))
        return;
    applyWindowEffects();
}

bool TerminalWindow::redactionActive() const
{
    return m_redactionOverride.value_or(settings().privacy.enabled);
}

void TerminalWindow::setRedactionOverride(bool enabled)
{
    const bool was = redactionActive();
    m_redactionOverride = enabled;
    if (redactionActive() == was)
        return;
    updateTitle();
    updateChrome();
    scheduleRender();
}

void TerminalWindow::resetRedactionOverride()
{
    const bool was = redactionActive();
    if (!std::exchange(m_redactionOverride, std::nullopt))
        return;
    if (redactionActive() == was)
        return;
    updateTitle();
    updateChrome();
    scheduleRender();
}

void TerminalWindow::toggleRedaction()
{
    setRedactionOverride(!redactionActive());
}

bool TerminalWindow::redactionBarOpen() const
{
    return m_controller && m_controller->redactionBarOpen();
}

void TerminalWindow::setRedactionBarOpen(bool open)
{
    if (!m_controller || m_controller->redactionBarOpen() == open)
        return;
    m_controller->setRedactionBarOpen(open);
    m_layoutSize = QSize();
    updateChrome();
    updatePaletteActions();
    scheduleRender();
}

void TerminalWindow::toggleRedactionBar()
{
    setRedactionBarOpen(!redactionBarOpen());
}

QString TerminalWindow::addTemporaryRedactionPattern(const QString& pattern)
{
    if (m_temporaryRedactionPatterns.size() >= AfterglowRender::MaxRedactionPatterns) {
        return QStringLiteral("temporary redaction pattern limit reached (%1)")
            .arg(AfterglowRender::MaxRedactionPatterns);
    }
    const AfterglowRender::RedactionPatternValidation check = AfterglowRender::validateRedactionPattern(pattern);
    if (!check.valid)
        return check.message;
    m_temporaryRedactionPatterns.append(pattern);
    rebuildRedaction();
    updateTitle();
    updateChrome();
    scheduleRender();
    return {};
}

bool TerminalWindow::removeTemporaryRedactionPattern(int index)
{
    if (index < 0 || index >= m_temporaryRedactionPatterns.size())
        return false;
    m_temporaryRedactionPatterns.removeAt(index);
    rebuildRedaction();
    updateTitle();
    updateChrome();
    scheduleRender();
    return true;
}

bool TerminalWindow::removeTemporaryRedactionPattern(const QString& pattern)
{
    const qsizetype index = m_temporaryRedactionPatterns.indexOf(pattern);
    if (index < 0)
        return false;
    return removeTemporaryRedactionPattern(int(index));
}

void TerminalWindow::clearTemporaryRedactionPatterns()
{
    if (m_temporaryRedactionPatterns.isEmpty())
        return;
    m_temporaryRedactionPatterns.clear();
    rebuildRedaction();
    updateTitle();
    updateChrome();
    scheduleRender();
}

const QStringList& TerminalWindow::temporaryRedactionPatterns() const
{
    return m_temporaryRedactionPatterns;
}

void TerminalWindow::openSettings(const QString& page)
{
    QString program = QStandardPaths::findExecutable(QStringLiteral("facet"));
    if (program.isEmpty()) {
        const QString dir = QCoreApplication::applicationDirPath();
        if (!dir.isEmpty()) {
            const QFileInfo local(QDir(dir).filePath(QStringLiteral("facet")));
            if (local.isFile() && local.isExecutable())
                program = local.filePath();
        }
    }
    if (!program.isEmpty()) {
        QProcess process;
        process.setProgram(program);
        QStringList arguments{QStringLiteral("--module"), QStringLiteral("afterglow")};
        if (!page.isEmpty())
            arguments << QStringLiteral("--page") << page;
        process.setArguments(arguments);
        process.setChildProcessModifier([]() {
            sigset_t emptyMask;
            sigemptyset(&emptyMask);
            (void)::sigprocmask(SIG_SETMASK, &emptyMask, nullptr);
            std::signal(SIGPIPE, SIG_DFL);
        });
        if (process.startDetached())
            return;
    }
    if (!m_baseSettings.ensureFile()) {
        NotificationCenter::instance().showNotice(m_focused, tr("Could not open the settings"),
                                                  tr("%1 could not be created.").arg(m_baseSettings.path()));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_baseSettings.path()));
}

QVariantMap TerminalWindow::redactionState() const
{
    const PrivacySettings& p = settings().privacy;
    const QString mode = p.mode == AfterglowRender::RedactionMode::Blur ? QStringLiteral("blur")
        : p.mode == AfterglowRender::RedactionMode::Mask                ? QStringLiteral("mask")
                                                                        : QStringLiteral("block");
    return {{QStringLiteral("enabled"), redactionActive()},
            {QStringLiteral("mode"), mode},
            {QStringLiteral("redact_titles"), p.redactTitles},
            {QStringLiteral("redact_chrome"), p.redactChrome},
            {QStringLiteral("rules"), qint64(m_compiledRedaction ? m_compiledRedaction->ruleCount() : 0)},
            {QStringLiteral("bar_open"), redactionBarOpen()},
            {QStringLiteral("presets"), qint64(p.presets.size())},
            {QStringLiteral("saved_patterns"), qint64(p.patterns.size())},
            {QStringLiteral("temporary_patterns"), m_temporaryRedactionPatterns}};
}

void TerminalWindow::setPaneHeadersOverride(bool visible)
{
    const bool was = paneHeadersVisible();
    const bool changed = m_paneHeadersOverride != visible;
    m_paneHeadersOverride = visible;
    if (paneHeadersVisible() == was) {
        if (changed && overviewShowing())
            scheduleRender();
        return;
    }
    m_layoutSize = QSize();
    updateChrome();
    updatePaletteActions();
    scheduleRender();
}

void TerminalWindow::resetPaneHeadersOverride()
{
    const bool was = paneHeadersVisible();
    if (!std::exchange(m_paneHeadersOverride, std::nullopt))
        return;
    if (paneHeadersVisible() == was) {
        if (overviewShowing())
            scheduleRender();
        return;
    }
    m_layoutSize = QSize();
    updateChrome();
    updatePaletteActions();
    scheduleRender();
}

QVariantMap TerminalWindow::paneHeadersState() const
{
    const WindowSettings& ws = settings().window;
    const QString configured = ws.paneHeaders == WindowSettings::PaneHeaders::Always ? QStringLiteral("always")
        : ws.paneHeaders == WindowSettings::PaneHeaders::Auto                        ? QStringLiteral("auto")
                                                                                     : QStringLiteral("never");
    const QString overrideState = !m_paneHeadersOverride.has_value() ? QString()
        : *m_paneHeadersOverride                                     ? QStringLiteral("on")
                                                                     : QStringLiteral("off");
    return {{QStringLiteral("visible"), paneHeadersVisible()},
            {QStringLiteral("configured"), configured},
            {QStringLiteral("override"), overrideState},
            {QStringLiteral("height"), ws.paneHeaderHeight}};
}

bool TerminalWindow::isPaneZoomed(const Pane* pane) const
{
    const int tab = pane ? tabOf(pane) : -1;
    if (tab < 0 || !m_tabs[std::size_t(tab)]->splits)
        return false;
    return m_tabs[std::size_t(tab)]->splits->zoomedPane() == pane;
}

QVariantMap TerminalWindow::paneZoomState(const Pane* pane) const
{
    const int tab = pane ? tabOf(pane) : -1;
    if (tab < 0 || !m_tabs[std::size_t(tab)]->splits)
        return {};
    const SplitTree& splits = *m_tabs[std::size_t(tab)]->splits;
    const Pane* zoomed = splits.zoomedPane();
    return {{QStringLiteral("zoomed"), zoomed != nullptr},
            {QStringLiteral("zoomed_pane"), zoomed ? qint64(zoomed->id()) : qint64(0)},
            {QStringLiteral("pane_count"), splits.paneCount()}};
}

QString TerminalWindow::setPaneZoomState(Pane* pane, const QString& state)
{
    const bool on = state == QLatin1String("on");
    const bool off = state == QLatin1String("off");
    const bool toggle = state == QLatin1String("toggle");
    if (!on && !off && !toggle)
        return QStringLiteral("zoom state is on, off or toggle");
    const int tabIndex = pane ? tabOf(pane) : -1;
    if (tabIndex < 0 || !m_tabs[std::size_t(tabIndex)]->splits)
        return QStringLiteral("no pane");
    // The overview restores the zooms that it saw at its open: changing zoom
    // while it is open or easing would hide cards or be undone on close.
    if (overviewShowing())
        return QStringLiteral("cannot change pane zoom while the overview is open");
    Tab& tab = *m_tabs[std::size_t(tabIndex)];
    SplitTree& splits = *tab.splits;
    const bool wantZoom = on || (toggle && !splits.zoomedPane());
    if (wantZoom && splits.paneCount() < 2)
        return QStringLiteral("cannot zoom the only pane in its tab");
    Pane* const nextZoom = wantZoom ? pane : nullptr;
    if (tabIndex == m_currentTab) {
        if (nextZoom && m_focused != nextZoom)
            setFocusedPane(nextZoom);
        if (splits.zoomedPane() != nextZoom)
            setPaneZoom(nextZoom);
    } else {
        if (nextZoom)
            tab.focused = nextZoom;
        if (splits.zoomedPane() != nextZoom) {
            splits.setZoomedPane(nextZoom);
            updateChrome();
            scheduleSessionLayout();
            scheduleRender();
        }
    }
    return {};
}

void TerminalWindow::rebuildRedaction()
{
    const PrivacySettings& p = settings().privacy;
    AfterglowRender::RedactionConfig cfg;
    cfg.enabled = p.enabled;
    cfg.mode = p.mode;
    cfg.maskChar = p.maskChar;
    cfg.patterns = p.patterns;
    cfg.temporaryPatterns = m_temporaryRedactionPatterns;
    cfg.presets = p.presets;
    m_compiledRedaction = AfterglowRender::CompiledRedaction::compile(cfg);
}

bool TerminalWindow::frameRedacting() const
{
    return m_screenshotRedact || redactionActive();
}

const AfterglowRender::CompiledRedaction* TerminalWindow::activePaneRedaction() const
{
    return frameRedacting() && m_compiledRedaction && m_compiledRedaction->hasRules() ? m_compiledRedaction.get()
                                                                                      : nullptr;
}

const AfterglowRender::CompiledRedaction* TerminalWindow::activeChromeRedaction() const
{
    return frameRedacting() && settings().privacy.redactChrome && m_compiledRedaction && m_compiledRedaction->hasRules()
        ? m_compiledRedaction.get()
        : nullptr;
}

QString TerminalWindow::displayTitle(const QString& text) const
{
    if (!frameRedacting() || !settings().privacy.redactTitles || !m_compiledRedaction
        || !m_compiledRedaction->hasRules())
        return text;
    return m_compiledRedaction->redactText(text);
}

QString TerminalWindow::displayChromeText(const QString& text) const
{
    if (!frameRedacting() || !settings().privacy.redactChrome || !m_compiledRedaction
        || !m_compiledRedaction->hasRules())
        return text;
    return m_compiledRedaction->redactText(text);
}

QVariantMap TerminalWindow::displayStatus(const QVariantMap& status) const
{
    if (!frameRedacting() || !settings().privacy.redactTitles || !m_compiledRedaction
        || !m_compiledRedaction->hasRules() || status.isEmpty())
        return status;
    QVariantMap out = status;
    if (const auto it = out.find(QStringLiteral("text")); it != out.end()) {
        const QString text = it.value().toString();
        if (!text.isEmpty())
            it.value() = m_compiledRedaction->redactText(text);
    }
    return out;
}

QString TerminalWindow::setWindowState(const QString& state, int cols, int rows)
{
    if (m_quick)
        return QStringLiteral("the quick terminal has its own size and place");
    constexpr Qt::WindowStates filling = Qt::WindowFullScreen | Qt::WindowMaximized;
    const bool fullScreen = state == QLatin1String("fullscreen"), maximized = state == QLatin1String("maximized"),
               normal = state == QLatin1String("normal");
    if (!state.isEmpty() && !fullScreen && !maximized && !normal)
        return QStringLiteral("the state is fullscreen, maximized or normal");
    // Before anything changes: a refused size leaves the state as it was.
    const bool sized = cols > 0 && rows > 0;
    if (sized && (fullScreen || maximized || (state.isEmpty() && (windowState() & filling))))
        return QStringLiteral("a full-screen or maximized window takes no size: make it normal with the size");
    m_sizeWhenNormal.reset();
    const QSize size = sized ? windowSizeFor(cols, rows, -1, m_focused) : QSize();
    if (normal && (windowState() & filling)) {
        // The window is normal only when the compositor says so: until then
        // a size would go to the maximized window, and then Qt gives the
        // window back the size that it had before (QWaylandXdgSurface).
        // The size waits for the compositor's state (event()).
        if (sized)
            m_sizeWhenNormal = size;
        showNormal();
        return {};
    }
    if (fullScreen)
        showFullScreen();
    else if (maximized)
        showMaximized();
    else if (normal)
        showNormal();
    if (sized)
        resizeToPixels(size);
    return {};
}

QSize TerminalWindow::windowSizeFor(int cols, int rows, int tabCount, const Pane* pane) const
{
    // The grid of one pane with its padding, inside the pane's docks and
    // the window's, below the tab bar. A grid below the panes' minimum is
    // that minimum: the window docks' look below sees the room that the
    // pane would take, not a grid that no layout gives a pane.
    const auto& m = m_renderer->fonts().fonts->metrics();
    const int pad = int(std::lround(settings().window.padding * devicePixelRatio()));
    const QSize grid = QSize(cols * m.cellWidth + 2 * pad, rows * m.cellHeight + 2 * pad + paneHeaderPixels())
                           .expandedTo(minimumPaneSize());
    const QSize size = grid + dockRoom(pane);
    // A tab_bar dock replaces the bar once the window has room for it, as
    // it has at this size: then the bar takes no room. Whether it fits at
    // the size that the window has now does not count. With the grid at
    // least the minimum, every window dock fits at this size.
    bool dockBar = false;
    layoutDocks(QRect(QPoint(0, 0), size), nullptr, &dockBar);
    const int barHeight = (dockBar ? 0 : policyTabBarHeight(tabCount)) + redactionBarPixels();
    return size + QSize(0, barHeight);
}

void TerminalWindow::resizeToPixels(const QSize& pixels)
{
    const double dpr = devicePixelRatio();
    resize(int(std::lround(pixels.width() / dpr)), int(std::lround(pixels.height() / dpr)));
}

void TerminalWindow::keepFocus(Pane* pane)
{
    const int tab = pane ? tabOf(pane) : -1;
    if (tab < 0)
        return;
    if (tab != m_currentTab)
        switchTab(tab);
    setFocusedPane(pane);
}

void TerminalWindow::setTabTitle(Pane* pane, const QString& title)
{
    const int tab = pane ? tabOf(pane) : -1;
    if (tab < 0 || m_tabs[std::size_t(tab)]->title == title)
        return;
    m_tabs[std::size_t(tab)]->title = title;
    // As the Rename Tab prompt: the chrome and the session's layout follow.
    Q_EMIT tabsChanged();
}

void TerminalWindow::captureFrame(Pane* pane, CaptureScope scope, CaptureReply reply, bool redact)
{
    if (m_device.recoveryState() == AfterglowRender::GpuDevice::RecoveryState::Failed) {
        reply(QStringLiteral("the GPU device was lost"), QStringLiteral("failed"), {});
        return;
    }
    const QString windowHidden = QStringLiteral("the window is not on screen");
    if (!isExposed() || windowState() == Qt::WindowMinimized || (m_quick && !m_quickShown)) {
        reply(windowHidden, QStringLiteral("not_shown"), {});
        return;
    }
    Pane* host = hostOf(pane);
    if (scope != CaptureScope::Window && (!m_splits || tabOf(host) != m_currentTab)) {
        reply(QStringLiteral("the pane is not on screen"), QStringLiteral("not_shown"), {});
        return;
    }
    // The session panes that the capture draws, with the screens that the
    // daemon held while they did not show: the capture waits for them, as a
    // read of the text does (Pane::refreshSession). One wait for all.
    if (m_session) {
        const std::vector<Pane*> cards = overviewCards();
        std::map<std::uint32_t, std::uint64_t> tickets;
        for (Pane* p : panes()) {
            if (!paneSeen(p, cards))
                continue;
            if (const std::uint64_t ticket = p->askSessionRefresh())
                tickets[p->sessionPaneId()] = ticket;
        }
        if (!tickets.empty())
            m_session->waitRefreshed(tickets);
    }
    auto capture = std::make_shared<PendingCapture>();
    capture->scope = scope;
    capture->target = host;
    capture->reply = std::move(reply);
    capture->deadline = QDeadlineTimer(CaptureTimeoutMs);
    capture->redact = redact;
    m_pendingCaptures.push_back(capture);
    armCaptureTimer();
    scheduleRender();
}

bool TerminalWindow::captureWaits(const PendingCapture& capture) const
{
    // The frame answers these: not_shown for the overview.
    if (capture.scope == CaptureScope::Window || !capture.target || overviewShowing())
        return false;
    // A tab switch blends two tabs.
    if (tabSwitching())
        return true;
    // A pane that is not drawn keeps the motion it had: it would wait for good.
    if (capture.scope != CaptureScope::Pane || !paneLaidOut(capture.target))
        return false;
    // A pane on the way to its place (a split, a resize, a swap) is cut
    // where it settles.
    const auto motion = m_motion.find(capture.target.data());
    return motion != m_motion.end() && motion->second->rect.isAnimating();
}

void TerminalWindow::prepareCaptures(std::vector<std::shared_ptr<PendingCapture>>& tempRedacted)
{
    // After the frame's animations advanced: what waits is decided on the
    // state that this frame draws.
    bool waiting = false;
    const bool alreadyRedacted = redactionActive();
    for (const auto& capture : m_pendingCaptures) {
        // Asked already: the redraw after a Retry frame serves it.
        if (capture->ticket)
            continue;
        if (captureWaits(*capture)) {
            // The frames go on while it waits: its bound is on a frame, not
            // on the wait. No readback until then.
            capture->deadline.setRemainingTime(CaptureTimeoutMs);
            waiting = true;
            continue;
        }
        if (capture->redact && !alreadyRedacted) {
            tempRedacted.push_back(capture);
            continue;
        }
        // The renderer runs it inside this window's render(), and the window
        // answers its captures before it frees the renderer.
        capture->ticket =
            m_renderer->captureNextFrame([this, weak = std::weak_ptr<PendingCapture>(capture)](QImage image) {
                if (auto drawn = weak.lock())
                    captureDrawn(drawn, image);
            });
    }
    if (waiting)
        armCaptureTimer();
}

void TerminalWindow::runRedactedCaptures(const std::vector<std::shared_ptr<PendingCapture>>& captures,
                                         const std::vector<AfterglowRender::WindowRenderer::Pane>& basePanes,
                                         const std::vector<std::pair<QRect, std::uint32_t>>& shading,
                                         std::uint32_t clear, std::uint8_t backgroundAlpha,
                                         const QVariantList& basePaneTitles, const QVariantList& basePaneHeaders)
{
    if (captures.empty())
        return;
    QImage image;
    {
        m_screenshotRedact = true;
        AfterglowRender::WindowRenderer::Overview savedOverview = m_renderer->overview();
        AfterglowRender::WindowRenderer::TabTransition savedTransition = m_renderer->tabTransition();
        AfterglowRender::WindowRenderer::PaneEffects savedEffects = m_renderer->paneEffects();
        const bool hadOverviewTabs = !savedOverview.otherTabs.empty();
        const bool hadTransitionFrom = !savedTransition.from.panes.empty();
        const bool hadClosingGhost = savedEffects.closing.has_value();

        const auto restore = qScopeGuard([&] {
            m_screenshotRedact = false;
            if (hadOverviewTabs)
                m_renderer->setOverview(std::move(savedOverview));
            if (hadTransitionFrom)
                m_renderer->setTabTransition(std::move(savedTransition));
            if (hadClosingGhost)
                m_renderer->setPaneEffects(std::move(savedEffects));
            m_controller->setPaneTitles(basePaneTitles);
            m_controller->setPaneHeaders(basePaneHeaders);
            updateChrome();
        });

        const AfterglowRender::CompiledRedaction* paneRules = activePaneRedaction();
        const AfterglowRender::CompiledRedaction* chromeRules = activeChromeRedaction();
        auto redactPane = [&](AfterglowRender::WindowRenderer::Pane& wp) {
            wp.params.redaction = paneRules;
            for (auto& dock : wp.docks)
                dock.redaction = chromeRules;
            if (wp.overlay && wp.overlay->popup) {
                wp.overlay->popup->title = displayTitle(QString::fromStdString(wp.overlay->popup->title)).toStdString();
                wp.overlay->popup->footer =
                    displayTitle(QString::fromStdString(wp.overlay->popup->footer)).toStdString();
            }
        };

        std::vector<AfterglowRender::WindowRenderer::Pane> redactedPanes = basePanes;
        for (auto& wp : redactedPanes)
            redactPane(wp);

        if (hadOverviewTabs) {
            AfterglowRender::WindowRenderer::Overview redactedOverview = savedOverview;
            for (auto& tab : redactedOverview.otherTabs) {
                for (auto& wp : tab.panes)
                    redactPane(wp);
            }
            m_renderer->setOverview(std::move(redactedOverview));
        }
        if (hadTransitionFrom) {
            AfterglowRender::WindowRenderer::TabTransition redactedTransition = savedTransition;
            for (auto& wp : redactedTransition.from.panes)
                redactPane(wp);
            m_renderer->setTabTransition(std::move(redactedTransition));
        }
        if (hadClosingGhost) {
            AfterglowRender::WindowRenderer::PaneEffects redactedEffects = savedEffects;
            redactPane(*redactedEffects.closing);
            m_renderer->setPaneEffects(std::move(redactedEffects));
        }

        const float overviewFade = 1.0f - float(std::clamp(m_overview.amount.value(), 0.0, 1.0));
        std::vector<AfterglowRender::WindowRenderer::Pane> redactedDocks;
        for (const auto& dock : m_docks) {
            if (dock->rect().isEmpty())
                continue;
            AfterglowRender::WindowRenderer::Pane wp;
            wp.opacity = dock->hidesInOverview() ? overviewFade : 1.0f;
            wp.snapshot = &dock->snapshot();
            wp.params.rect = dock->rect();
            wp.params.contentOrigin = dock->rect().topLeft();
            wp.params.backgroundAlpha = backgroundAlpha;
            wp.params.textBlinkOn = m_textBlinkOn;
            wp.params.redaction = chromeRules;
            redactedDocks.push_back(wp);
        }
        m_renderer->setDocks(std::move(redactedDocks));

        const bool multiple = m_splits && m_splits->paneCount() > 1;
        m_controller->setPaneTitles(buildPaneTitles(redactedPanes, multiple));
        m_controller->setPaneHeaders(buildPaneHeaders(redactedPanes));
        updateChrome();
        QRhiTexture* chrome = nullptr;
        if (chromeVisible()) {
            m_chrome->renderIfNeeded(m_renderer->pixelSize());
            chrome = m_chrome->texture();
        }

        if (!m_renderer->pixelSize().isEmpty()) {
            try {
                image = m_renderer->renderToImage(m_renderer->pixelSize(), redactedPanes, shading, clear, chrome,
                                                  m_chrome->serial(), true);
            } catch (...) {
                image = {};
            }
        }
    }
    for (const auto& capture : captures) {
        if (std::find(m_pendingCaptures.begin(), m_pendingCaptures.end(), capture) != m_pendingCaptures.end())
            captureDrawn(capture, image);
    }
}

void TerminalWindow::captureDrawn(const std::shared_ptr<PendingCapture>& capture, const QImage& image)
{
    capture->ticket = 0;
    if (image.isNull()) {
        finishCapture(capture, QStringLiteral("the frame could not be read"), QStringLiteral("failed"));
        return;
    }
    const QString paneHidden = QStringLiteral("the pane is not on screen");
    Pane* target = capture->target;
    QRect crop = image.rect();
    if (capture->scope != CaptureScope::Window) {
        // The pane can close, or its tab go to the background, before the frame.
        if (!target || !m_splits || tabOf(target) != m_currentTab) {
            finishCapture(capture, paneHidden, QStringLiteral("not_shown"));
            return;
        }
        // The overview draws cards, not the layout.
        if (overviewShowing()) {
            finishCapture(capture, QStringLiteral("the overview shows"), QStringLiteral("not_shown"));
            return;
        }
        crop = paneArea();
        if (capture->scope == CaptureScope::Pane) {
            if (!paneLaidOut(target)) {
                finishCapture(capture, paneHidden, QStringLiteral("not_shown"));
                return;
            }
            crop = m_splits->rectOf(target);
        }
    }
    crop = crop.intersected(image.rect());
    if (crop.isEmpty()) {
        finishCapture(capture, paneHidden, QStringLiteral("not_shown"));
        return;
    }
    finishCapture(capture, {}, {}, crop == image.rect() ? image : image.copy(crop));
}

void TerminalWindow::finishCapture(std::shared_ptr<PendingCapture> capture, const QString& error, const QString& code,
                                   const QImage& image)
{
    std::erase(m_pendingCaptures, capture);
    if (capture->ticket)
        m_renderer->cancelCapture(std::exchange(capture->ticket, 0));
    armCaptureTimer();
    if (const CaptureReply reply = std::exchange(capture->reply, {}))
        reply(error, code, image);
}

void TerminalWindow::abortCaptures(const QString& error, const QString& code)
{
    m_captureTimer.stop();
    for (const auto& capture : std::exchange(m_pendingCaptures, {})) {
        if (capture->ticket)
            m_renderer->cancelCapture(std::exchange(capture->ticket, 0));
        if (const CaptureReply reply = std::exchange(capture->reply, {}))
            reply(error, code, {});
    }
}

void TerminalWindow::expireCaptures()
{
    const auto pending = m_pendingCaptures;
    for (const auto& capture : pending) {
        if (capture->deadline.hasExpired()) {
            finishCapture(capture, QStringLiteral("no frame was drawn in time"), QStringLiteral("failed"));
        }
    }
    armCaptureTimer();
}

void TerminalWindow::armCaptureTimer()
{
    std::optional<qint64> first;
    for (const auto& capture : m_pendingCaptures) {
        const qint64 left = capture->deadline.remainingTime();
        if (!first || left < *first)
            first = left;
    }
    if (first) {
        m_captureTimer.start(int(*first));
    } else {
        m_captureTimer.stop();
    }
}

} // namespace Afterglow
