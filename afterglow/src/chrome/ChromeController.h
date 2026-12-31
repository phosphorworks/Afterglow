// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "config/Settings.h"

#include <QColor>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <QVariantList>

namespace Afterglow {

/// The state and requests the window chrome (tab bar, command palette,
/// search bar) binds to. Owned by a TerminalWindow, read by QML.
class ChromeController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap scriptDialog READ scriptDialog NOTIFY scriptDialogChanged)
    Q_PROPERTY(QString scriptStatus READ scriptStatus NOTIFY scriptStatusChanged)
    Q_PROPERTY(QVariantMap history READ history NOTIFY historyChanged)
    Q_PROPERTY(bool searchRegex READ searchRegex WRITE setSearchRegex NOTIFY searchRegexChanged)
    Q_PROPERTY(QString keyMode READ keyMode NOTIFY keyModeChanged)
    Q_PROPERTY(QString keyModeName READ keyModeName NOTIFY keyModeChanged)
    Q_PROPERTY(QStringList keyModeKeys READ keyModeKeys NOTIFY keyModeChanged)
    /// The tab on screen sends what the user types to all of its panes.
    Q_PROPERTY(bool syncInput READ syncInput NOTIFY syncInputChanged)
    /// The focused pane is read-only (Pane::readOnly).
    Q_PROPERTY(bool readOnly READ readOnly NOTIFY readOnlyChanged)
    /// The pane overview covers the panes: open, or still easing open or
    /// shut (TerminalWindow::overviewShowing()).
    Q_PROPERTY(bool overviewShowing READ overviewShowing NOTIFY overviewShowingChanged)
    /// Where the overview's cards show, in logical pixels: the window less
    /// the tab bar and the window docks that stay over the overview.
    Q_PROPERTY(QRectF overviewArea READ overviewArea NOTIFY overviewAreaChanged)
    /// The height of the strip that the bottom badges take at the foot of
    /// overviewArea, in logical pixels. Chrome.qml sets it from the key-mode
    /// badge, and the overview keeps its cards above it.
    Q_PROPERTY(qreal badgeStrip READ badgeStrip WRITE setBadgeStrip NOTIFY badgeStripChanged)
    Q_PROPERTY(QStringList tabTitles READ tabTitles NOTIFY tabsChanged)
    Q_PROPERTY(QVariantList tabStatus READ tabStatus NOTIFY tabStatusChanged)
    Q_PROPERTY(QVariantList tabContexts READ tabContexts NOTIFY tabContextsChanged)
    /// Per tab: { count, zoomed }, the total panes in the tab and whether one is zoomed.
    Q_PROPERTY(QVariantList tabPanes READ tabPanes NOTIFY tabPanesChanged)
    /// Window.decorations: false hides the title bar so the tab strip extends flush to y = 0.
    Q_PROPERTY(bool decorations READ decorations NOTIFY decorationsChanged)
    /// Per tab: the color of its Tab Color as #rrggbb, empty for none.
    Q_PROPERTY(QStringList tabColors READ tabColors NOTIFY tabColorsChanged)
    Q_PROPERTY(QVariantMap agentMarker READ agentMarker NOTIFY agentMarkerChanged)
    Q_PROPERTY(QVariantList urlHints READ urlHints NOTIFY urlHintsChanged)
    Q_PROPERTY(QVariantMap unicodeInput READ unicodeInput NOTIFY unicodeInputChanged)
    Q_PROPERTY(QString chromeScheme READ chromeScheme NOTIFY chromeSchemeChanged)
    /// WindowSettings::interfaceFont, for Metrics.uiFont.
    Q_PROPERTY(QString interfaceFont READ interfaceFont NOTIFY interfaceFontChanged)
    /// The colors of the window's terminal theme for the chrome, used while
    /// chromeScheme is "theme": whether the background is darker than the
    /// foreground, and the roles for Theme.palette (ThemeRoles::designPalette).
    /// The second hue where the chrome needs one (a tab dropped here) is
    /// Theme.target, the tertiary role of that palette.
    Q_PROPERTY(bool chromeThemeDark READ chromeThemeDark NOTIFY chromeThemeChanged)
    Q_PROPERTY(QVariantMap chromeThemePalette READ chromeThemePalette NOTIFY chromeThemeChanged)
    Q_PROPERTY(QColor chromeDividerColor READ chromeDividerColor WRITE setChromeDividerColor NOTIFY chromeTokensChanged)
    Q_PROPERTY(QColor chromeAccentColor READ chromeAccentColor WRITE setChromeAccentColor NOTIFY chromeTokensChanged)
    Q_PROPERTY(QColor chromeDesktopColor READ chromeDesktopColor WRITE setChromeDesktopColor NOTIFY chromeTokensChanged)
    Q_PROPERTY(QColor focusFrameColor READ focusFrameColor NOTIFY chromeTokensChanged)
    Q_PROPERTY(QColor chromeBellColor READ chromeBellColor WRITE setChromeBellColor NOTIFY chromeTokensChanged)
    Q_PROPERTY(int currentTab READ currentTab NOTIFY tabsChanged)
    Q_PROPERTY(int tabBarHeight READ tabBarHeight NOTIFY tabsChanged)
    Q_PROPERTY(bool tabDropActive READ tabDropActive NOTIFY tabDropActiveChanged)
    Q_PROPERTY(int tabDropIndex READ tabDropIndex NOTIFY tabDropIndexChanged)
    Q_PROPERTY(QRectF paneArea READ paneArea NOTIFY paneAreaChanged)
    Q_PROPERTY(QVariantList actions READ actions NOTIFY actionsChanged)
    Q_PROPERTY(bool paletteOpen READ paletteOpen WRITE setPaletteOpen NOTIFY paletteOpenChanged)
    Q_PROPERTY(bool searchOpen READ searchOpen WRITE setSearchOpen NOTIFY searchOpenChanged)
    Q_PROPERTY(QString searchStatus READ searchStatus NOTIFY searchStatusChanged)
    Q_PROPERTY(QVariantMap searchState READ searchState NOTIFY searchStatusChanged)
    Q_PROPERTY(QVariantList paneTitles READ paneTitles NOTIFY paneTitlesChanged)
    Q_PROPERTY(QVariantList paneHeaders READ paneHeaders NOTIFY paneHeadersChanged)
    Q_PROPERTY(QVariantMap paneDropPreview READ paneDropPreview NOTIFY paneDropPreviewChanged)
    Q_PROPERTY(QVariantMap paneDragSource READ paneDragSource NOTIFY paneDragSourceChanged)
    Q_PROPERTY(bool pasteConfirmOpen READ pasteConfirmOpen NOTIFY pasteConfirmChanged)
    Q_PROPERTY(QString pastePreview READ pastePreview NOTIFY pasteConfirmChanged)
    Q_PROPERTY(int pasteLines READ pasteLines NOTIFY pasteConfirmChanged)
    Q_PROPERTY(int pasteHiddenBytes READ pasteHiddenBytes NOTIFY pasteConfirmChanged)
    Q_PROPERTY(bool clipboardPromptOpen READ clipboardPromptOpen NOTIFY clipboardPromptChanged)
    Q_PROPERTY(QString clipboardPromptText READ clipboardPromptText NOTIFY clipboardPromptChanged)
    Q_PROPERTY(QString clipboardPromptName READ clipboardPromptName NOTIFY clipboardPromptChanged)
    Q_PROPERTY(QVariantMap contextMenu READ contextMenu NOTIFY contextMenuChanged)
    Q_PROPERTY(QVariantMap titlePrompt READ titlePrompt NOTIFY titlePromptChanged)
    Q_PROPERTY(QVariantMap confirmPrompt READ confirmPrompt NOTIFY confirmPromptChanged)
    Q_PROPERTY(QVariantMap transferPrompt READ transferPrompt NOTIFY transferPromptChanged)
    Q_PROPERTY(QVariantList transferPrompts READ transferPrompts NOTIFY transferPromptChanged)
    Q_PROPERTY(QVariantMap transferCard READ transferCard NOTIFY transferCardChanged)
    Q_PROPERTY(QVariantMap whatsNewDialog READ whatsNewDialog NOTIFY whatsNewDialogChanged)
    Q_PROPERTY(QVariantMap updateToast READ updateToast NOTIFY updateToastChanged)
    Q_PROPERTY(bool redactionBarOpen READ redactionBarOpen WRITE setRedactionBarOpen NOTIFY redactionBarOpenChanged)
    Q_PROPERTY(
        qreal redactionBarHeight READ redactionBarHeight WRITE setRedactionBarHeight NOTIFY redactionBarHeightChanged)
    Q_PROPERTY(bool redactionActive READ redactionActive NOTIFY redactionStateChanged)
    Q_PROPERTY(int redactionPresetCount READ redactionPresetCount NOTIFY redactionStateChanged)
    Q_PROPERTY(int redactionSavedCount READ redactionSavedCount NOTIFY redactionStateChanged)
    Q_PROPERTY(QStringList temporaryRedactionPatterns READ temporaryRedactionPatterns NOTIFY redactionStateChanged)
    Q_PROPERTY(QString redactionDraft READ redactionDraft WRITE setRedactionDraft NOTIFY redactionDraftChanged)
    Q_PROPERTY(QString redactionDraftError READ redactionDraftError NOTIFY redactionDraftChanged)
    Q_PROPERTY(bool redactionDraftValid READ redactionDraftValid NOTIFY redactionDraftChanged)
    Q_PROPERTY(int maxTemporaryRedactionPatterns READ maxTemporaryRedactionPatterns CONSTANT)

public:
    using QObject::QObject;
    QVariantMap scriptDialog() const
    {
        return m_scriptDialog;
    }
    void setScriptDialog(const QVariantMap& value)
    {
        if (m_scriptDialog != value) {
            m_scriptDialog = value;
            Q_EMIT scriptDialogChanged();
        }
    }
    /// @p action is the id of the chosen action of an entry with actions.
    Q_INVOKABLE void answerScriptDialog(bool accepted, const QString& value, const QString& action = {})
    {
        Q_EMIT scriptDialogAnswered(accepted, value, action);
    }
    QString scriptStatus() const
    {
        return m_scriptStatus;
    }
    void setScriptStatus(const QString& value)
    {
        if (m_scriptStatus != value) {
            m_scriptStatus = value;
            Q_EMIT scriptStatusChanged();
        }
    }
    QVariantMap history() const
    {
        return m_history;
    }
    void setHistory(const QVariantMap& value)
    {
        if (m_history != value) {
            m_history = value;
            Q_EMIT historyChanged();
        }
    }
    Q_INVOKABLE void scrollHistory(double value)
    {
        Q_EMIT historyRequested(value);
    }
    bool searchRegex() const
    {
        return m_searchRegex;
    }
    void setSearchRegex(bool value)
    {
        if (m_searchRegex != value) {
            m_searchRegex = value;
            Q_EMIT searchRegexChanged();
        }
    }
    bool syncInput() const
    {
        return m_syncInput;
    }
    void setSyncInput(bool value)
    {
        if (m_syncInput != value) {
            m_syncInput = value;
            Q_EMIT syncInputChanged();
        }
    }
    bool readOnly() const
    {
        return m_readOnly;
    }
    void setReadOnly(bool value)
    {
        if (m_readOnly != value) {
            m_readOnly = value;
            Q_EMIT readOnlyChanged();
        }
    }
    QString keyMode() const
    {
        return m_keyMode;
    }
    QString keyModeName() const
    {
        return m_keyModeName;
    }
    QStringList keyModeKeys() const
    {
        return m_keyModeKeys;
    }
    void setKeyMode(const QString& value, const QString& name = {}, const QStringList& keys = {})
    {
        if (m_keyMode != value || m_keyModeName != name || m_keyModeKeys != keys) {
            m_keyMode = value;
            m_keyModeName = name;
            m_keyModeKeys = keys;
            Q_EMIT keyModeChanged();
        }
    }
    bool overviewShowing() const
    {
        return m_overviewShowing;
    }
    void setOverviewShowing(bool showing)
    {
        if (m_overviewShowing != showing) {
            m_overviewShowing = showing;
            Q_EMIT overviewShowingChanged();
        }
    }
    QRectF overviewArea() const
    {
        return m_overviewArea;
    }
    void setOverviewArea(const QRectF& area)
    {
        if (m_overviewArea != area) {
            m_overviewArea = area;
            Q_EMIT overviewAreaChanged();
        }
    }
    qreal badgeStrip() const
    {
        return m_badgeStrip;
    }
    void setBadgeStrip(qreal height)
    {
        if (m_badgeStrip != height) {
            m_badgeStrip = height;
            Q_EMIT badgeStripChanged();
        }
    }

    QStringList tabTitles() const
    {
        return m_tabTitles;
    }
    int currentTab() const
    {
        return m_currentTab;
    }
    int tabBarHeight() const
    {
        return m_tabBarHeight;
    }
    bool tabDropActive() const
    {
        return m_tabDropActive;
    }
    void setTabDropActive(bool value)
    {
        if (m_tabDropActive != value) {
            m_tabDropActive = value;
            Q_EMIT tabDropActiveChanged();
        }
    }
    /// Insertion slot index (0..tabCount) shown in TabBar during a drop, or -1 when inactive.
    int tabDropIndex() const
    {
        return m_tabDropIndex;
    }
    void setTabDropIndex(int index)
    {
        if (m_tabDropIndex != index) {
            m_tabDropIndex = index;
            Q_EMIT tabDropIndexChanged();
        }
    }
    /// Starts a system drag of tab @p index, as the tab follows the pointer
    /// outside the window. @p look is the tab under the pointer (TabDragImage.h).
    Q_INVOKABLE void startTabDrag(int index, qreal grabX, qreal grabY, const QVariantMap& look)
    {
        Q_EMIT tabDragRequested(index, QPointF(grabX, grabY), look);
    }
    /// Tracks an in-window drag of tab @p index over the pane area (for non-current tab docking).
    Q_INVOKABLE void updateLocalTabDrag(int index, qreal x, qreal y)
    {
        Q_EMIT localTabDragUpdated(index, QPointF(x, y));
    }
    /// Clears any active in-window tab dock preview.
    Q_INVOKABLE void clearLocalTabDrag()
    {
        Q_EMIT localTabDragCleared();
    }
    /// Finishes an in-window drag of tab @p index released outside the tab bar at (@p x, @p y).
    Q_INVOKABLE void finishLocalTabDrag(int index, qreal x, qreal y)
    {
        Q_EMIT localTabDragFinished(index, QPointF(x, y));
    }
    void setTabs(const QStringList& titles, int current, int barHeight);
    /// The tabs changed order. A drag in the tab bar, which counts tabs by
    /// place, stops.
    void notifyTabsMoved()
    {
        Q_EMIT tabsMoved();
    }
    /// Where the panes are, in logical pixels: the window less the tab bar
    /// and the scripts' docks.
    QRectF paneArea() const
    {
        return m_paneArea;
    }
    void setPaneArea(const QRectF& area)
    {
        if (m_paneArea != area) {
            m_paneArea = area;
            Q_EMIT paneAreaChanged();
        }
    }
    /// Per tab: { state, progress, text, priority } of its most pressing
    /// program status, or an empty map.
    QVariantList tabStatus() const
    {
        return m_tabStatus;
    }
    /// URL mode: [{ x, y (logical pixels), label, typed (characters matched) }].
    QVariantList urlHints() const
    {
        return m_urlHints;
    }
    void setUrlHints(const QVariantList& hints);
    /// Unicode input: { active, text (hex typed), preview, x, y (below the
    /// cursor), top (the cursor's top) }.
    QVariantMap unicodeInput() const
    {
        return m_unicodeInput;
    }
    void setUnicodeInput(const QVariantMap& state);
    void setTabStatus(const QVariantList& status);
    /// Per tab: { label, kind } of where its shell runs (see Pane::contextLabel).
    QVariantList tabContexts() const
    {
        return m_tabContexts;
    }
    void setTabContexts(const QVariantList& contexts)
    {
        if (contexts != m_tabContexts) {
            m_tabContexts = contexts;
            Q_EMIT tabContextsChanged();
        }
    }
    /// Per tab: { count, zoomed }.
    QVariantList tabPanes() const
    {
        return m_tabPanes;
    }
    void setTabPanes(const QVariantList& panes)
    {
        if (panes != m_tabPanes) {
            m_tabPanes = panes;
            Q_EMIT tabPanesChanged();
        }
    }
    bool decorations() const
    {
        return m_decorations;
    }
    void setDecorations(bool value)
    {
        if (m_decorations != value) {
            m_decorations = value;
            Q_EMIT decorationsChanged();
        }
    }
    QStringList tabColors() const
    {
        return m_tabColors;
    }
    void setTabColors(const QStringList& colors)
    {
        if (colors != m_tabColors) {
            m_tabColors = colors;
            Q_EMIT tabColorsChanged();
        }
    }
    /// The badge of a window that shows an agent session: { label, color },
    /// empty for any other window.
    QVariantMap agentMarker() const
    {
        return m_agentMarker;
    }
    void setAgentMarker(const QVariantMap& marker)
    {
        if (marker != m_agentMarker) {
            m_agentMarker = marker;
            Q_EMIT agentMarkerChanged();
        }
    }

    QString chromeScheme() const
    {
        return m_chromeScheme;
    }
    void setChromeScheme(const QString& scheme)
    {
        if (m_chromeScheme != scheme) {
            m_chromeScheme = scheme;
            Q_EMIT chromeSchemeChanged();
        }
    }
    QString interfaceFont() const
    {
        return m_interfaceFont;
    }
    void setInterfaceFont(const QString& family)
    {
        if (m_interfaceFont != family) {
            m_interfaceFont = family;
            Q_EMIT interfaceFontChanged();
        }
    }
    /// WindowSettings::chromeStyle. ChromeLayer gives it to Metrics and Motion.
    const ChromeStyle& chromeStyle() const
    {
        return m_chromeStyle;
    }
    void setChromeStyle(const ChromeStyle& style)
    {
        if (m_chromeStyle != style) {
            m_chromeStyle = style;
            Q_EMIT chromeStyleChanged();
        }
    }

    bool chromeThemeDark() const
    {
        return m_chromeThemeDark;
    }
    const QVariantMap& chromeThemePalette() const
    {
        return m_chromeThemePalette;
    }
    void setChromeTheme(bool dark, const QVariantMap& palette)
    {
        if (m_chromeThemeDark != dark || m_chromeThemePalette != palette) {
            m_chromeThemeDark = dark;
            m_chromeThemePalette = palette;
            Q_EMIT chromeThemeChanged();
        }
    }

    QColor chromeDividerColor() const
    {
        return m_chromeDividerColor;
    }
    void setChromeDividerColor(const QColor& color)
    {
        if (m_chromeDividerColor != color) {
            m_chromeDividerColor = color;
            Q_EMIT chromeTokensChanged();
        }
    }
    /// Theme.desktop, the ground behind everything, for the layer over the
    /// panes without the keys. Invalid until the chrome scene is made.
    QColor chromeDesktopColor() const
    {
        return m_chromeDesktopColor;
    }
    void setChromeDesktopColor(const QColor& color)
    {
        if (m_chromeDesktopColor != color) {
            m_chromeDesktopColor = color;
            Q_EMIT chromeTokensChanged();
        }
    }
    /// The color that marks the active pane, for its frame and the edge of
    /// its title: the one set, else Theme.accent. Invalid with neither.
    QColor focusFrameColor() const
    {
        return m_focusFrameColor.isValid() ? m_focusFrameColor : m_chromeAccentColor;
    }
    /// The color of the settings, invalid for none.
    void setFocusFrameColor(const QColor& color)
    {
        if (m_focusFrameColor != color) {
            m_focusFrameColor = color;
            Q_EMIT chromeTokensChanged();
        }
    }
    /// Theme.accent. Invalid until the chrome scene is made.
    QColor chromeAccentColor() const
    {
        return m_chromeAccentColor;
    }
    void setChromeAccentColor(const QColor& color)
    {
        if (m_chromeAccentColor != color) {
            m_chromeAccentColor = color;
            Q_EMIT chromeTokensChanged();
        }
    }
    QColor chromeBellColor() const
    {
        return m_chromeBellColor;
    }
    void setChromeBellColor(const QColor& color)
    {
        if (m_chromeBellColor != color) {
            m_chromeBellColor = color;
            Q_EMIT chromeTokensChanged();
        }
    }

    /// [{ id: int, title: string, shortcut: string }]
    QVariantList actions() const
    {
        return m_actions;
    }
    void setActions(const QVariantList& actions);

    bool paletteOpen() const
    {
        return m_paletteOpen;
    }
    void setPaletteOpen(bool open);
    bool searchOpen() const
    {
        return m_searchOpen;
    }
    void setSearchOpen(bool open);
    QString searchStatus() const
    {
        return m_searchStatus;
    }
    void setSearchStatus(const QString& status);
    QVariantMap searchState() const
    {
        return m_searchState;
    }
    void setSearchState(const QVariantMap& state);

    /// [{ x, y, width, height (logical pixels), title, focused, status,
    /// context, contextKind }] per split.
    QVariantList paneTitles() const
    {
        return m_paneTitles;
    }
    void setPaneTitles(const QVariantList& titles);

    /// Per-pane compact header bar entries: { id, x, y, width, height, title,
    /// detail, status, context, contextKind, focused, zoomed, splitTotal,
    /// canPromote, canDetach }.
    QVariantList paneHeaders() const
    {
        return m_paneHeaders;
    }
    void setPaneHeaders(const QVariantList& headers);

    /// Active directional drop preview: { visible, x, y, width, height, zone, icon, label }.
    QVariantMap paneDropPreview() const
    {
        return m_paneDropPreview;
    }
    void setPaneDropPreview(const QVariantMap& preview);

    /// Active source pane drag-out outline: { visible, x, y, width, height, showDetachHint }.
    QVariantMap paneDragSource() const
    {
        return m_paneDragSource;
    }
    void setPaneDragSource(const QVariantMap& source);

    Q_INVOKABLE void focusPane(quint32 paneId)
    {
        Q_EMIT focusPaneRequested(paneId);
    }
    Q_INVOKABLE void renamePane(quint32 paneId)
    {
        Q_EMIT renamePaneRequested(paneId);
    }
    Q_INVOKABLE void paneAction(quint32 paneId, const QString& action)
    {
        Q_EMIT paneActionRequested(paneId, action);
    }
    Q_INVOKABLE void startPaneDrag(quint32 paneId, qreal grabX, qreal grabY, const QVariantMap& look)
    {
        Q_EMIT paneDragRequested(paneId, QPointF(grabX, grabY), look);
    }

    bool pasteConfirmOpen() const
    {
        return m_pasteConfirmOpen;
    }
    QString pastePreview() const
    {
        return m_pastePreview;
    }
    int pasteLines() const
    {
        return m_pasteLines;
    }
    /// The bytes of the paste that the preview leaves out.
    int pasteHiddenBytes() const
    {
        return m_pasteHiddenBytes;
    }
    /// Asks whether to paste text a shell would run line by line.
    void askPaste(const QString& preview, int lines, int hiddenBytes = 0);

    bool clipboardPromptOpen() const
    {
        return m_clipboardPromptOpen;
    }
    QString clipboardPromptText() const
    {
        return m_clipboardPromptText;
    }
    /// The program's name when it can be remembered, else empty.
    QString clipboardPromptName() const
    {
        return m_clipboardPromptName;
    }
    /// Asks whether a program may read the clipboard.
    void askClipboard(const QString& text, const QString& name);
    /// The context menu: { open, x, y (logical pixels, where it was asked
    /// for), items: [{ id, title, shortcut, enabled } or { separator: true }] }.
    QVariantMap contextMenu() const
    {
        return m_contextMenu;
    }
    bool contextMenuOpen() const
    {
        return m_contextMenu.value(QStringLiteral("open")).toBool();
    }
    void openContextMenu(const QPointF& at, const QVariantList& items);
    /// Closes the menu with nothing chosen: contextMenuDismissed.
    Q_INVOKABLE void closeContextMenu();
    /// Runs a menu item and closes the menu: menuItemActivated.
    Q_INVOKABLE void activateMenuItem(int id);

    /// Asks for a title: { open, heading, text (the current one) }.
    QVariantMap titlePrompt() const
    {
        return m_titlePrompt;
    }
    bool titlePromptOpen() const
    {
        return m_titlePrompt.value(QStringLiteral("open")).toBool();
    }
    void askTitle(const QString& heading, const QString& current);
    /// Empty returns to the program's title.
    Q_INVOKABLE void answerTitle(const QString& title);
    Q_INVOKABLE void cancelTitle();

    /// Asks to go ahead with something: { open, heading, body, accept, preview, processes, extra }.
    QVariantMap confirmPrompt() const
    {
        return m_confirmPrompt;
    }
    bool confirmPromptOpen() const
    {
        return m_confirmPrompt.value(QStringLiteral("open")).toBool();
    }
    void askConfirm(const QString& heading, const QString& body, const QString& accept, const QString& preview = {},
                    const QVariantList& processes = {}, const QString& extra = {});
    Q_INVOKABLE void answerConfirm(bool accepted);
    /// Takes the third action, `extra`.
    Q_INVOKABLE void answerConfirmExtra();

    /// Active file transfer question (download, upload, OSC 5113 read/write).
    QVariantMap transferPrompt() const
    {
        return m_transferPrompt;
    }
    bool transferPromptOpen() const
    {
        return m_transferPrompt.value(QStringLiteral("open")).toBool();
    }
    /// All queued file transfer questions across this window.
    QVariantList transferPrompts() const
    {
        return m_transferPrompts;
    }
    void setTransferPrompts(const QVariantList& prompts);
    /// 0 deny/refuse, 1 accept (Save / Choose files / Allow), 2 extra (Save as / Choose a folder).
    Q_INVOKABLE void answerTransferPrompt(quint64 id, int choice);
    Q_INVOKABLE void expandTransferPrompt(quint64 id);

    /// Corner status card for an active, waiting, finished, or failed transfer.
    QVariantMap transferCard() const
    {
        return m_transferCard;
    }
    bool transferCardVisible() const
    {
        return m_transferCard.value(QStringLiteral("visible")).toBool();
    }
    void setTransferCard(const QVariantMap& card);
    Q_INVOKABLE void transferCardAction()
    {
        Q_EMIT transferCardActionRequested();
    }
    Q_INVOKABLE void stopTransfer()
    {
        Q_EMIT transferStopRequested();
    }
    Q_INVOKABLE void dismissTransferCard()
    {
        Q_EMIT transferCardDismissRequested();
    }

    QVariantMap whatsNewDialog() const
    {
        return m_whatsNewDialog;
    }
    bool whatsNewOpen() const
    {
        return m_whatsNewDialog.value(QStringLiteral("open")).toBool();
    }
    void openWhatsNew(const QVariantList& releases, bool failed);
    Q_INVOKABLE void closeWhatsNew();
    Q_INVOKABLE void openWhatsNewIssue(const QString& number)
    {
        Q_EMIT whatsNewIssueRequested(number);
    }

    QVariantMap updateToast() const
    {
        return m_updateToast;
    }
    bool updateToastVisible() const
    {
        return m_updateToast.value(QStringLiteral("visible")).toBool();
    }
    void showUpdateToast(const QString& text, const QString& actionText);
    Q_INVOKABLE void activateUpdateToast();
    Q_INVOKABLE void dismissUpdateToast();

    bool redactionBarOpen() const
    {
        return m_redactionBarOpen;
    }
    void setRedactionBarOpen(bool open);
    qreal redactionBarHeight() const
    {
        return m_redactionBarHeight;
    }
    void setRedactionBarHeight(qreal height);
    bool redactionActive() const
    {
        return m_redactionActive;
    }
    int redactionPresetCount() const
    {
        return m_redactionPresetCount;
    }
    int redactionSavedCount() const
    {
        return m_redactionSavedCount;
    }
    QStringList temporaryRedactionPatterns() const
    {
        return m_temporaryRedactionPatterns;
    }
    void setRedactionState(bool active, int presetCount, int savedCount, const QStringList& temporaryPatterns);
    QString redactionDraft() const
    {
        return m_redactionDraft;
    }
    void setRedactionDraft(const QString& draft);
    QString redactionDraftError() const
    {
        return m_redactionDraftError;
    }
    bool redactionDraftValid() const
    {
        return m_redactionDraftValid;
    }
    int maxTemporaryRedactionPatterns() const;
    Q_INVOKABLE void toggleRedactionActive(bool on)
    {
        Q_EMIT redactionToggleRequested(on);
    }
    Q_INVOKABLE bool addTemporaryRedactionPattern(const QString& pattern);
    Q_INVOKABLE void removeTemporaryRedactionPattern(int index)
    {
        Q_EMIT temporaryRedactionPatternRemoved(index);
    }
    Q_INVOKABLE void clearTemporaryRedactionPatterns()
    {
        Q_EMIT temporaryRedactionPatternsCleared();
    }
    Q_INVOKABLE void openPrivacySettings()
    {
        Q_EMIT privacySettingsRequested();
    }

    /// True while the chrome takes keyboard input instead of the terminal.
    bool wantsKeyboard() const
    {
        return m_paletteOpen || m_searchOpen || m_redactionBarOpen || m_pasteConfirmOpen || m_clipboardPromptOpen
            || contextMenuOpen() || titlePromptOpen() || confirmPromptOpen() || transferPromptOpen() || whatsNewOpen()
            || m_scriptDialog.value(QStringLiteral("open")).toBool();
    }

    Q_INVOKABLE void activateTab(int index)
    {
        Q_EMIT activateTabRequested(index);
    }
    Q_INVOKABLE void closeTab(int index)
    {
        Q_EMIT closeTabRequested(index);
    }
    Q_INVOKABLE void newTab()
    {
        Q_EMIT newTabRequested();
    }
    Q_INVOKABLE void detachTab(int index)
    {
        Q_EMIT detachTabRequested(index);
    }
    /// Moves the tab at @p from to @p to (the indexes as shown).
    Q_INVOKABLE void moveTab(int from, int to)
    {
        Q_EMIT moveTabRequested(from, to);
    }
    Q_INVOKABLE void renameTab(int index)
    {
        Q_EMIT renameTabRequested(index);
    }
    /// The tab's menu, at @p x, @p y (logical pixels).
    /// Asks the tab bar to open the menu of tab @p index below its tab: only
    /// the tab bar knows where the tab is. It answers with tabMenu().
    void requestTabMenu(int index)
    {
        Q_EMIT tabMenuKeyRequested(index);
    }
    Q_INVOKABLE void tabMenu(int index, qreal x, qreal y)
    {
        Q_EMIT tabMenuRequested(index, QPointF(x, y));
    }
    Q_INVOKABLE void runAction(int id);
    /// @p direction: 1 next, -1 previous, 0 search. A new query selects the last
    /// match in the buffer; direction 0 with the same query stays on the current match.
    Q_INVOKABLE void search(const QString& query, int direction)
    {
        Q_EMIT searchRequested(query, direction);
    }
    Q_INVOKABLE void answerPaste(bool paste);
    /// 0 deny, 1 allow once, 2 always allow this program.
    Q_INVOKABLE void answerClipboard(int answer);

Q_SIGNALS:
    void tabsChanged();
    void tabsMoved();
    void paneAreaChanged();
    void tabStatusChanged();
    void tabContextsChanged();
    void tabPanesChanged();
    void decorationsChanged();
    void tabColorsChanged();
    void agentMarkerChanged();
    void urlHintsChanged();
    void scriptDialogChanged();
    void scriptDialogAnswered(bool accepted, const QString& value, const QString& action);
    void scriptStatusChanged();
    void historyChanged();
    void historyRequested(double position);
    void searchRegexChanged();
    void keyModeChanged();
    void syncInputChanged();
    void readOnlyChanged();
    void overviewShowingChanged();
    void overviewAreaChanged();
    void badgeStripChanged();
    void unicodeInputChanged();
    void clipboardPromptChanged();
    void clipboardAnswered(int answer);
    void chromeSchemeChanged();
    void interfaceFontChanged();
    void chromeStyleChanged();
    void chromeThemeChanged();
    void chromeTokensChanged();
    void actionsChanged();
    void paletteOpenChanged();
    void searchOpenChanged();
    void searchStatusChanged();
    void pasteConfirmChanged();
    void paneTitlesChanged();
    void paneHeadersChanged();
    void paneDropPreviewChanged();
    void paneDragSourceChanged();
    void focusPaneRequested(quint32 paneId);
    void renamePaneRequested(quint32 paneId);
    void paneActionRequested(quint32 paneId, const QString& action);
    void paneDragRequested(quint32 paneId, const QPointF& grab, const QVariantMap& look);
    void pasteAnswered(bool paste);
    void contextMenuChanged();
    void titlePromptChanged();
    void titleAnswered(const QString& title);
    void confirmPromptChanged();
    void confirmAnswered(bool accepted);
    void confirmExtraAnswered();
    void transferPromptChanged();
    void transferPromptAnswered(quint64 id, int choice);
    void transferPromptExpanded(quint64 id);
    void transferCardChanged();
    void transferCardActionRequested();
    void transferStopRequested();
    void transferCardDismissRequested();
    void whatsNewDialogChanged();
    void whatsNewClosed();
    void whatsNewIssueRequested(const QString& number);
    void updateToastChanged();
    void updateToastActivated();
    void menuItemActivated(int id);
    /// The open menu closed, or another replaced it, with no item chosen.
    void contextMenuDismissed();

    void activateTabRequested(int index);
    void closeTabRequested(int index);
    void newTabRequested();
    void detachTabRequested(int index);
    void tabDragRequested(int index, const QPointF& grab, const QVariantMap& look);
    void localTabDragUpdated(int index, const QPointF& pos);
    void localTabDragCleared();
    void localTabDragFinished(int index, const QPointF& pos);
    void tabDropActiveChanged();
    void tabDropIndexChanged();
    void moveTabRequested(int from, int to);
    void renameTabRequested(int index);
    void tabMenuRequested(int index, const QPointF& at);
    void tabMenuKeyRequested(int index);
    void actionRequested(int id);
    void searchRequested(const QString& query, int direction);
    void redactionBarOpenChanged();
    void redactionBarHeightChanged();
    void redactionStateChanged();
    void redactionDraftChanged();
    void redactionToggleRequested(bool on);
    void temporaryRedactionPatternAdded(const QString& pattern);
    void temporaryRedactionPatternRemoved(int index);
    void temporaryRedactionPatternsCleared();
    void privacySettingsRequested();

private:
    void revalidateRedactionDraft(bool draftTextChanged = false);
    /// Closes the menu with no signal of its own. False when none was open.
    bool hideContextMenu();
    QVariantMap m_scriptDialog;
    QString m_scriptStatus;
    QVariantMap m_history;
    bool m_searchRegex = false;
    QString m_keyMode;
    QString m_keyModeName;
    QStringList m_keyModeKeys;
    bool m_syncInput = false;
    bool m_readOnly = false;
    bool m_overviewShowing = false;
    QRectF m_overviewArea;
    qreal m_badgeStrip = 0;
    QStringList m_tabTitles;
    QVariantList m_tabStatus;
    QVariantList m_tabContexts;
    QVariantList m_tabPanes;
    bool m_decorations = true;
    QStringList m_tabColors;
    QVariantMap m_agentMarker;
    QVariantList m_urlHints;
    QVariantMap m_unicodeInput;
    bool m_clipboardPromptOpen = false;
    QString m_clipboardPromptText;
    QString m_clipboardPromptName;
    QString m_chromeScheme = QStringLiteral("theme");
    QString m_interfaceFont;
    ChromeStyle m_chromeStyle;
    bool m_chromeThemeDark = true;
    QVariantMap m_chromeThemePalette;
    QColor m_chromeDividerColor;
    QColor m_chromeAccentColor;
    QColor m_chromeDesktopColor;
    QColor m_focusFrameColor;
    QColor m_chromeBellColor;
    int m_currentTab = 0;
    int m_tabBarHeight = 0;
    bool m_tabDropActive = false;
    int m_tabDropIndex = -1;
    QRectF m_paneArea;
    QVariantList m_actions;
    bool m_paletteOpen = false;
    bool m_searchOpen = false;
    QString m_searchStatus;
    QVariantMap m_searchState;
    QVariantList m_paneTitles;
    QVariantList m_paneHeaders;
    QVariantMap m_paneDropPreview;
    QVariantMap m_paneDragSource;
    bool m_pasteConfirmOpen = false;
    QString m_pastePreview;
    int m_pasteLines = 0;
    int m_pasteHiddenBytes = 0;
    QVariantMap m_contextMenu;
    QVariantMap m_titlePrompt;
    QVariantMap m_confirmPrompt;
    QVariantMap m_transferPrompt;
    QVariantList m_transferPrompts;
    QVariantMap m_transferCard;
    QVariantMap m_whatsNewDialog;
    QVariantMap m_updateToast;
    bool m_redactionBarOpen = false;
    qreal m_redactionBarHeight = 0;
    bool m_redactionActive = false;
    int m_redactionPresetCount = 0;
    int m_redactionSavedCount = 0;
    QStringList m_temporaryRedactionPatterns;
    QString m_redactionDraft;
    QString m_redactionDraftError;
    bool m_redactionDraftValid = false;
};

} // namespace Afterglow
