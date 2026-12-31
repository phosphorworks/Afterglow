// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "Keybinds.h"
#include "KeyModes.h"
#include "ModifierRemap.h"
#include "NotificationFilter.h"
#include "SettingRules.h"
#include "Theme.h"
#include "../audio/AudioSettings.h"
#include "../shaders/ShaderRefs.h"

#include <AfterglowRender/FontSet.h>
#include <AfterglowRender/Redaction.h>
#include <AfterglowRender/Snapshot.h>
#include <AfterglowVt/Terminal.h>

#include <PhosphorFsLoader/SettingsFile.h>
#include <PhosphorFsLoader/SettingsFileWatcher.h>
#include <PhosphorFsLoader/WatchedFileSet.h>

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <optional>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace PhosphorConfig {
class JsonBackend;
class Store;
struct Schema;
} // namespace PhosphorConfig

namespace Afterglow {

/// The look of the window chrome beside its colors and its font. It is no
/// setting: it comes from the shell of the session, else from the desktop.
struct ChromeStyle
{
    /// Metrics.corners, in logical pixels. -1: the value of Phosphor.Design.
    int cornerRadius = -1;
    /// Metrics.density, "comfortable" or "compact". Empty: the value of
    /// Phosphor.Design.
    QString density;
    /// False when the user turned the animations of the desktop off.
    bool animations = true;
    /// Metrics.textScale in percent, from MinTextScale to MaxTextScale. 0: the
    /// value of Phosphor.Design.
    int textScale = 0;
    /// The limits of the text size in the shell. The controls of
    /// Phosphor.Design have room for these sizes.
    static constexpr int MinTextScale = 90;
    static constexpr int MaxTextScale = 115;
    bool operator==(const ChromeStyle&) const = default;
};

struct WindowSettings
{
    int padding = 6; ///< logical pixels around each pane's grid
    int initialColumns = 100;
    int initialRows = 30;
    /// Unset, a fifth of the way from the background to the text in use:
    /// here the defaults, so that a light background without a theme does
    /// not get a dark divider.
    static inline const std::uint32_t DefaultDividerColor = [] {
        const AfterglowVt::TerminalOptions defaults;
        return AfterglowRender::packRgba(
            Themes::derivedDivider(defaults.defaultBackground, defaults.defaultForeground));
    }();
    std::uint32_t dividerColor = DefaultDividerColor; ///< RGBA8 in memory order
    bool dividerColorExplicit = false; ///< true when config or theme set Colors.divider
    /// Unset, halfway from the background to the text in use: here the
    /// defaults.
    static inline const std::uint32_t DefaultPopupBorderColor = [] {
        const AfterglowVt::TerminalOptions defaults;
        return AfterglowRender::packRgba(
            Themes::derivedPopupBorder(defaults.defaultBackground, defaults.defaultForeground));
    }();
    std::uint32_t popupBorderColor = DefaultPopupBorderColor; ///< RGBA8 in memory order
    /// Opacity of the layer that fades the panes without the keys, as the user
    /// set it. Unset, ThemeRoles::fadeLayer() takes ThemeRoles::DefaultFade
    /// and limits it.
    std::optional<double> unfocusedDim;
    /// The frame around the active pane of a split, RGBA8 in memory order.
    /// Unset, the accent of the window chrome (ChromeController::focusFrameColor):
    /// for a theme without one, and for colors that the config changes.
    /// The initializer is the frame of the default colors.
    std::optional<std::uint32_t> focusFrameColor = AfterglowRender::packRgba(Themes::defaultFocusFrame());
    /// Logical pixels, 0 for no frame. The frame is in the padding, so it
    /// is never wider than that.
    int focusFrameWidth = 2;
    static constexpr int MaxFocusFrameWidth = 20;
    double popupDim = 0.35; ///< over a pane behind a popup overlay
    double backgroundOpacity = 1.0; ///< of the default background
    bool blur = false; ///< blur what shows through a translucent background (ext-background-effect-v1)
    bool paneTitles = false; ///< label each split with its title
    /// Compact pane header bar at the top of each visible pane: shown on
    /// multi-pane tabs ("auto"), always ("always"), or hidden ("never").
    enum class PaneHeaders {
        Auto,
        Always,
        Never
    };
    PaneHeaders paneHeaders = PaneHeaders::Never;
    int paneHeaderHeight = 30; ///< height of compact pane header bars, in logical pixels
    int resizeStepCells = 2; ///< cells that the resize actions move a split edge by
    /// The largest Window.resizeStepCells: as many cells as afterglow ctl
    /// resize takes (Control::MaxResizeCells).
    static constexpr int MaxResizeStepCells = 10000;
    enum class PopupCorners {
        Rounded,
        Square
    };
    PopupCorners popupCorners = PopupCorners::Rounded; ///< of a popup overlay's border
    /// Where new tabs, splits and windows start: "inherit" (the focused
    /// pane's directory, or the launcher's), "home", or a path.
    QString workingDirectory = QStringLiteral("inherit");
    enum class StartMode {
        Normal,
        Maximized,
        Fullscreen
    };
    StartMode startMode = StartMode::Normal;
    bool decorations = true; ///< the compositor's title bar and borders
    bool balancePadding = false; ///< share the space a grid leaves over between opposite edges
    /// The tab bar: shown while there are several tabs, always, or never.
    enum class TabBar {
        Auto,
        Always,
        Never
    };
    TabBar tabBar = TabBar::Auto;
    int tabBarHeight = 38; ///< logical pixels
    /// The history scrollbar: shown while scrolling or hovered, always, or never.
    enum class Scrollbar {
        Auto,
        Always,
        Never
    };
    Scrollbar scrollbar = Scrollbar::Auto;
    int scrollbarHideDelay = 1200; ///< milliseconds before an auto scrollbar fades
    int scrollbarWidth = 12; ///< the history scrollbar's width, logical pixels
    /// Window.restoreAfterLogout: save the windows at the end of the desktop
    /// session, and restore them at the next start (RestoreStore).
    bool restoreAfterLogout = false;
    int restoreScrollback = 10000; ///< history rows of each pane that the snapshot keeps
    /// Color scheme of the window chrome (tabs, menus, prompts and search).
    /// "theme" takes the colors of the window's terminal theme
    /// (ThemeRoles::designPalette), "system" follows the active Qt platform
    /// palette, "auto" takes the colors that the shell of the session
    /// publishes (else the built-in palette after the dark or light
    /// preference of the system), and "dark" or "light" picks a built-in
    /// palette directly.
    enum class ColorScheme {
        Theme,
        System,
        Auto,
        Dark,
        Light
    };
    ColorScheme colorScheme = ColorScheme::Theme;
    /// The colors of the terminal come from the shell of the session. The
    /// "theme" scheme then takes its palette, so that the chrome has the
    /// grounds of the title bar.
    bool shellColors = false;
    /// The default colors of the terminal come from the color scheme of KDE
    /// Plasma, and the "theme" and "auto" schemes take them too.
    bool plasmaColors = false;
    /// With plasmaColors: the Qt platform palette has the same color scheme, so
    /// the chrome follows it. Another platform theme can have other colors, and
    /// the chrome then takes its palette from the terminal.
    bool plasmaPalette = false;
    /// Font family of the window chrome, not a setting: that of the shell,
    /// else that of the desktop. Empty with neither: the bundled Manrope of
    /// Phosphor.Design.
    QString interfaceFont;
    /// The look of the window chrome, not a setting.
    ChromeStyle chromeStyle;
    /// Window.profile: the profile of a window that a launch from outside
    /// opens, and of a new mux session that names none (newSessionProfile),
    /// empty for the base config.
    QString profile;
    bool operator==(const WindowSettings&) const = default;
};

struct MouseSettings
{
    /// Right-click: the context menu, paste, copy a selection (or paste
    /// without one), or extend the selection to the click.
    enum class RightClick {
        Menu,
        Paste,
        CopyOrPaste,
        Extend
    };
    RightClick rightClick = RightClick::Menu;
    /// Middle-click pastes the primary selection, the clipboard, or nothing.
    enum class MiddleClick {
        Primary,
        Clipboard,
        None
    };
    MiddleClick middleClick = MiddleClick::Primary;
    /// Milliseconds between the rows a selection scrolls while it is
    /// extended past the top or bottom of its pane.
    int autoScrollInterval = 50;
    /// The part of a finger scroll's speed that its coast keeps every 8 ms
    /// after the last finger lifts, on a touchpad or a touchscreen: 0.96, as
    /// in Kitty (momentum_scroll). 0 turns the coast off, and 1 never slows it.
    double momentumScroll = 0.96;
    /// Multiplies the distance of a finger scroll on a touchpad or a
    /// touchscreen: 1, as in Kitty (touch_scroll_multiplier). A negative value
    /// scrolls the other way. A program that reads the mouse gets the sign only.
    double touchScrollMultiplier = 1.0;
    /// Milliseconds that a finger holds still on a touchscreen before a move
    /// selects instead of scrolling: 400, as in Kitty.
    int touchSelectHold = 400;
    /// A single press inside the selection and a move drag its text out, to
    /// another pane or another application. A click there without a move
    /// clears the selection. Off, as in Kitty: a press inside the selection
    /// selects as it does elsewhere.
    bool dragSelection = false;
    /// A click on the command line of a shell that marks its prompt
    /// (OSC 133) moves the shell's cursor there. On, as in Kitty.
    bool clickMovesCursor = true;
    /// A right-click with commandOutputModifier on a command that shell
    /// integration marks (OSC 133): its output in Terminal.pager, as in
    /// Kitty (mouse_show_command_output), its output selected
    /// (mouse_select_command_output), or a plain right-click.
    enum class CommandOutputClick {
        Pager,
        Select,
        None
    };
    CommandOutputClick commandOutputClick = CommandOutputClick::Pager;
    /// The modifiers held, and no others, for commandOutputClick: Ctrl+Shift,
    /// as in Kitty.
    Qt::KeyboardModifiers commandOutputModifier = Qt::ControlModifier | Qt::ShiftModifier;
    bool operator==(const MouseSettings&) const = default;
};

/// @p modifiers as people read them: "Ctrl+Shift", in the order ctrl,
/// shift, alt, super. Empty for none.
QString modifierText(Qt::KeyboardModifiers modifiers);

struct LinkSettings
{
    bool detectUrls = true; ///< plain-text URLs, besides OSC 8 links
    bool detectPaths = true; ///< plain-text paths of files and directories that exist on this machine
    QString openWith; ///< command the URL is appended to; empty for the desktop's choice
    /// What Search the Web of the context menu opens, with %s for the
    /// selected text; empty for no such item.
    QString searchUrl = QStringLiteral("https://duckduckgo.com/?q=%s");
    /// Program and arguments that open a file link, with {file}, {line} and
    /// {column}; empty to open its file:// URL as other links open.
    QStringList openFilesWith;
    /// Names of programs that connect to another host. While one runs in a
    /// pane, paths in the pane are no links (Pane::localPathDirectory).
    QStringList remoteClients{QStringLiteral("ssh"), QStringLiteral("mosh-client"), QStringLiteral("et"),
                              QStringLiteral("telnet"), QStringLiteral("rlogin")};
    /// Held to hover and click links; none opens them with a plain click.
    Qt::KeyboardModifiers modifier = Qt::ControlModifier;
    /// Lower-case URL schemes that open without asking; other links ask first.
    QStringList schemes{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("mailto"),
                        QStringLiteral("ftp"), QStringLiteral("file")};
    bool operator==(const LinkSettings&) const = default;
};

struct QuickTerminalSettings
{
    double height = 0.4; ///< fraction of the screen
    QString shortcut = QStringLiteral("Meta+`"); ///< global shortcut; empty for none
    bool animate = true; ///< slide in and out
    QString curve = QStringLiteral("spring:22,1"); ///< the slide, as AnimationSettings::splitCurve
    int duration = 150; ///< milliseconds of the slide for curves other than springs
    /// The screen edge it slides from.
    enum class Position {
        Top,
        Bottom
    };
    Position position = Position::Top;
    /// The value of `screen` for the output that the compositor chooses, which usually is the one in use.
    static constexpr QLatin1StringView CurrentScreen{"current"};
    QString screen; ///< output name (QScreen::name), CurrentScreen, or empty for the primary screen
    QString profile; ///< the profile of the quick terminal, empty for the base config
    bool operator==(const QuickTerminalSettings&) const = default;
};

struct MuxSettings
{
    /// What closing the window that shows a mux session, or its last tab or
    /// pane, does. Closing another tab or pane ends only its programs.
    enum class Close {
        Kill,
        Detach
    };
    /// Kill ends the session and its programs, as a window that is not in a
    /// session ends its programs. Detach keeps the session running. A quit
    /// of Afterglow always detaches, and so does the window of a project
    /// that opened into the session (TerminalWindow::keepSessionForProject).
    Close onClose = Close::Kill;
    /// The bytes of host calls (MuxHost.h) that wait for a slow window: the
    /// daemon keeps a queue of this size for the session and one for each
    /// pane. In MiB in the configuration. The default equals
    /// AfterglowMux::DefaultEventQueue, which ConfigTest checks.
    std::size_t eventQueue = std::size_t(4) << 20;
    /// The most history rows of each pane of a session that its window
    /// keeps, at most Terminal.scrollback. The daemon keeps the rest, and
    /// the window fetches them when it needs them (StateReader pages). The
    /// default is here only: the schema takes it from this value.
    int windowHistory = 5000;
    /// The most milliseconds that a session pane waits to draw history rows
    /// that its view shows and that the window does not keep yet, for their
    /// pages (Pane::refreshSnapshot). Meanwhile the pane shows its last
    /// frame. 0 draws them blank at once.
    int historyWait = 50;
    /// The history rows that a window keeps of a session pane, which the
    /// window names in its attach (AfterglowMux::AttachOption::History).
    std::size_t windowRows(std::size_t scrollback) const
    {
        return std::min(std::size_t(std::max(0, windowHistory)), scrollback);
    }
    /// The variables that a session of this computer takes from the
    /// Afterglow that shows it, as tmux's update-environment: set to
    /// Afterglow's value, or removed when Afterglow has none. A window sends
    /// them when it shows the session and at each change of the settings. A
    /// name that leaves the list keeps its value in the session. The panes
    /// that start later get them. At most AfterglowMux::MaxUpdatedVariables
    /// names. The default is tmux 3.8's without MSYSTEM, WINDOWID and the
    /// XDG_ desktop names.
    QStringList updateEnvironment{QStringLiteral("DISPLAY"),       QStringLiteral("WAYLAND_DISPLAY"),
                                  QStringLiteral("XAUTHORITY"),    QStringLiteral("SSH_AUTH_SOCK"),
                                  QStringLiteral("SSH_AGENT_PID"), QStringLiteral("SSH_CONNECTION"),
                                  QStringLiteral("SSH_ASKPASS"),   QStringLiteral("KRB5CCNAME")};
    /// The command line that ssh gives the login shell of another host for
    /// its sessions (`<remoteCommand> proxy`): a name that the shell finds,
    /// or a path there, which the shell can expand. Never empty: the read
    /// gives the default for an empty value.
    QString remoteCommand = QStringLiteral("aglow-mux");
    /// Seconds that the afterglow mux commands wait for the first answer
    /// through a proxy of the daemon of another host: ssh may ask for a
    /// password or a passphrase first. A window waits
    /// AfterglowMux::CallTimeoutMs, with ssh in BatchMode, which asks for
    /// nothing.
    int signInTimeout = 120;
    /// Seconds that a client that started the daemon of this computer waits
    /// for its answer. The default equals AfterglowMux::DefaultStartWait,
    /// which ConfigTest checks.
    int startTimeout = 15;
    /// The most notifications that each pane of a session keeps while no
    /// window shows the session, for the next window. The default equals
    /// AfterglowMux::DefaultKeptNotifications, which ConfigTest checks.
    int keptNotifications = 8;
    /// The text of the badge at the start of the tab bar of a window that
    /// shows an agent session, and of the title's prefix: trimmed, without
    /// control characters, at most MaxAgentLabel UTF-16 units. Empty: no
    /// marker.
    QString agentLabel = QStringLiteral("agent");
    static constexpr qsizetype MaxAgentLabel = 32;
    /// The badge's color; none: the palette's bright magenta (color13) of
    /// the theme or of Colors.palette.
    std::optional<AfterglowVt::Rgb> agentColor;
    /// The title of a window that shows a session ends with the name of
    /// the session: "title — session".
    bool sessionInTitle = true;
    bool operator==(const MuxSettings&) const = default;
};

/// What `afterglow mcp` reads once at its start, from the default config
/// file: a change applies to the next server.
struct McpSettings
{
    /// The bounds of the times in ms: a day at most.
    static constexpr int MinTimeout = 1000;
    static constexpr int MaxTimeout = 86400000;
    /// getText of a window and of the daemon cuts a text at 1 MiB
    /// (Pane::MaxText and MuxPane::MaxText): a result never holds more.
    static constexpr int MinOutputLimit = 1024;
    static constexpr int MaxOutputLimit = 1 << 20;
    /// The bounds of tailLines, and of the tail_lines of a call.
    static constexpr int MaxTailLines = 1000000;
    /// The bounds of screenshotMaxSize in pixels.
    static constexpr int MinScreenshotSize = 64;
    static constexpr int MaxScreenshotSize = 16384;
    /// The time in ms that run, wait and run_script_command wait when the
    /// call gives none. read() caps it at maxWaitTimeout.
    int waitTimeout = 120000;
    /// The longest time in ms that a call of run, wait or
    /// run_script_command can ask for.
    int maxWaitTimeout = 3600000;
    /// The most bytes of UTF-8 text that one result of run, wait, read or
    /// run_script_command carries.
    int outputLimit = 65536;
    /// The lines of output of run and wait when the call gives no tail_lines.
    int tailLines = 200;
    /// The longest side of a screenshot in pixels: a larger one is scaled down.
    int screenshotMaxSize = 2048;
    /// Bind the session to the server, so that the daemon ends it when the
    /// last bound connection closes. Never an adopted session.
    bool endSessionOnExit = true;
    bool operator==(const McpSettings&) const = default;
};

struct ControlSettings
{
    /// The "control" target on the process's socket (afterglow ctl) and,
    /// with Scripts.enabled, the "commands" target (aglow run, afterglow run)
    /// and the remote sockets that afterglow ssh forwards
    /// (Terminal.sshRemoteCommands). The mux daemon follows this, and
    /// allowReadText, eventInterval and allowAdopt, of the window that showed
    /// a session last (sessionSettings in MuxSessions.cpp): a change reaches
    /// a session only through a window that shows it.
    bool enabled = true;
    /// Let clients read pane contents. A pane of an agent session has read
    /// access whatever this says, for the calls that its daemon passes on.
    bool allowReadText = false;
    /// Let a script command that runs from a remote host read pane text,
    /// and let other handlers write to such a run.
    bool allowRemoteReadText = false;
    int eventInterval = 100; ///< ms between two events of one kind for one pane, 0 sends every event
    /// Let `afterglow mcp --adopt` make an agent session of a session that
    /// the user started. A guard against a mistake, not a boundary.
    bool allowAdopt = false;
    bool operator==(const ControlSettings&) const = default;
};

struct AnimationSettings
{
    bool cursor = true; ///< the cursor glides between cells
    bool scroll = true; ///< scrolling eases instead of jumping by rows
    bool splits = true; ///< splits open, close and resize smoothly
    /// The split motion: a Phosphor curve spec, such as a spring or a
    /// cubic Bézier. Springs settle by themselves; other curves take
    /// splitDuration milliseconds.
    QString splitCurve = QStringLiteral("spring:22,1");
    int splitDuration = 250;
    /// The pane overview's motion, as splitCurve; other curves take overviewDuration.
    QString overviewCurve = QStringLiteral("spring:12,0.82");
    int overviewDuration = 450;
    /// Tab switches (Shaders.tabTransition), as splitCurve.
    QString tabCurve = QStringLiteral("spring:13,0.9");
    int tabDuration = 400;
    int paneEffectDuration = 420; ///< panes opening and closing (Shaders.paneEffects)
    int contextDuration = 1000; ///< a pane's change to another host, user or container (Shaders.paneEffects)
    /// An overlay's fade in and out over its pane (Shaders.overlayTransition),
    /// as splitCurve. The fade stops the first time it reaches its target, so
    /// a curve that overshoots never bounces back.
    QString overlayCurve = QStringLiteral("0.4,0,0.2,1");
    int overlayDuration = 180;
    /// The cursor's glide, the scroll easing and the visual bell's fade, as
    /// splitCurve. Other curves take the matching duration.
    QString cursorCurve = QStringLiteral("spring:48,1");
    int cursorDuration = 150;
    QString scrollCurve = QStringLiteral("spring:26,1");
    int scrollDuration = 150;
    QString bellCurve = QStringLiteral("spring:14,1");
    int bellDuration = 150;
    bool operator==(const AnimationSettings&) const = default;
};

/// Colors of afterglow's own highlights. A theme may set each one.
struct HighlightColors
{
    AfterglowVt::Rgb searchMatch{0xe5, 0xc0, 0x7b}; ///< background of search matches
    AfterglowVt::Rgb searchCurrentMatch{0xff, 0x8c, 0x42}; ///< background of the current match
    AfterglowVt::Rgb searchMatchText{0x10, 0x10, 0x10}; ///< text of every match
    /// The visual bell's flash. A color a program sets with OSC 21
    /// (visual_bell) wins over it.
    AfterglowVt::Rgb visualBell{0xff, 0xff, 0xff};
    bool visualBellExplicit = false; ///< true when config or theme set Colors.visualBell
    double visualBellIntensity = 0.18; ///< opacity of the flash at its start, 0-1
    bool operator==(const HighlightColors&) const = default;
};

/// The default Hints.patterns: file and line references, copied.
QVariantList defaultHintPatterns();
/// The Hints.patterns entries that Afterglow uses, and the arguments of a command action.
inline constexpr qsizetype MaxHintPatterns = SettingRules::MaxPatterns;
inline constexpr qsizetype MaxHintCommandArguments = SettingRules::MaxCommandArguments;
/// The highest Scripts.commandStdinLimit, in KiB. CommandSocket sizes its
/// cap on waiting stdin from it.
inline constexpr int MaxScriptCommandStdinLimitKiB = 4096;

/// Sideband media transport settings (`Media.*`).
struct MediaSettings
{
    bool enabled = true; ///< local and forwarded sideband media sockets (`afterglow.media.v1`)
    bool sshForward = true; ///< `afterglow ssh` forwards a media socket independently of Control and Scripts
    bool operator==(const MediaSettings&) const = default;
};

/// Render-pass text redaction settings (`Privacy.*`).
struct PrivacySettings
{
    bool enabled = false; ///< start windows with text redaction active
    AfterglowRender::RedactionMode mode = AfterglowRender::RedactionMode::Block;
    QString maskChar = QStringLiteral("\u2022"); ///< replacement character in mask mode
    QStringList patterns; ///< user regular expressions (PCRE2) whose matches are redacted
    /// Built-in preset rule sets: username, home, email, ip and tokens.
    QStringList presets = AfterglowRender::knownRedactionPresets();
    bool redactTitles = true; ///< redact window titles, tab labels, split titles and popup borders
    bool redactChrome = true; ///< redact script dock chrome cells
    bool operator==(const PrivacySettings&) const = default;
};

/// Everything afterglow reads from its config file.
struct Settings
{
    AfterglowRender::FontSpec font;
    AfterglowVt::TerminalOptions terminal;
    /// The theme whose colors terminal has, as Colors.theme picked it for the
    /// desktop's color scheme. Empty when no theme gives the colors, and with
    /// the default colors, which follow the desktop.
    QString themeName;
    /// The accent of the shell or of the color scheme of KDE Plasma, with the
    /// default colors. Unset, the blue of the palette.
    std::optional<AfterglowVt::Rgb> accent;
    WindowSettings window;
    AnimationSettings animation;
    AudioSettings audio;
    QuickTerminalSettings quickTerminal;
    ControlSettings control;
    MuxSettings mux;
    McpSettings mcp;
    MouseSettings mouse;
    LinkSettings links;
    HighlightColors colors;
    double fontSizeStep = 1.0; ///< points that font_bigger and font_smaller add or take away
    bool scriptsAllowReadText = true; ///< scripts may read pane text, selections and semantic regions
    bool scripts = true; ///< run Luau scripts from the scripts directories
    int scriptCommandTimeout = 600000; ///< milliseconds that one command run may take
    /// Bytes of standard input that a command run may get; more refuses the
    /// run. The setting is in KiB. This field and ScriptHost::CommandLimits are in bytes.
    qint64 scriptCommandStdinLimit = qint64(1024) << 10;
    int scriptCommandRunLimit = 16; ///< command runs of one script at once
    /// Bytes of UTF-8 standard output and standard error of one command run (the setting is in KiB).
    qint64 scriptCommandOutputLimit = qint64(16384) << 10;
    int scriptCpuBudget = 250; ///< ms of handler CPU time of one script in each second
    /// Loop iterations of one invocation of a script graph stage, all its loops together.
    int scriptGraphLoopLimit = 4096;
    /// Compiled stages of script graphs that the cache of script stages keeps.
    int scriptGraphCacheEntries = 256;
    /// Seconds that one script graph may take to compile on the worker (GraphCompiler).
    int scriptGraphCompileTime = 10;
    /// Milliseconds of mean GPU time over one second of a window with script graphs (GraphTimeLimits).
    int scriptGraphGpuBudget = 8;
    /// Milliseconds of GPU time of one frame of a window while script graphs run in it.
    int scriptGraphGpuFrameLimit = 100;
    /// Scripts.config: an object of options for each script or package ID,
    /// each at most MaxScriptConfigBytes of JSON, with no null option.
    QVariantMap scriptConfigs;
    /// Scripts.packages: whether each script or package ID is on
    /// (ScriptHost::setPackageStates). Sparse: an ID that it does not name
    /// is off for a package of the library and on for a script of a
    /// scripts directory.
    QHash<QString, bool> scriptPackages;
    /// Scripts.packages.<id>.permissions of the config file, also in the
    /// settings of a profile: the permissions of each package that the
    /// user approved (ScriptHost::setPackagePermissions). Sparse: an ID that it does not
    /// name has none.
    QHash<QString, QStringList> scriptPackagePermissions;
    /// The largest entry of Scripts.config, in bytes of compact JSON, as a package's config.json.
    static constexpr qsizetype MaxScriptConfigBytes = 64 * 1024;
    bool scriptsAllowAgentSessions = false; ///< Scripts.allowAgentSessions: mux_new can start agent sessions
    /// One package index of Scripts.packageIndexes: its short name and the
    /// https or file URL of its index.json.
    struct PackageIndex
    {
        QString name;
        QString url;
        bool operator==(const PackageIndex&) const = default;
    };
    /// Why @p name and @p url cannot be an entry of Scripts.packageIndexes,
    /// or empty when they can: a name of 1 to 32 of a-z, 0-9 and -, not
    /// starting with -, and an https or file URL.
    static QString packageIndexProblem(const QString& name, const QString& url);
    /// The index of phosphorworks/afterglow-packages.
    static inline const QString OfficialPackageIndexUrl =
        QStringLiteral("https://raw.githubusercontent.com/phosphorworks/afterglow-packages/main/index.json");
    /// Scripts.packageIndexes: the package indexes, in the user's order, for
    /// afterglow pkg add ID, pkg search and short-form dependencies.
    QList<PackageIndex> scriptPackageIndexes{{QStringLiteral("official"), OfficialPackageIndexUrl}};
    QString pager = QStringLiteral("less -R");
    /// Terminal.pagerOutputLimit: bytes of a command's output that the pager
    /// gets (the last output, the first on the screen, the last visited, or
    /// a clicked command's).
    std::size_t pagerOutputLimit = std::size_t(1024) << 10;
    /// Terminal.silenceSeconds: the seconds without new text after which
    /// Monitor for Silence tells of a pane.
    int silenceSeconds = 10;
    /// Terminal.shellIntegration: "enabled" or "disabled", or the switches
    /// that turn parts off, as Kitty's shell_integration ("no-title no-sudo"):
    /// read() leaves it in lowercase, each switch once, apart by one space.
    QString shellIntegration = QStringLiteral("enabled");
    bool sshIntegration = true; ///< integrated shells run ssh through `afterglow ssh`
    QString sshTerminfo =
        QStringLiteral("install"); ///< TERM=afterglow on a host without its entry: install or fallback
    bool sshRemoteCommands = false; ///< `afterglow ssh` forwards a socket for the commands marked remote
    /// Seconds of ControlPersist of Afterglow's own ssh master for the mux
    /// sessions of another host (Ssh::sharedCommand): `afterglow mux --ssh`
    /// and the windows of those sessions. `afterglow ssh` makes another
    /// master, which this does not change.
    int sshControlPersist = 10;
    QString shell; ///< empty: the user's login shell
    QString term = QStringLiteral("xterm-256color");
    /// Terminal.paneScopes: the program of each pane runs in a systemd
    /// scope of its own (AfterglowPty::SpawnOptions::scope).
    bool paneScopes = true;
    int paneMemoryMax = 0; ///< MiB: the MemoryMax of each pane's scope, 0 for none
    /// Where a finished selection is copied: nowhere, the primary selection
    /// (middle-click paste), or the clipboard too (Ctrl+V anywhere).
    enum class CopyOnSelect {
        Off,
        Primary,
        Clipboard
    };
    CopyOnSelect copyOnSelect = CopyOnSelect::Primary;
    enum class Bell {
        None,
        Attention,
        Visual,
        Both,
        Desktop ///< the bell of the desktop, which decides about sound and flash
    };
    Bell bell = Bell::Attention;
    /// OSC 9, 99 and 777 notifications, and OSC 7501 status notifications
    /// (Notifications.enabled).
    bool notifications = true;
    /// Notifications one pane may show in notificationRateWindow; 0 for no
    /// limit. Afterglow's own notices do not count (ctl notify and the notify
    /// effect of scripts among them), except the notice at the end of a
    /// script command run without a client (NotificationCenter::showLimitedNotice).
    int notificationRateLimit = 20;
    int notificationRateWindow = 10; ///< seconds that notificationRateLimit counts over
    /// Milliseconds between two program status notifications of one pane.
    int statusNotificationInterval = 3000;
    /// Notifications.filters: a notification that one of these matches is not shown.
    std::vector<NotificationFilter> notificationFilters;
    bool confirmUnsafePaste = true; ///< ask before pasting or dropping lines a shell would run
    bool confirmClose = true; ///< ask before closing where a program is running
    bool hideMouseWhileTyping = false;
    int scrollLines = 3; ///< lines per mouse wheel notch
    int cursorBlinkInterval = 530; ///< milliseconds per blink phase
    int textBlinkInterval = 500; ///< milliseconds per phase of blinking text (SGR 5)
    bool scrollOnOutput = false; ///< new output jumps a scrolled-back pane to the bottom
    bool scrollOnInput = true; ///< typing and pasting jump to the bottom
    /// The bell's sound: empty for none, "default" for the desktop sound
    /// theme's, or a sound file.
    QString bellSound;
    int bellSoundInterval = 250; ///< the fewest milliseconds between two bell sounds
    /// Variables added to the shell's environment.
    std::vector<std::pair<std::string, std::string>> environment;
    QString fileTransferPassword;
    /// Bytes that a delta or compressed upload without a declared size can
    /// write (kitten transfer declares none). 0 sets no limit.
    qint64 fileTransferDeltaLimit = qint64(64) << 30;
    /// Milliseconds that a drag over a pane waits for the answer of a program
    /// that uses Kitty drag and drop, when the drag shows it new types.
    int dragAnswerWait = 100;
    /// Minutes that the files of a remote drag remain after its drop, for a
    /// drop target that copies them later.
    int dragTreeLifetime = 10;
    enum class Permission {
        Allow,
        Ask,
        Deny
    };
    /// Programs reading the clipboard (OSC 52, OSC 5522).
    Permission clipboardRead = Permission::Ask;
    /// Seconds after a paste in which its password lets a program read the
    /// clipboard (OSC 5522 paste events).
    int pasteReadTimeout = 10;
    /// Programs writing the clipboard (OSC 52, OSC 5522).
    Permission clipboardWrite = Permission::Allow;
    /// Files that programs send with iTerm2's protocol (OSC 1337, it2dl).
    Permission downloads = Permission::Ask;
    /// Where downloads go: an absolute path (the ~ or ~/... of the config
    /// expanded to the home directory), or empty for the desktop's download
    /// directory.
    QString downloadDirectory;
    /// Files that programs ask for with iTerm2's protocol (OSC 1337
    /// RequestUpload, it2ul): Ask asks first, then opens a picker for files
    /// or a folder. Deny refuses.
    Permission uploads = Permission::Ask;
    /// The largest upload, in bytes of compressed archive (the setting is in
    /// MiB): its answer goes to the program's input in one piece.
    std::size_t uploadLimit = std::size_t(16) << 20;
    /// The largest Terminal.uploadLimit, in MiB: the answer of an archive
    /// that size, in base64 with its line ends, fits in the input queue of
    /// a PTY (Pty::MaxPendingInput). UploadArchiveTest checks it against
    /// UploadArchive::answerSize.
    static const int MaxUploadLimit;
    // Terminal.graphicsFileTransfer, Terminal.allowScreenReadback and
    // Graphics.quota live in terminal, which enforces them.
    /// Each a map of pattern, action and command, checked when read.
    QVariantList hintPatterns = defaultHintPatterns();
    /// Keys that label hints and URL hints, home row first. Unique, at least two.
    QString hintAlphabet = QStringLiteral("asdfjklghqweruiopzxcvbnmty");
    KeyModes keyModes;
    Keybinds keybinds = Keybinds::defaults();
    /// Keybinds.remapModifiers: none by default, as in kitty.
    ModifierRemap modifierRemap;
    /// Shader references for each chain, applied in order: a pack's directory
    /// name (normally its id), or "<package>.<pack>" for package packs.
    ShaderRefs shaders{.overview = QStringLiteral("phosphor-overview"),
                       .tabTransition = QStringLiteral("phosphor-tabs"),
                       .paneEffects = QStringLiteral("phosphor-panes"),
                       .overlayTransition = QStringLiteral("overlay-fade")};
    /// Reference -> { parameter: value }.
    QVariantMap shaderParams;
    /// Shaders.compute: render graphs may have compute passes.
    bool shaderCompute = true;
    /// Shaders.graphMemory: MiB of GPU memory of the script graphs of the process (GraphMemory).
    int shaderGraphMemory = 256;
    /// Sideband media transport settings (`afterglow.media.v1`).
    MediaSettings media;
    /// Render-pass text redaction settings (`Privacy.*`).
    PrivacySettings privacy;
    bool operator==(const Settings&) const = default;
};

/// The config file (~/.config/phosphor-works/afterglow/config.json) on phosphor-config,
/// with live reload when the file changes. The file holds only the values
/// that differ from the defaults; a missing file means every default, and
/// the first write() or ensureFile() creates it, readable by the owner only.
/// A file that cannot be read at the start gives every default, but with
/// Scripts.enabled and Control.enabled off until it can be read: the file may
/// have turned them off. An empty file counts as one that cannot be read, as
/// it may be a save in progress. A -o override of either with a boolean
/// still wins. A link whose target is gone counts as such a file:
/// PhosphorConfig cannot open it.
class SettingsStore : public QObject
{
    Q_OBJECT

public:
    explicit SettingsStore(QObject* parent = nullptr);
    explicit SettingsStore(const QString& path, QObject* parent = nullptr);
    /// @p overrides ({ "Font": { "size": 14 } }) win over the file, which
    /// is still watched (afterglow -o Font.size=14).
    SettingsStore(const QString& path, const QJsonObject& overrides, QObject* parent = nullptr);
    ~SettingsStore() override;

    /// A theme from the desktop's colors follows a new application palette,
    /// and a font from the desktop follows a new desktop font.
    bool eventFilter(QObject* watched, QEvent* event) override;

    static QString defaultPath();
    /// Machine-readable reference generated from the runtime Phosphor schema.
    /// Each key has its scope: "window" or "app" (scopeOf), and its JSON type.
    /// A string key also has the kind of its text, such as "color" or "file".
    /// A number key has "special" when that value and less have a meaning of
    /// their own below the range.
    static QJsonObject reference();

    /// Whether a key has a value for each window, which a profile can set,
    /// or one value for the whole process.
    enum class Scope : std::uint8_t {
        Window,
        App,
    };
    /// The scope of a key of the schema: the class of the key in
    /// windowScopeKeys() or appScopeKeys().
    static Scope scopeOf(const QString& group, const QString& key);
    /// The keys of each scope, as "Group.key", or "Group.*" for a whole
    /// group. ConfigTest checks that each key of the schema is in exactly
    /// one of the two lists.
    static const QStringList& windowScopeKeys();
    static const QStringList& appScopeKeys();
    /// Whether a profile can set the key: a key of the window scope.
    static bool profileCanSet(const QString& group, const QString& key);

    /// The longest name of a profile, in characters.
    static constexpr qsizetype MaxProfileName = 64;
    /// A profile name has 1 to MaxProfileName letters, digits, underscores
    /// or hyphens, as a project name has.
    static bool validProfileName(const QString& name);
    /// The profiles directory beside the config file.
    QString profilesDirectory() const;
    /// profiles/NAME.json beside the config file.
    QString profilePath(const QString& name) const;
    /// The names of the profile files, sorted. A file whose name is no
    /// valid profile name is not one.
    QStringList profileNames() const;
    /// Why a launch cannot open a window with profile @p name: a name that
    /// is not valid, or one that has no file, with the profiles that there
    /// are. Empty when it can.
    QString profileLaunchProblem(const QString& name) const;
    /// The store of the windows of profile @p name: the base file with the
    /// profile file over it, shared by every window of the profile while
    /// one holds it. Null for an empty name, and on a profile store. A
    /// profile that has no file gives the base config and a problem entry
    /// until its file appears.
    std::shared_ptr<SettingsStore> profileStore(const QString& name);
    /// The settings of profile @p name, as a window of it has them: those
    /// of this store for an empty name, or for a name that no store can
    /// have. A copy, for a program that starts with them. Call it on the
    /// base store: a profile store gives its own settings for every name.
    Settings settingsOfProfile(const QString& name);
    /// The profile stores that windows still hold. Drops the others.
    std::vector<std::shared_ptr<SettingsStore>> liveProfiles();
    /// The profile of this store, empty for the base store.
    QString profile() const
    {
        return m_profile;
    }
    /// The base store: this one, or the one that a profile store lays its
    /// profile over.
    SettingsStore& base()
    {
        return m_base ? *m_base : *this;
    }
    const SettingsStore& base() const
    {
        return m_base ? *m_base : *this;
    }
    /// The colors, the interface font and the look of the chrome that the
    /// shell of the session publishes, none without such a shell. They apply
    /// at once, here and in the profiles: the colors where the user selected no
    /// theme and no ground colors, and the font (WindowSettings::interfaceFont)
    /// and the look (WindowSettings::chromeStyle) everywhere. A family that is
    /// not installed, or that cannot draw the interface, counts as none. A
    /// text size out of the limits counts as the nearest one. Call it on the
    /// base store.
    void setShell(const std::optional<ShellColors>& colors, const QString& interfaceFont = {},
                  const std::optional<ChromeStyle>& style = {});
    /// The file that write() writes @p group.@p key to: the profile file
    /// when the profile sets the key, else the config file.
    QString writePath(const QString& group, const QString& key) const;
    /// Creates the profile file of a profile store, as ensureFile() does for
    /// the config file. False on the base store, or if it cannot.
    bool ensureProfileFile();
    /// Every group, key, default and validator. The store builds its own;
    /// this one is for the tests that check the schema against the structs.
    static PhosphorConfig::Schema schema();

    const Settings& settings() const noexcept
    {
        return m_settings;
    }
    QString path() const
    {
        return m_path;
    }
    /// Creates the config file if it does not exist, holding {} and readable
    /// by the owner only, so that an editor can open it. False if it cannot.
    bool ensureFile();
    /// The files whose change reloads: the config file, every place its
    /// theme could come from and, for a plasma theme, the kdeglobals files.
    /// The set follows each that is a symbolic link itself, so a link target
    /// is not in this list. Only the tests read it: the store watches them
    /// itself.
    QStringList watchedPaths() const
    {
        return QStringList{m_file.path()} + m_files.paths();
    }
    /// What the last read could not use: a file that does not parse, unknown
    /// keys, bad values, missing themes. Each is logged when it appears. A
    /// profile store gives only what its profile adds: the problems of its
    /// profile file, and those of its read that the base store does not
    /// have, each with the name of the profile.
    QStringList problems() const;
    /// problems() without the mistakes that mistakeFound() tells: unknown
    /// keys, entries of a list or a map that do not count, missing themes.
    QStringList partProblems() const;
    /// While they are held, mistakeFound() and problemsChanged() wait, for
    /// example because the session is locked. After that they come only for
    /// what is still there. The store follows its files all the same.
    void setMessagesHeld(bool held);
    bool areMessagesHeld() const
    {
        return m_messagesHeld;
    }
    /// reload(), for a user who asks for it: each mistake gets its message
    /// again.
    void reloadAndTell();

    /// Re-reads the file, and the profile files of the profile stores. A
    /// profile store re-reads its profile file and takes the base document
    /// of its base store. A file that cannot be read, does not parse or does
    /// not hold a JSON object keeps the current settings. So does one that is
    /// empty or only white space, as an editor that saves in place empties it
    /// first. A deleted file means every default. Until the file is read
    /// once, Scripts.enabled and Control.enabled stay off.
    void reload();
    /// Writes one key to the config file and reloads. A value equal to the
    /// default removes the key. A profile store writes a key that its
    /// profile file sets to that file, with the value as it is, and gives
    /// any other key to the base store. Command-line overrides keep winning over the
    /// file. False for an undeclared key, or when the file cannot be read
    /// back (it would lose what it holds) or written. A write that the file
    /// refuses still applies what the file holds.
    bool write(const QString& group, const QString& key, const QVariant& value);
    /// Writes Scripts.packages.<id>.enabled and keeps the other fields of
    /// the entry, as write() does. With @p permissions, also writes the
    /// permissions that the user approved, always to the config file. A
    /// profile store writes enabled to the profile file when the profile
    /// file, as it is now, sets Scripts.packages or @p inProfile is true,
    /// else to the config file. A profile that does not set the key yet
    /// starts from the enabled states of the config file. The profile file
    /// never gets permissions. False when a file cannot be written: a
    /// profile file that does not parse refuses before the config file
    /// changes.
    bool setPackageEnabled(const QString& id, bool enabled, const std::optional<QStringList>& permissions = {},
                           bool inProfile = false);
    /// The packages that profile @p name turns on and off in its own file,
    /// as loadProfile() reads them: enabled of each entry that has a
    /// boolean one. Empty when the file has none or cannot be read.
    QHash<QString, bool> profilePackageStates(const QString& name) const;
    /// Writes Scripts.packageIndexes, each entry an object with a name and a
    /// URL. The caller starts from persisted(), so that an entry that read()
    /// leaves out stays in the file. False when the file cannot be written.
    bool setPackageIndexes(const QVariantList& entries);
    /// What the file holds now for one key, or its default: the value without
    /// command-line overrides. A profile store reads the profile file for a
    /// key that it sets, and the config file for the others. A write built on a current value (a shader
    /// chain that gains a pack) starts from this, so that an override never
    /// reaches the file, and an edit that is not reloaded yet is not lost.
    /// It reads the value as read() does: a value of another JSON type is
    /// the default, and a number of an integer key loses its fraction. A
    /// list keeps its entries as the file holds them; the caller skips those
    /// that read() skips. Scripts.enabled and Control.enabled are false for a
    /// value that is no boolean and for a group that is no object, as read()
    /// keeps them off. An invalid QVariant for an undeclared key.
    QVariant persisted(const QString& group, const QString& key) const;
    /// The names of the themes that Colors.theme can name, from the themes
    /// directory beside the config file on (Themes::available).
    QStringList themeNames() const;
    /// The theme whose colors settings() has, as Colors.theme picked it for
    /// the desktop's color scheme. Empty when no theme gives the colors.
    QString themeName() const
    {
        return m_settings.themeName;
    }

    /// "Group.key=value" as an override; the value is JSON when it parses
    /// (14, true, ["calt"]), else a string. It replaces the file's value as a
    /// whole, also for a map such as Terminal.env. Returns false if malformed
    /// or if the schema has no such key.
    static bool addOverride(QJsonObject& overrides, const QString& assignment);

Q_SIGNALS:
    /// Emitted when settings() changed: after a reload of the file or a
    /// theme, a write(), a new desktop color scheme, palette or font.
    void changed(const Settings& previous);
    /// Emitted once for each read whose problems() differ from the last,
    /// and at the end of a hold (setMessagesHeld).
    void problemsChanged(const QStringList& problems);
    /// One for each save of the config file or a profile file that has a
    /// mistake, also when it is the mistake of the save before, and one for
    /// a mistake at the start. The base store also gives it for its
    /// profiles. @p message is the whole text for the user.
    /// A file that cannot be read is told when it did not change for a
    /// second, because some editors empty the file before they write it.
    void mistakeFound(const QString& message);
    /// Of the base store: the settings of a profile store changed, after
    /// its own changed().
    void profileChanged();

private:
    /// A profile store: what profileStore() makes.
    SettingsStore(SettingsStore& base, const QString& profile);
    bool isProfile() const
    {
        return !m_profile.isEmpty();
    }
    /// Reads the profile file again, as loadFile() reads the config file,
    /// and keeps the keys that a profile can set (m_profileOverlay).
    void loadProfile();
    /// Writes @p group.@p key to the profile file, which sets it.
    bool writeProfile(const QString& group, const QString& key, const QVariant& value);
    /// True, with a warning that names @p name, when the profile file must
    /// not be written now: it does not parse, or an editor emptied it.
    bool profileRefusesWrite(const QString& name);
    /// ensureFile() for the file at @p path.
    static bool ensureFileAt(const QString& path);
    /// The base store applied its document: a profile store takes it.
    void rebase();
    /// The values that win over the config file: the profile's, then the
    /// command-line overrides over them.
    QJsonObject overlayOverrides() const;
    /// Has the backend read and parse the file again (JsonBackend::reload),
    /// so that the document checked is the document used. False, with the
    /// reason in problems(), when the current settings must stay.
    bool loadFile();
    /// Reads the backend's document, emitting changed() if that changes anything.
    void apply();
    /// apply() once, after Qt has delivered the desktop's events of one change.
    void queueApply();
    void watch();
    Settings read();
    /// Follows m_file, which @p file read. Tells a mistake of the start.
    void followFile(const PhosphorConfig::JsonBackend& file);
    /// The message for the wrong values of the last read, whose file held
    /// @p content.
    void tellWrongValues(const QJsonObject& content);
    void tell(const QString& message);
    /// The values that win over the config file: @p overrides, and over them
    /// one for each wrong value. That is the value in use before, or the
    /// default. The wrong value stays in the file. It sets m_mistakes and
    /// m_used, and adds the rest to @p problems.
    QJsonObject layOver(const QJsonObject& overrides, QStringList* problems);
    /// The first usable family of the shell, KDE Plasma and the platform theme.
    QString readInterfaceFont();
    /// The look of the window chrome: of the shell, else of KDE Plasma.
    ChromeStyle readChromeStyle();
    /// Emits problemsChanged() if problems() differ from the last published
    /// (or the startup) list.
    void publishProblems();
    /// The desktop prefers dark colors (for "light:a,dark:b" themes).
    bool darkScheme() const;
    /// The directory of the config file, where its themes directory is.
    QString configDirectory() const;

    QString m_path;
    QJsonObject m_overrides;
    std::unique_ptr<PhosphorConfig::JsonBackend> m_backend;
    std::unique_ptr<PhosphorConfig::Store> m_store;
    Settings m_settings;
    /// The last theme that parsed, kept while its file is saved half-written.
    QString m_themeFile;
    std::shared_ptr<const Theme> m_theme;
    /// The theme name the last read() loaded from (NAME of "plasma:NAME"),
    /// and whether it laid the desktop's colors over it. watch() follows them.
    QString m_themeName;
    bool m_plasmaTheme = false;
    /// The base store: what setShell() gave.
    std::optional<ShellColors> m_shellColors;
    QString m_shellFont;
    std::optional<ChromeStyle> m_shellStyle;
    /// The base store: the shell gives no usable interface font, so the last
    /// read() asked the desktop, and also kdeglobals on KDE Plasma.
    bool m_desktopInterfaceFont = false;
    bool m_plasmaFont = false;
    /// The base store: the shell gives no look of the chrome, so the last
    /// read() asked kdeglobals on KDE Plasma.
    bool m_plasmaStyle = false;
    /// Font.family or Font.size comes from the desktop's fixed-width font.
    bool m_desktopFont = false;
    /// Font.antialiasing or Font.hinting comes from the configuration of fontconfig.
    bool m_desktopFontRendering = false;
    /// An apply() for the desktop events is posted and has not run yet.
    bool m_applyQueued = false;
    /// No read of the file has worked since the start: read() keeps
    /// Scripts.enabled and Control.enabled off, which the file may set,
    /// unless an override sets them to true or false.
    bool m_neverRead = true;
    /// Why the config file, or the profile file of a profile store, cannot
    /// be read.
    QStringList m_fileProblems;
    /// The reasons of the wrong values in that file.
    QStringList m_mistakes;
    /// Those of Scripts.enabled and Control.enabled, which turn off for a
    /// wrong value, with that text.
    QStringList m_switchMistakes;
    /// The reasons of the wrong values that a value of the command line replaces. The user learns of them, but they
    /// are no problem now.
    QStringList m_overriddenMistakes;
    QStringList m_readProblems;
    /// Group to key to the value that the last read took from the files, as
    /// JSON. A default is not in it, and a value of the command line neither.
    QJsonObject m_used;
    /// The wrong values of the last message, and what the last write of the
    /// store put into the file.
    QStringList m_toldMistakes;
    QJsonObject m_ownContent;
    /// A write found a save of the user that m_file has not told of yet.
    bool m_hasUserSave = false;
    PhosphorFsLoader::SettingsFallback m_fallback = PhosphorFsLoader::SettingsFallback::Defaults;
    bool m_messagesHeld = false;
    bool m_hasHeldMessage = false;
    QStringList m_publishedProblems;
    /// Every place the theme could come from, and kdeglobals. It follows the
    /// links among them itself.
    PhosphorFsLoader::WatchedFileSet m_files;
    /// A profile store: the base store, the profile, the profile file and
    /// what it held at its last good read, the keys of it that apply, and
    /// what the read could not use.
    QPointer<SettingsStore> m_base;
    QString m_profile;
    QString m_profilePath;
    std::unique_ptr<PhosphorConfig::JsonBackend> m_profileBackend;
    QJsonObject m_profileOverlay;
    QStringList m_profileProblems;
    QStringList m_profileGroupMistakes;
    /// The config file. A profile store follows its profile file, and gets
    /// the changes of the config file from the base store.
    PhosphorFsLoader::SettingsFileWatcher m_file;
    /// The base store: the profile stores that windows hold.
    QHash<QString, std::weak_ptr<SettingsStore>> m_profiles;
    /// In reload(): apply() leaves the profiles to their own reload.
    bool m_reloading = false;
};

} // namespace Afterglow
