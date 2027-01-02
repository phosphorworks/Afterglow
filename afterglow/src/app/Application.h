// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "QuickShortcut.h"
#include "SessionLock.h"
#include "RestoreStore.h"
#include "SessionEnd.h"
#include "../TerminalWindow.h"
#include "../audio/AudioController.h"
#include "../chrome/ChromeEngine.h"
#include "../control/Control.h"
#include "../desktop/ShellAppearance.h"
#include "../control/CommandSocket.h"
#include "../control/RemoteSockets.h"
#include "../control/ControlSocket.h"
#include "../config/Settings.h"
#include "../media/MediaServer.h"
#include "../scripting/ScriptHost.h"
#include "../shaders/ShaderLibrary.h"
#include "Services.h"

#include <AfterglowRender/GpuDevice.h>
#include <PhosphorFsLoader/ReleaseNotes.h>
#include <PhosphorIpc/IpcCallContext.h>

#include <QJsonObject>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QPointer>
#include <QHash>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace Afterglow {

class Application;
class InstanceSocket;
struct LaunchMailbox;
struct SessionAttached;

/// The "launch" target of the process's socket. Later launches of the same
/// executable hand their window over to this process, so every window shares
/// its GPU device. The application registers it once it is ready: a launch
/// that arrives before gets NO_SUCH_TARGET and asks again.
class LaunchApi : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT

public:
    static constexpr const char* Target = "launch";

    explicit LaunchApi(Application& application);

    /// A window for another launch, started from @p workingDirectory.
    /// @p options: directoryGiven (afterglow -d: start in it, whatever the
    /// workingDirectory setting), title, hold, activationToken (the
    /// launcher's XDG_ACTIVATION_TOKEN, which lets the window take focus),
    /// session (afterglow mux attach: show that mux session), sessionHost
    /// (the ssh destination whose daemon runs the session, empty for this
    /// computer), takeover (true by default: take the session from a
    /// window that shows it) and profile (afterglow --profile: the profile
    /// of the window, which must have a file). Fails when the window's
    /// program cannot start, the profile has no file, or the session cannot
    /// show. The answer for a session comes once its
    /// window shows: the attach waits for the daemon off the GUI thread.
    Q_INVOKABLE void newWindow(const QString& workingDirectory, const QStringList& command, const QVariantMap& options);
    /// Splits an existing pane in this process for another launch
    /// (`afterglow --split <dir>`). @p options: target (optional pane ID; 0 or
    /// omitted uses the focused pane), directoryGiven, title, hold and
    /// activationToken.
    Q_INVOKABLE void splitPane(const QString& direction, const QString& workingDirectory, const QStringList& command,
                               const QVariantMap& options);
    /// Fails when the quick terminal's shell cannot start.
    Q_INVOKABLE void toggleQuickTerminal();

private:
    Application& m_application;
};

/// The afterglow process, normally one for each Wayland display. Launches of
/// the same executable with the same settings hand their request over the
/// process's socket (InstanceSocket), so every window shares this process's
/// GPU device. A launch with --config, -o or --class, or of a different
/// build, runs on its own.
class Application : public QObject
{
    Q_OBJECT

public:
    /// Where the scripts come from (Scripts.enabled).
    enum class ScriptDirectories : std::uint8_t {
        /// The data directories (XDG_DATA_HOME, XDG_DATA_DIRS), then the one
        /// beside the config file.
        System,
        /// Only the one beside the config file: for the native window tests,
        /// which no script that the system installs may change.
        ConfigOnly,
    };

    /// @p socket carries launches and external control. @p configPath (empty
    /// for the usual one) and @p overrides (afterglow -o) set up the settings.
    /// @p scriptDirectories says where scripts come from.
    explicit Application(InstanceSocket& socket, const QString& configPath = {}, const QJsonObject& overrides = {},
                         ScriptDirectories scriptDirectories = ScriptDirectories::System);
    ~Application() override;

    /// A window with @p options. Without a profile in them, the quick
    /// terminal takes QuickTerminal.profile and another window
    /// Window.profile.
    TerminalWindow* newWindow(const WindowOptions& options);
    /// The end of openLaunch(): an error message, empty on success.
    using LaunchDone = std::function<void(const QString& error)>;
    /// The window of a launch, this process's own or a later one's (the
    /// options of LaunchApi::newWindow). @p done gets the outcome once. The
    /// window of a mux session waits for its daemon, over ssh for another
    /// host, off the GUI thread: @p done runs later, unless this object
    /// goes first. Every other launch ends before this returns.
    void openLaunch(const QString& workingDirectory, const QStringList& command, const QVariantMap& options,
                    LaunchDone done);
    /// Splits an existing pane for a forwarded `afterglow --split` launch
    /// (the options of LaunchApi::splitPane). @p done gets the outcome once.
    void openSplit(const QString& direction, const QString& workingDirectory, const QStringList& command,
                   const QVariantMap& options, LaunchDone done);
    /// An error message, empty on success.
    QString toggleQuickTerminal();
    /// The control of the windows, as `afterglow ctl` reaches it. Only the
    /// native window tests call it: the application itself reaches Control
    /// through its own members.
    Control& control()
    {
        return m_control;
    }
    /// The media server of the panes. Only the native window tests call it.
    MediaServer& mediaServer()
    {
        return m_mediaServer;
    }
    /// QuitSignals::arrived(): with Window.restoreAfterLogout and no session
    /// monitor, SIGTERM and SIGHUP save the windows before they close.
    void quitBySignal(int signal);
    /// Saves the windows for the next start (Window.restoreAfterLogout), as
    /// the end of the desktop session does. The native tests call it too.
    void saveForRestore();
    /// Opens the windows that the last end of the desktop session saved, for
    /// a start with no command, no directory and no session: true when it
    /// opened one. The snapshot goes, whether it restored or not.
    bool restoreAfterLogout();

protected:
    /// Sees the application's QEvent::Quit before Qt closes the windows.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /// A launch whose session window waits for the daemon off the GUI thread.
    struct SessionLaunch
    {
        WindowOptions window;
        QVariantMap options; ///< openLaunch()'s
        LaunchDone done;
        QString session;
        QString host;
        /// A later launch of the same session while the attach waits. It
        /// gets the window of this attach, as a launch whose session a
        /// window shows already gets that window, raised with its own
        /// activation token.
        struct Joined
        {
            QString workingDirectory;
            QStringList command;
            QVariantMap options; ///< openLaunch()'s
            LaunchDone done;
        };
        QList<Joined> joined;
    };

    /// Gives the global shortcut of the quick terminal to the desktop. Without a service for it, this waits for one.
    void bindShortcuts();
    void quitWhenNoWindowsRemain();
    /// Gives the script host the profile of each window, and the script
    /// settings of each profile in use (ScriptHost::setWindowProfiles).
    void updateScriptProfiles();
    /// Starts or stops the session monitor as Window.restoreAfterLogout says.
    void followRestore();
    /// The snapshot of the windows: up to @p historyRows of each pane.
    RestoreSnapshot restoreSnapshot(int historyRows) const;
    /// A window of a restore: @p project, with a shell in each pane and
    /// @p texts above it, @p width by @p height in @p state. Null when its
    /// layout does not open.
    TerminalWindow* restoreWindow(const QJsonObject& project, const QHash<QString, TerminalWindow::RestoredText>& texts,
                                  int width, int height, const QString& state);
    /// The end of the attach of launch @p id, on the GUI thread.
    void sessionAttached(quint64 id, SessionAttached& attached);
    /// Shows session @p session in a new window of @p window once its attach
    /// (@p attached) answered, and brings it to the front with the
    /// activation token of @p options: an error message, empty on success.
    QString showAttached(const QString& session, SessionAttached& attached, WindowOptions window,
                         const QVariantMap& options);
    /// Shows @p window, made with @p options, as a launch does.
    QString showLaunch(const WindowOptions& window, const QVariantMap& options);
    /// The window of this process that shows session @p session of @p host,
    /// or null. The host is compared as given.
    static TerminalWindow* sessionWindow(const QString& session, const QString& host);
    /// Brings @p window to the front as it is, its tab and its focus kept,
    /// with the launcher's activation token of @p options.
    static void raiseForLaunch(TerminalWindow* window, const QVariantMap& options);

    SettingsStore m_settings;
    /// A message about a mistake in a settings file waits for the unlock.
    SessionLockWatch m_sessionLock;
    AfterglowRender::GpuDevice m_device;
    // The engine of the next window's chrome, which starts to load the
    // chrome type here, with the style chosen (Startup.h). Each window keeps
    // its own engine.
    ChromeEngines m_chromeEngines;
    // Before a window: it waits for the colors and the font of the shell, so
    // that the first program and the first frame have them.
    ShellAppearance m_shellAppearance{m_settings};
    ShaderLibrary m_shaders;
    // Before the services, which hand the script host to windows.
    Control m_control;
    InstanceSocket& m_socket;
    ControlSocket m_controlSocket;
    ScriptHost m_scripts;
    // After the scripts: it goes first and fails the replies that wait, and
    // the scripts then end its runs without a client.
    CommandSocket m_commandSocket;
    // After the scripts and the control target, which calls it.
    RemoteSockets m_remoteSockets;
    // Sideband media server and its independent `"media"` IPC target.
    MediaServer m_mediaServer;
    MediaSocketApi m_mediaSocketApi;
    AudioController m_audio;
    PhosphorFsLoader::ReleaseNotesStore m_whatsNew;
    Services m_services;

    QPointer<TerminalWindow> m_quick;
    std::unique_ptr<QuickShortcut> m_quickShortcut;
    std::optional<QString> m_startShortcut; ///< QuickTerminal.shortcut at the first bindShortcuts()
    QDBusServiceWatcher* m_shortcutServices = nullptr; ///< while no service for global shortcuts runs
    LaunchApi m_launch;
    /// The launches whose session attaches wait, by their numbers.
    QHash<quint64, SessionLaunch> m_sessionLaunches;
    quint64 m_lastSessionLaunch = 0;
    /// Where those attaches answer: this object while it lives.
    std::shared_ptr<LaunchMailbox> m_mailbox;
    /// The snapshot of this instance for Window.restoreAfterLogout, whose
    /// lock it holds while it runs (m_restoreHeld).
    std::unique_ptr<RestoreStore> m_restore;
    QString m_restoreKey;
    bool m_restoreHeld = false;
    bool m_quitting = false; ///< ~Application closes the windows: no script scans
    SessionEndWatch* m_sessionEnd = nullptr;
};

} // namespace Afterglow
