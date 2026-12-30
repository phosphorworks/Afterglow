// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SocketTables.h"

#include "CommandSocket.h"
#include "Control.h"
#include "OverlayInputs.h"

#include "../Pane.h"
#include "../scripting/OverlaySpec.h"
#include "../scripting/ScriptPackage.h"

#include <AfterglowProto/IpcServer.h>
#include <AfterglowProto/Run.h>
#include <AfterglowVt/KeyNames.h>

#include "MuxProtocol.h"

#include <QJsonArray>
#include <QSet>

#include <limits>
#include <optional>

namespace Afterglow::SocketTables {

namespace {

using PhosphorIpc::IpcArgumentInfo;
using PhosphorIpc::IpcErrorInfo;
using PhosphorIpc::IpcEventInfo;
using PhosphorIpc::IpcFunctionInfo;
using PhosphorIpc::IpcResultField;

/// The answer waits for the mux daemon: as long as `afterglow ctl` waits.
constexpr int DaemonMs = AfterglowProto::Run::ReplyTimeoutMs;
/// The answer waits for a frame, or for a session and its programs.
constexpr int SlowMs = 3 * DaemonMs;
/// The answer waits for the end of a program, which has no limit: a day, the
/// longest --timeout that the generic commands take.
constexpr int ProgramMs = 86'400'000;

constexpr double MostPane = std::numeric_limits<quint32>::max();

IpcArgumentInfo paneArgument(const QString& description = QStringLiteral("The ID of the pane."))
{
    return {.name = QStringLiteral("pane"), .description = description, .minimum = 0, .maximum = MostPane};
}

IpcArgumentInfo directionArgument(const QString& description)
{
    return {.name = QStringLiteral("direction"),
            .description = description,
            .allowedValues = {QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("up"),
                              QStringLiteral("down")}};
}

IpcArgumentInfo splitDirectionArgument(const QString& description)
{
    return {.name = QStringLiteral("direction"),
            .description = description,
            .allowedValues = {QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("up"),
                              QStringLiteral("down"), QStringLiteral("auto")}};
}

IpcArgumentInfo commandArgument()
{
    return {.name = QStringLiteral("command"),
            .description = QStringLiteral("The program and its arguments, or an empty list for the shell.")};
}

IpcArgumentInfo workingDirectoryArgument()
{
    return {.name = QStringLiteral("workingDirectory"),
            .description = QStringLiteral("The directory of the program: absolute, ~ or from ~/, or empty for the "
                                          "directory that Window.workingDirectory gives.")};
}

IpcErrorInfo tryAgain()
{
    return {.code = QString::fromLatin1(AfterglowMux::Error::TryAgain),
            .description = QStringLiteral("The pane of a mux session has no text from its daemon yet.")};
}

IpcErrorInfo invalidArgument(const QString& description)
{
    return {.code = QString::fromLatin1(AfterglowProto::IpcErrorCode::InvalidArg), .description = description};
}

/// The fields of Control::paneMap.
QList<IpcResultField> paneFields()
{
    return {
        {.name = QStringLiteral("id"),
         .description = QStringLiteral("The pane ID."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("window"),
         .description = QStringLiteral("The window ID."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("tab"),
         .description = QStringLiteral("The position of the tab in its window, from 0."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("tab_id"),
         .description = QStringLiteral("The tab ID, which stays when the tab moves in its window."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("title"),
         .description = QStringLiteral("The pane title."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("cwd"),
         .description = QStringLiteral("The working directory of the pane, or empty when it is unknown."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("command"),
         .description =
             QStringLiteral("The command that runs, or empty at the prompt or without Control.allowReadText."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("cols"),
         .description = QStringLiteral("The number of columns."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("rows"),
         .description = QStringLiteral("The number of rows."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("focused"),
         .description = QStringLiteral("True for the focused pane of the active window."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("zoomed"),
         .description = QStringLiteral("True when the pane is maximized inside its tab."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("context"),
         .description = QStringLiteral(
             "The user or the host of the shell when it is not local as you, such as root or deploy@prod-1."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("status"),
         .description = QStringLiteral("The status that the program reports: idle, working, done, blocked or error."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("status_text"),
         .description = QStringLiteral("The text of that status."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("shell"),
         .description = QStringLiteral("What the shell does: none, prompt, continuation or running."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("input"),
         .description = QStringLiteral("True when the command line at the prompt has text that the user typed."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("last_exit"),
         .description = QStringLiteral("The exit code of the last command of the shell, or null when it is unknown."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("profile"),
         .description = QStringLiteral("The profile of the window, or empty for none."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("session"),
         .description = QStringLiteral("The name of the mux session, only for a pane of a session."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("session_host"),
         .description = QStringLiteral("The ssh destination of the daemon of the session, or empty for this computer."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("session_pane"),
         .description = QStringLiteral("The ID of the pane in the daemon of the session."),
         .type = QStringLiteral("integer")},
    };
}

QList<IpcResultField> listedPaneFields()
{
    return paneFields()
        + QList<IpcResultField>{
            {.name = QStringLiteral("user_vars"),
             .description = QStringLiteral("The user variables that the program of the pane set."),
             .type = QStringLiteral("object")},
            {.name = QStringLiteral("foreground"),
             .description = QStringLiteral(
                 "The process in the foreground of the pane, with pid, cmdline and cwd, or null when it is unknown."),
             .type = QStringLiteral("object")},
            {.name = QStringLiteral("neighbors"),
             .description = QStringLiteral("The pane on each side, by left, right, up and down, or 0 at the edge."),
             .type = QStringLiteral("object")},
        };
}

QList<IpcResultField> redactionFields()
{
    return {
        {.name = QStringLiteral("enabled"),
         .description = QStringLiteral("True while the window hides text."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("mode"),
         .description = QStringLiteral("How the window hides text: block, blur or mask."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("redact_titles"),
         .description = QStringLiteral("True when titles are hidden too."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("redact_chrome"),
         .description = QStringLiteral("True when the text of the script docks is hidden too."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("rules"),
         .description = QStringLiteral("The number of rules that find the text."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("bar_open"),
         .description = QStringLiteral("True while the slim in-window redaction bar is open."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("presets"),
         .description = QStringLiteral("The number of active built-in presets."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("saved_patterns"),
         .description = QStringLiteral("The number of persistent Privacy.patterns entries."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("temporary_patterns"),
         .description = QStringLiteral("Window-local temporary PCRE2 redaction patterns."),
         .type = QStringLiteral("array")},
    };
}

QList<IpcResultField> paneZoomFields()
{
    return {
        {.name = QStringLiteral("zoomed"),
         .description = QStringLiteral("True when a pane fills the tab alone."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("zoomed_pane"),
         .description = QStringLiteral("The ID of the zoomed pane, or 0 when unzoomed."),
         .type = QStringLiteral("integer")},
        {.name = QStringLiteral("pane_count"),
         .description = QStringLiteral("The number of panes in the tab."),
         .type = QStringLiteral("integer")},
    };
}

QList<IpcResultField> paneHeadersFields()
{
    return {
        {.name = QStringLiteral("visible"),
         .description = QStringLiteral("True while the window shows compact pane header bars."),
         .type = QStringLiteral("boolean")},
        {.name = QStringLiteral("configured"),
         .description = QStringLiteral("The configured Window.paneHeaders mode: auto, always or never."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("override"),
         .description = QStringLiteral("The active window override: on, off or empty for none."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("height"),
         .description = QStringLiteral("The height of each pane header bar."),
         .type = QStringLiteral("integer"),
         .unit = QStringLiteral("px")},
    };
}

/// What a project that opens anew adds to the result
/// (TerminalWindow::restoreProject).
QList<IpcResultField> restoredFields()
{
    return {
        {.name = QStringLiteral("pane_ids"),
         .description = QStringLiteral("The new pane IDs by the saved pane IDs, only for a project that opens anew."),
         .type = QStringLiteral("object")},
        {.name = QStringLiteral("tab_ids"),
         .description = QStringLiteral("The new tab IDs by the saved tab IDs, only for a project that opens anew."),
         .type = QStringLiteral("object")},
        {.name = QStringLiteral("warnings"),
         .description = QStringLiteral("What did not open as saved, which can be an empty list."),
         .type = QStringLiteral("array")},
    };
}

/// The result of openRemoteSocket and openRemoteMediaSocket.
QList<IpcResultField> remoteSocketFields(const QString& errors)
{
    return {
        {.name = QStringLiteral("token"),
         .description = QStringLiteral("The token that names the socket in the later calls."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("socket"),
         .description = QStringLiteral("The path of the socket on this computer."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("path"),
         .description = QStringLiteral("The path of the socket on the remote host."),
         .type = QStringLiteral("string")},
        {.name = QStringLiteral("error"), .description = errors, .type = QStringLiteral("string")},
    };
}

/// The arguments that openRemoteSocket and openRemoteMediaSocket share.
QList<IpcArgumentInfo> remoteSocketArguments()
{
    return {
        paneArgument(QStringLiteral("The ID of the pane that afterglow ssh runs in.")),
        {.name = QStringLiteral("pid"),
         .description = QStringLiteral("The process ID of afterglow ssh, whose end closes the socket."),
         .minimum = 1,
         .maximum = std::numeric_limits<int>::max()},
        {.name = QStringLiteral("host"), .description = QStringLiteral("The name of the remote host.")},
        {.name = QStringLiteral("directory"),
         .description = QStringLiteral("The absolute path of the directory for the socket on the remote host.")},
        {.name = QStringLiteral("ssh"),
         .description = QStringLiteral("The options of ssh that reach the shared connection.")},
        {.name = QStringLiteral("destination"), .description = QStringLiteral("The ssh destination.")},
        {.name = QStringLiteral("overlay"),
         .description = QStringLiteral("True when afterglow ssh runs in the overlay of the pane.")},
    };
}

QList<IpcArgumentInfo> forwardFailedArguments()
{
    return {
        {.name = QStringLiteral("token"), .description = QStringLiteral("The token of the socket.")},
        {.name = QStringLiteral("reason"),
         .description = QStringLiteral("Why there is no forward."),
         .allowedValues = {QStringLiteral("forward")}},
    };
}

} // namespace

QList<IpcFunctionInfo> controlFunctions()
{
    return {
        // Panes, tabs and windows.
        {.name = QStringLiteral("listPanes"),
         .description = QStringLiteral("Lists the panes of every window."),
         .result = {.description = QStringLiteral("An object for each pane."), .fields = listedPaneFields()}},
        {.name = QStringLiteral("focusedPane"),
         .description = QStringLiteral("Gives the focused pane, and fails when no pane has the focus."),
         .result = {.description = QStringLiteral("The ID of the pane.")}},
        {.name = QStringLiteral("split"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Splits a pane and starts a program in the new pane."),
         .arguments = {paneArgument(QStringLiteral("The ID of the pane to split.")),
                       splitDirectionArgument(QStringLiteral("The side of the pane that the new pane takes, or auto.")),
                       commandArgument(),
                       {.name = QStringLiteral("options"),
                        .description = QStringLiteral(
                            "The launch options cwd, env, vars, focus, hold, stdin_text, stdin_ansi and size.")}},
         .result = {.description = QStringLiteral("The ID of the new pane.")},
         .errors = {{.code = QString::fromLatin1(AfterglowMux::Error::NoRoom),
                     .description = QStringLiteral("The pane has no room for another pane.")}}},
        {.name = QStringLiteral("newTab"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Opens a tab in the window of a pane."),
         .arguments = {paneArgument(QStringLiteral("The ID of a pane of the window.")),
                       workingDirectoryArgument(),
                       commandArgument(),
                       {.name = QStringLiteral("options"),
                        .description = QStringLiteral(
                            "The launch options cwd, env, vars, focus, hold, stdin_text and stdin_ansi.")}},
         .result = {.description = QStringLiteral("The ID of the pane of the new tab.")}},
        {.name = QStringLiteral("newWindow"),
         .description = QStringLiteral("Opens a window."),
         .arguments = {workingDirectoryArgument(),
                       commandArgument(),
                       {.name = QStringLiteral("options"),
                        .description = QStringLiteral("The launch options cwd, env, vars, hold, profile and from.")}},
         .result = {.description = QStringLiteral("The ID of the pane of the new window.")}},
        {.name = QStringLiteral("focus"),
         .description = QStringLiteral("Gives a pane the focus, and shows its tab and its window."),
         .arguments = {paneArgument()}},
        {.name = QStringLiteral("focusNeighbor"),
         .description = QStringLiteral("Gives the pane beside a pane the focus, and fails at the edge of the tab."),
         .arguments = {paneArgument(QStringLiteral("The ID of the pane to start from.")),
                       directionArgument(QStringLiteral("The side of the pane to look at."))},
         .result = {.description = QStringLiteral("The ID of the pane that got the focus.")}},
        {.name = QStringLiteral("close"),
         .description = QStringLiteral("Closes a pane without a question, also when a program runs in it."),
         .arguments = {paneArgument()}},
        {.name = QStringLiteral("resizePane"),
         .description = QStringLiteral("Moves a split edge of a pane."),
         .arguments = {paneArgument(),
                       directionArgument(QStringLiteral("The direction that the edge moves to.")),
                       {.name = QStringLiteral("cells"),
                        .description = QStringLiteral("How far the edge moves."),
                        .minimum = 1,
                        .maximum = Control::MaxResizeCells,
                        .unit = QStringLiteral("cells")}}},
        {.name = QStringLiteral("movePane"),
         .timeoutMs = DaemonMs,
         .description =
             QStringLiteral("Moves a pane beside or swaps it with another pane, or moves it to a new tab or window."),
         .arguments = {paneArgument(QStringLiteral("The ID of the pane to move.")),
                       {.name = QStringLiteral("target"),
                        .description = QStringLiteral("The ID of the pane to move to or swap with, or 0 for a new "
                                                      "window or a new tab of the same window."),
                        .minimum = 0,
                        .maximum = MostPane},
                       {.name = QStringLiteral("placement"),
                        .description = QStringLiteral("The side of the target, swap, a new tab or a new window."),
                        .allowedValues = {QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("up"),
                                          QStringLiteral("down"), QStringLiteral("swap"), QStringLiteral("new-tab"),
                                          QStringLiteral("new-window")}}},
         .result = {.description = QStringLiteral("The pane after the move."),
                    .type = QStringLiteral("object"),
                    .fields = paneFields()}},
        {.name = QStringLiteral("moveTab"),
         .description = QStringLiteral("Moves the tab of a pane to another position in its window."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("index"),
                        .description = QStringLiteral("The new position of the tab, from 0."),
                        .minimum = 0,
                        .maximum = std::numeric_limits<int>::max()}}},
        {.name = QStringLiteral("detachTab"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral(
             "Moves the tab of a pane to a new window, or the tab of a mux session to a session in the background."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("placement"),
                        .description = QStringLiteral("Where the tab goes."),
                        .allowedValues = {QString(Control::DetachToNewWindow), QString(Control::DetachToBackground)}}},
         .result =
             {.description = QStringLiteral(
                  "The pane in its new window, or only session, session_pane and session_host in the background."),
              .type = QStringLiteral("object"),
              .fields = paneFields()}},
        {.name = QStringLiteral("attachTab"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Moves the tab of a pane into the window of another pane."),
         .arguments = {paneArgument(QStringLiteral("The ID of a pane in the tab to move.")),
                       {.name = QStringLiteral("target"),
                        .description = QStringLiteral("The ID of a pane in the destination window."),
                        .minimum = 1,
                        .maximum = MostPane},
                       {.name = QStringLiteral("index"),
                        .description =
                            QStringLiteral("The tab position in the destination window, from 0, or -1 to append."),
                        .minimum = -1,
                        .maximum = std::numeric_limits<int>::max()}},
         .result = {.description = QStringLiteral("The pane after the tab moved."),
                    .type = QStringLiteral("object"),
                    .fields = paneFields()},
         .errors = {invalidArgument(QStringLiteral("The index is neither -1 nor a whole number of 0 or more."))}},
        {.name = QStringLiteral("paneZoom"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Queries whether a pane is maximized inside its tab."),
         .arguments = {paneArgument()},
         .result = {.description = QStringLiteral("The zoom state of the tab."), .fields = paneZoomFields()}},
        {.name = QStringLiteral("setPaneZoom"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Maximizes or restores a pane inside its tab."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("state"),
                        .description = QStringLiteral("The new zoom state."),
                        .allowedValues = {QStringLiteral("on"), QStringLiteral("off"), QStringLiteral("toggle")}}},
         .result = {.description = QStringLiteral("The new zoom state of the tab."), .fields = paneZoomFields()},
         .errors = {invalidArgument(QStringLiteral("The state is not on, off or toggle."))}},
        {.name = QStringLiteral("setWindowState"),
         .description = QStringLiteral("Sets the state and the size of the window of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("state"),
                        .description = QStringLiteral("The new state, or empty to keep the state."),
                        .allowedValues = {QStringLiteral("fullscreen"), QStringLiteral("maximized"),
                                          QStringLiteral("normal"), QString()}},
                       {.name = QStringLiteral("cols"),
                        .description = QStringLiteral(
                            "The columns of one pane that the window has room for, or 0 with rows 0 to keep the size."),
                        .minimum = 0,
                        .maximum = Control::MaxWindowCells},
                       {.name = QStringLiteral("rows"),
                        .description = QStringLiteral(
                            "The rows of one pane that the window has room for, or 0 with cols 0 to keep the size."),
                        .minimum = 0,
                        .maximum = Control::MaxWindowCells}}},

        // Input and text.
        {.name = QStringLiteral("sendText"),
         .description = QStringLiteral("Sends text to the program of a pane as typed input."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("text"), .description = QStringLiteral("The text to send.")}}},
        {.name = QStringLiteral("paste"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Pastes text into a pane, with paste marks when its program asked for them."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("text"), .description = QStringLiteral("The text to paste.")},
                       {.name = QStringLiteral("options"),
                        .description = QStringLiteral("The booleans prompt, to paste only at an empty prompt, and "
                                                      "enter, to press Enter after the text.")}},
         .errors = {tryAgain(),
                    {.code = QString::fromLatin1(AfterglowMux::Error::NotAtPrompt),
                     .description =
                         QStringLiteral("The option prompt is true, and the shell is not at an empty prompt.")},
                    invalidArgument(QStringLiteral("An option has another name or is no boolean."))}},
        {.name = QStringLiteral("sendKeys"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Types keys into a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("keys"),
                        .description = QStringLiteral("The names of 1 to %1 keys, such as ctrl+c or enter.")
                                           .arg(AfterglowVt::MaxKeysAtOnce)}},
         .errors = {tryAgain()}},
        {.name = QStringLiteral("scroll"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Scrolls a pane, and fails while it shows a full-screen program."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("unit"),
                        .description = QStringLiteral("What the amount counts, or the end of the scrollback to go to."),
                        .allowedValues = {QStringLiteral("lines"), QStringLiteral("pages"), QStringLiteral("prompt"),
                                          QStringLiteral("top"), QStringLiteral("bottom")}},
                       {.name = QStringLiteral("amount"),
                        .description =
                            QStringLiteral("How far to scroll: down when it is positive, up when it is negative."),
                        .minimum = -double(Control::MaxScrollAmount),
                        .maximum = double(Control::MaxScrollAmount)}}},
        {.name = QStringLiteral("getText"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Reads the text of a pane, and needs Control.allowReadText."),
         .arguments =
             {paneArgument(),
              {.name = QStringLiteral("scope"),
               .description = QStringLiteral("The part of the text to read."),
               .allowedValues = {QStringLiteral("screen"), QStringLiteral("scrollback"), QStringLiteral("selection"),
                                 QStringLiteral("last-output"), QStringLiteral("first-output-on-screen"),
                                 QStringLiteral("last-visited-output"), QStringLiteral("since")}},
              {.name = QStringLiteral("options"),
               .description = QStringLiteral(
                   "The booleans ansi, cursor, wrap_markers and keep_end, and the mark for the scope since.")}},
         .result = {.description = QStringLiteral("The text and what is missing from it."),
                    .type = QStringLiteral("object"),
                    .fields = {{.name = QStringLiteral("text"),
                                .description = QStringLiteral("The text."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("truncated"),
                                .description = QStringLiteral("True when the limit of 1 MiB cut the text."),
                                .type = QStringLiteral("boolean")},
                               {.name = QStringLiteral("trimmed"),
                                .description = QStringLiteral(
                                    "Only for the scope since: true when the start of the text left the scrollback."),
                                .type = QStringLiteral("boolean")}}},
         .errors = {tryAgain(),
                    {.code = QString::fromLatin1(AfterglowMux::Error::StaleMark),
                     .description =
                         QStringLiteral("The mark is from before the pane changed its width or cleared its screen.")}}},
        {.name = QStringLiteral("mark"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Gives the place of the cursor, for getText with the scope since."),
         .arguments = {paneArgument()},
         .result = {.description = QStringLiteral("The mark."),
                    .fields = {{.name = QStringLiteral("row"),
                                .description = QStringLiteral("The row of the cursor."),
                                .type = QStringLiteral("integer")},
                               {.name = QStringLiteral("col"),
                                .description = QStringLiteral("The column of the cursor."),
                                .type = QStringLiteral("integer")},
                               {.name = QStringLiteral("epoch"),
                                .description = QStringLiteral("The layout of the rows that the mark belongs to."),
                                .type = QStringLiteral("integer")}}},
         .errors = {tryAgain()}},
        {.name = QStringLiteral("shellRegions"),
         .timeoutMs = DaemonMs,
         .description =
             QStringLiteral("Lists the prompts, command lines and outputs that the shell marked, oldest first."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("after"),
                        .description = QStringLiteral("Lists only the regions with a larger ID."),
                        .minimum = 0,
                        .maximum = Control::RegionIdLimit - 1}},
         .result = {.description = QStringLiteral("An object for each region."),
                    .fields = {{.name = QStringLiteral("id"),
                                .description = QStringLiteral("The region ID, which grows with each new region."),
                                .type = QStringLiteral("integer")},
                               {.name = QStringLiteral("kind"),
                                .description = QStringLiteral("What the region is: prompt, input or output."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("open"),
                                .description = QStringLiteral("True for the newest region while it goes on."),
                                .type = QStringLiteral("boolean")},
                               {.name = QStringLiteral("exit_code"),
                                .description = QStringLiteral(
                                    "The exit code of the command of an output region, or null when it is unknown."),
                                .type = QStringLiteral("integer")},
                               {.name = QStringLiteral("start_trimmed"),
                                .description = QStringLiteral("True when the start of the region left the scrollback."),
                                .type = QStringLiteral("boolean")},
                               {.name = QStringLiteral("available"),
                                .description = QStringLiteral("False when all of the region left the scrollback."),
                                .type = QStringLiteral("boolean")}}},
         .errors = {tryAgain(), invalidArgument(QStringLiteral("The argument after is not a whole number from 0."))}},
        {.name = QStringLiteral("screenshot"),
         .timeoutMs = SlowMs,
         .description =
             QStringLiteral("Takes a PNG image of a pane, its tab or its window, and needs Control.allowReadText."),
         .arguments = {paneArgument(QStringLiteral("The ID of the pane, or 0 for the focused pane.")),
                       {.name = QStringLiteral("scope"),
                        .description = QStringLiteral("What the image shows."),
                        .allowedValues = {QStringLiteral("pane"), QStringLiteral("tab"), QStringLiteral("window")}},
                       {.name = QStringLiteral("redact"),
                        .description =
                            QStringLiteral("True to hide the text that the Privacy rules find, in this image only.")}},
         .result = {.description = QStringLiteral("The image and its size."),
                    .type = QStringLiteral("object"),
                    .fields = {{.name = QStringLiteral("png"),
                                .description = QStringLiteral("The PNG image in base64."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("width"),
                                .description = QStringLiteral("The width of the image."),
                                .type = QStringLiteral("integer"),
                                .unit = QStringLiteral("px")},
                               {.name = QStringLiteral("height"),
                                .description = QStringLiteral("The height of the image."),
                                .type = QStringLiteral("integer"),
                                .unit = QStringLiteral("px")}}},
         .errors = {{.code = QStringLiteral("denied"), .description = QStringLiteral("Control.allowReadText is off.")},
                    {.code = QStringLiteral("busy"),
                     .description = QStringLiteral("%1 screenshots are in progress.").arg(Control::MaxScreenshots)},
                    {.code = QStringLiteral("no_pane"),
                     .description = QStringLiteral("The pane does not exist, or no pane has the focus.")},
                    {.code = QStringLiteral("not_shown"),
                     .description = QStringLiteral("The pane or its window is not on the screen.")},
                    {.code = QStringLiteral("failed"),
                     .description =
                         QStringLiteral("The window drew no frame in time, or the image could not be made.")},
                    {.code = QStringLiteral("cancelled"),
                     .description = QStringLiteral("Control.enabled went off before the image was ready.")}}},
        {.name = QStringLiteral("overlay"),
         .timeoutMs = ProgramMs,
         .description = QStringLiteral("Runs a program over a pane and answers when it exits."),
         .arguments = {paneArgument(QStringLiteral("The ID of the pane, or 0 for the focused pane.")),
                       {.name = QStringLiteral("argv"),
                        .description = QStringLiteral("The program and its arguments.")},
                       {.name = QStringLiteral("options"),
                        .description = QStringLiteral("The options stdin, input, capture, cwd, env, title, footer, "
                                                      "width, height, max_width, max_height, position and border.")}},
         .result = {.description = QStringLiteral("How the program ended."),
                    .type = QStringLiteral("object"),
                    .fields = {{.name = QStringLiteral("exit_code"),
                                .description = QStringLiteral("The exit code of the program."),
                                .type = QStringLiteral("integer")},
                               {.name = QStringLiteral("stdout"),
                                .description = QStringLiteral(
                                    "What the program wrote to its captured output, only with Control.allowReadText."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("truncated"),
                                .description = QStringLiteral("True when the output was cut."),
                                .type = QStringLiteral("boolean")}}},
         .errors = {{.code = QStringLiteral("no_pane"),
                     .description = QStringLiteral("The pane does not exist, or no pane has the focus.")},
                    {.code = QStringLiteral("busy"),
                     .description = QStringLiteral(
                         "The pane has an overlay already, or its window shows a prompt, a dialog or a menu.")},
                    {.code = QStringLiteral("spawn_failed"),
                     .description = QStringLiteral("The program cannot start.")},
                    {.code = QStringLiteral("cancelled"),
                     .description = QStringLiteral("The overlay closed before the program exited.")}}},
        {.name = QStringLiteral("overlayInput"),
         .description =
             QStringLiteral("Sends a part of the standard input for a later overlay call of the same connection."),
         .arguments = {{.name = QStringLiteral("input"),
                        .description = QStringLiteral(
                            "The name that the option input of overlay takes: 1 to 64 letters, digits, _ and -.")},
                       {.name = QStringLiteral("chunk"),
                        .description = QStringLiteral("The next part of the text, at most %1 MiB for all the parts.")
                                           .arg(OverlaySpec::MaxInput >> 20)},
                       {.name = QStringLiteral("eof"), .description = QStringLiteral("True for the last part.")}},
         .result = {.description = QStringLiteral("Always true.")}},

        // Titles, colors and looks.
        {.name = QStringLiteral("setTitle"),
         .description = QStringLiteral("Sets the title of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("title"),
                        .description = QStringLiteral("The title, or empty to follow the program again.")}}},
        {.name = QStringLiteral("setTabTitle"),
         .description = QStringLiteral("Sets the title of the tab of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("title"),
                        .description = QStringLiteral("The title, or empty to follow the focused pane again.")}}},
        {.name = QStringLiteral("setWindowTitle"),
         .description = QStringLiteral("Sets the title of the window of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("title"),
                        .description = QStringLiteral("The title, or empty to follow the focused pane again.")}}},
        {.name = QStringLiteral("getColors"),
         .description = QStringLiteral("Gives the colors of a pane."),
         .arguments = {paneArgument()},
         .result = {.description =
                        QStringLiteral("The colors as #rrggbb by name, or null for a color that follows another."),
                    .fields = {{.name = QStringLiteral("foreground"),
                                .description = QStringLiteral("The color of the text."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("background"),
                                .description = QStringLiteral("The color behind the text."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("cursor"),
                                .description = QStringLiteral("The color of the cursor."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("selection_foreground"),
                                .description = QStringLiteral("The color of selected text."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("selection_background"),
                                .description = QStringLiteral("The color behind selected text."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("color0"),
                                .description =
                                    QStringLiteral("The first of the 256 colors of the palette, color0 to color255."),
                                .type = QStringLiteral("string")}}}},
        {.name = QStringLiteral("setColors"),
         .description = QStringLiteral("Sets colors of a pane, as its program can."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("colors"),
                        .description =
                            QStringLiteral("The new colors by the names of getColors, such as #ff0000 or red.")},
                       {.name = QStringLiteral("reset"),
                        .description = QStringLiteral("True to go back to the configured colors first.")}},
         .errors = {{.code = QString::fromLatin1(Control::SessionPaneCode),
                     .description =
                         QStringLiteral("The pane belongs to a mux session, whose daemon has its colors.")}}},
        {.name = QStringLiteral("setFontSize"),
         .description = QStringLiteral("Sets the font size of the window of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("size"),
                        .description =
                            QStringLiteral("The size in points from 4 to 96, or +N or -N points more or fewer.")},
                       {.name = QStringLiteral("all"), .description = QStringLiteral("True to change every window.")}}},
        {.name = QStringLiteral("setOpacity"),
         .description = QStringLiteral("Sets the background opacity of the window of a pane, until resetOpacity."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("opacity"),
                        .description = QStringLiteral("The opacity, where 0 is clear."),
                        .minimum = 0,
                        .maximum = 1}}},
        {.name = QStringLiteral("resetOpacity"),
         .description = QStringLiteral("Gives the window of a pane the configured background opacity again."),
         .arguments = {paneArgument()}},
        {.name = QStringLiteral("redaction"),
         .description = QStringLiteral("Tells whether the window of a pane hides private text."),
         .arguments = {paneArgument()},
         .result = {.description = QStringLiteral("The state of the window."), .fields = redactionFields()}},
        {.name = QStringLiteral("setRedaction"),
         .description = QStringLiteral("Hides or shows private text in the window of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("state"),
                        .description = QStringLiteral("The new state, where reset follows Privacy.enabled again."),
                        .allowedValues = {QStringLiteral("on"), QStringLiteral("off"), QStringLiteral("toggle"),
                                          QStringLiteral("reset")}}},
         .result = {.description = QStringLiteral("The new state of the window."), .fields = redactionFields()}},
        {.name = QStringLiteral("setRedactionBar"),
         .description = QStringLiteral("Shows, hides or toggles the slim in-window redaction bar."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("state"),
                        .description = QStringLiteral("The bar state: on, off or toggle."),
                        .allowedValues = {QStringLiteral("on"), QStringLiteral("off"), QStringLiteral("toggle")}}},
         .result = {.description = QStringLiteral("The new state of the window."), .fields = redactionFields()}},
        {.name = QStringLiteral("addRedactionPattern"),
         .description = QStringLiteral("Adds a window-local temporary PCRE2 redaction pattern."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("pattern"),
                        .description = QStringLiteral("A PCRE2 regular expression.")}},
         .result = {.description = QStringLiteral("The new state of the window."), .fields = redactionFields()}},
        {.name = QStringLiteral("removeRedactionPattern"),
         .description = QStringLiteral("Removes a window-local temporary redaction pattern."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("pattern"),
                        .description = QStringLiteral("The exact temporary pattern to remove.")}},
         .result = {.description = QStringLiteral("The new state of the window."), .fields = redactionFields()}},
        {.name = QStringLiteral("clearRedactionPatterns"),
         .description = QStringLiteral("Clears all window-local temporary redaction patterns."),
         .arguments = {paneArgument()},
         .result = {.description = QStringLiteral("The new state of the window."), .fields = redactionFields()}},
        {.name = QStringLiteral("paneHeaders"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Queries compact pane header bar visibility in the window of a pane."),
         .arguments = {paneArgument()},
         .result = {.description = QStringLiteral("The pane header state of the window."),
                    .fields = paneHeadersFields()}},
        {.name = QStringLiteral("setPaneHeaders"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Shows or hides compact pane header bars in the window of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("state"),
                        .description = QStringLiteral("The new state, where reset follows Window.paneHeaders again."),
                        .allowedValues = {QStringLiteral("on"), QStringLiteral("off"), QStringLiteral("toggle"),
                                          QStringLiteral("reset")}}},
         .result = {.description = QStringLiteral("The new pane header state of the window."),
                    .fields = paneHeadersFields()},
         .errors = {invalidArgument(QStringLiteral("The state is not on, off, toggle or reset."))}},
        {.name = QStringLiteral("setProfile"),
         .description = QStringLiteral("Gives the window of a pane another profile."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("profile"),
                        .description = QStringLiteral("The name of the profile, or empty for none.")}}},

        // The program, the scripts and the user.
        {.name = QStringLiteral("setUserVar"),
         .description = QStringLiteral("Sets a user variable of a pane, as its program can."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("name"),
                        .description = QStringLiteral("The name: 1 to %1 bytes without an equals sign.")
                                           .arg(Control::MaxUserVarName)},
                       {.name = QStringLiteral("value"), .description = QStringLiteral("The value.")}}},
        {.name = QStringLiteral("signalProgram"),
         .description = QStringLiteral("Sends a signal to the foreground processes of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("signal"),
                        .description =
                            QStringLiteral("The name or the number of the signal, such as INT, SIGTERM or 9.")}}},
        {.name = QStringLiteral("signal"),
         .description = QStringLiteral("Sets a signal channel of a pane, which shaders read."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("channel"),
                        .description = QStringLiteral("The number of the channel."),
                        .minimum = 0,
                        .maximum = Pane::SignalCount - 1},
                       {.name = QStringLiteral("value"), .description = QStringLiteral("The new value.")}}},
        {.name = QStringLiteral("notify"),
         .description = QStringLiteral("Shows a notification for a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("title"), .description = QStringLiteral("The title.")},
                       {.name = QStringLiteral("body"), .description = QStringLiteral("The text.")}}},
        {.name = QStringLiteral("runAction"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Runs a keybind action or a script command in a pane."),
         .arguments = {paneArgument(
                           QStringLiteral("The ID of the pane, or 0 for the focused pane of a script command.")),
                       {.name = QStringLiteral("action"),
                        .description = QStringLiteral("The name of a keybind action, or script:ID.COMMAND.")}}},
        {.name = QStringLiteral("scriptDiagnostics"),
         .description = QStringLiteral("Lists the scripts and the script packages with their state and errors."),
         .result = {.description = QStringLiteral("An object for each script and each package.")}},
        {.name = QStringLiteral("clearGraphStrikes"),
         .description = QStringLiteral("Lets the scripts whose render graphs failed make render graphs again."),
         .result = {.description = QStringLiteral("The IDs of the scripts that had a strike.")}},

        // Sessions, projects and profiles.
        {.name = QStringLiteral("renameSession"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Renames the mux session of the window of a pane."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("name"),
                        .description = QStringLiteral("The new name of the session.")}}},
        {.name = QStringLiteral("openDirectory"),
         .description = QStringLiteral("Opens a directory in a window, or shows the window that has it."),
         .arguments = {{.name = QStringLiteral("directory"),
                        .description = QStringLiteral("The directory: absolute, ~ or from ~/.")},
                       {.name = QStringLiteral("layout"),
                        .description =
                            QStringLiteral("The project whose layout the window takes, or empty for one pane.")}},
         .result = {.description = QStringLiteral("The window of the directory."),
                    .fields =
                        QList<IpcResultField>{
                            {.name = QStringLiteral("window_id"),
                             .description = QStringLiteral("The window ID."),
                             .type = QStringLiteral("integer")},
                            {.name = QStringLiteral("pane_id"),
                             .description = QStringLiteral("The ID of the focused pane of the window."),
                             .type = QStringLiteral("integer")},
                            {.name = QStringLiteral("cwd"),
                             .description = QStringLiteral("The absolute path of the directory."),
                             .type = QStringLiteral("string")},
                            {.name = QStringLiteral("reused"),
                             .description = QStringLiteral("True when the window was open before."),
                             .type = QStringLiteral("boolean")}}
                        + restoredFields()}},
        {.name = QStringLiteral("projects"),
         .description = QStringLiteral("Lists the saved projects."),
         .result = {.description = QStringLiteral("The names of the projects.")}},
        {.name = QStringLiteral("profiles"),
         .description = QStringLiteral("Lists the profiles."),
         .result = {.description = QStringLiteral("The names of the profiles, sorted.")}},
        {.name = QStringLiteral("saveProject"),
         .description = QStringLiteral("Saves the window of a pane as a project."),
         .arguments = {paneArgument(),
                       {.name = QStringLiteral("name"), .description = QStringLiteral("The name of the project.")},
                       {.name = QStringLiteral("overwrite"),
                        .description = QStringLiteral("True to replace a project of the same name.")}},
         .result = {.description = QStringLiteral("The project and its window."),
                    .fields = {{.name = QStringLiteral("name"),
                                .description = QStringLiteral("The name of the project."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("window_id"),
                                .description = QStringLiteral("The window ID."),
                                .type = QStringLiteral("integer")},
                               {.name = QStringLiteral("warnings"),
                                .description = QStringLiteral(
                                    "The commands that the project saves as the shell, only when there are some."),
                                .type = QStringLiteral("array")}}}},
        {.name = QStringLiteral("openProject"),
         .timeoutMs = SlowMs,
         .description = QStringLiteral("Opens a project, or shows the window that has it."),
         .arguments = {{.name = QStringLiteral("name"), .description = QStringLiteral("The name of the project.")},
                       {.name = QStringLiteral("newInstance"),
                        .description = QStringLiteral("True to open another window, also when one has the project.")},
                       {.name = QStringLiteral("mode"),
                        .description =
                            QStringLiteral("What the project opens into, or empty for what the project says."),
                        .allowedValues = {QStringLiteral("session"), QStringLiteral("window"), QString()}}},
         .result = {.description = QStringLiteral("The window of the project."),
                    .type = QStringLiteral("object"),
                    .fields =
                        QList<IpcResultField>{
                            {.name = QStringLiteral("name"),
                             .description = QStringLiteral("The name of the project."),
                             .type = QStringLiteral("string")},
                            {.name = QStringLiteral("window_id"),
                             .description = QStringLiteral("The window ID."),
                             .type = QStringLiteral("integer")},
                            {.name = QStringLiteral("reused"),
                             .description = QStringLiteral("True when a window had the project before."),
                             .type = QStringLiteral("boolean")},
                            {.name = QStringLiteral("session"),
                             .description =
                                 QStringLiteral("The name of the mux session, only for a project in a session."),
                             .type = QStringLiteral("string")}}
                        + restoredFields()}},

        // For afterglow ssh.
        {.name = QStringLiteral("remoteCommandsEnabled"),
         .description = QStringLiteral("Tells afterglow ssh whether the settings allow remote commands."),
         .result = {.description = QStringLiteral("True when they do.")}},
        {.name = QStringLiteral("openRemoteSocket"),
         .description =
             QStringLiteral("Opens the socket that afterglow ssh forwards to a remote host for remote commands."),
         .arguments = remoteSocketArguments()
             + QList<IpcArgumentInfo>{{.name = QStringLiteral("protocol"),
                                       .description = QStringLiteral("The protocol version of the remote aglow."),
                                       .minimum = -1e9,
                                       .maximum = 1e9}},
         .result = {.description = QStringLiteral("The socket, or the reason why there is none."),
                    .fields = remoteSocketFields(
                        QStringLiteral("Why there is no socket, in place of socket and path: version or length."))}},
        {.name = QStringLiteral("remoteSocketForwarded"),
         .description = QStringLiteral("Tells the pane that ssh forwards the socket now."),
         .arguments = {{.name = QStringLiteral("token"), .description = QStringLiteral("The token of the socket.")}}},
        {.name = QStringLiteral("remoteSocketFailed"),
         .description = QStringLiteral("Closes a socket that ssh could not forward."),
         .arguments = forwardFailedArguments()},
    };
}

QList<IpcEventInfo> controlEvents()
{
    const IpcArgumentInfo pane{.name = QStringLiteral("pane"), .description = QStringLiteral("The ID of the pane.")};
    return {
        {.name = QStringLiteral("paneCreated"), .description = QStringLiteral("A pane opened."), .arguments = {pane}},
        {.name = QStringLiteral("paneMoved"),
         .description = QStringLiteral("A pane moved to another split, tab or window, or its tab moved."),
         .arguments = {pane}},
        {.name = QStringLiteral("paneClosed"), .description = QStringLiteral("A pane closed."), .arguments = {pane}},
        {.name = QStringLiteral("titleChanged"),
         .description = QStringLiteral("The title of a pane changed."),
         .arguments = {pane, {.name = QStringLiteral("title"), .description = QStringLiteral("The new title.")}}},
        {.name = QStringLiteral("bell"),
         .description = QStringLiteral("The program of a pane rang the bell."),
         .arguments = {pane}},
        {.name = QStringLiteral("commandStarted"),
         .description = QStringLiteral("The shell of a pane started a command."),
         .arguments = {pane,
                       {.name = QStringLiteral("command"),
                        .description = QStringLiteral("The command, or empty without Control.allowReadText.")}}},
        {.name = QStringLiteral("commandFinished"),
         .description = QStringLiteral("A command of the shell of a pane ended."),
         .arguments = {pane,
                       {.name = QStringLiteral("command"),
                        .description = QStringLiteral("The command, or empty without Control.allowReadText.")},
                       {.name = QStringLiteral("exitCode"),
                        .description = QStringLiteral("The exit code of the command, or -1 when the shell gave none.")},
                       {.name = QStringLiteral("durationMs"),
                        .description = QStringLiteral("How long the command ran."),
                        .unit = QStringLiteral("ms")}}},
        {.name = QStringLiteral("statusChanged"),
         .description = QStringLiteral("The program of a pane reported another status."),
         .arguments = {pane,
                       {.name = QStringLiteral("state"),
                        .description = QStringLiteral("The new state."),
                        .allowedValues = {QStringLiteral("idle"), QStringLiteral("working"), QStringLiteral("done"),
                                          QStringLiteral("blocked"), QStringLiteral("error")}},
                       {.name = QStringLiteral("text"), .description = QStringLiteral("The text of the status.")}}},
        {.name = QStringLiteral("focusChanged"),
         .description = QStringLiteral("A pane got the focus."),
         .arguments = {pane}},
        {.name = QStringLiteral("userVarChanged"),
         .description = QStringLiteral("A user variable of a pane changed."),
         .arguments = {pane,
                       {.name = QStringLiteral("name"), .description = QStringLiteral("The name of the variable.")},
                       {.name = QStringLiteral("value"),
                        .description = QStringLiteral("The new value, or empty without Control.allowReadText.")}}},
        {.name = QStringLiteral("contextChanged"),
         .description = QStringLiteral("The user or the host of the shell of a pane changed."),
         .arguments = {pane,
                       {.name = QStringLiteral("context"),
                        .description = QStringLiteral("The new context, such as root or deploy@prod-1, or empty.")}}},
        {.name = QStringLiteral("shellChanged"),
         .description = QStringLiteral("The shell of a pane changed its state or showed a new prompt."),
         .arguments = {pane,
                       {.name = QStringLiteral("state"),
                        .description = QStringLiteral("What the shell does now."),
                        .allowedValues = {QStringLiteral("none"), QStringLiteral("prompt"),
                                          QStringLiteral("continuation"), QStringLiteral("running")}}}},
        {.name = QStringLiteral("textChanged"),
         .description = QStringLiteral("The text of a pane, its cursor or its view changed."),
         .arguments = {pane}},
    };
}

QList<IpcFunctionInfo> commandFunctions(const QList<ScriptCommand>& commands, bool remote)
{
    const IpcArgumentInfo run{
        .name = QStringLiteral("run"),
        .description = QStringLiteral("The run ID, which the client makes up: 1 to 64 letters, digits, _ and -.")};
    const PhosphorIpc::IpcResultInfo ended{.description = QStringLiteral("The end of the run."),
                                           .type = QStringLiteral("object"),
                                           .fields = {{.name = QStringLiteral("exit"),
                                                       .description = QStringLiteral("The exit status of the command."),
                                                       .type = QStringLiteral("integer")}}};
    QList<IpcFunctionInfo> functions{
        {.name = QStringLiteral("list"),
         .description = remote ? QStringLiteral("Lists the commands of the scripts that a remote host can run.")
                               : QStringLiteral("Lists the commands of the scripts."),
         .result = {.description = QStringLiteral("An object for each command."),
                    .fields = {{.name = QStringLiteral("script"),
                                .description = QStringLiteral("The ID of the script."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("command"),
                                .description = QStringLiteral("The name of the command."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("summary"),
                                .description = QStringLiteral("What the command does."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("usage"),
                                .description = QStringLiteral("The arguments of the command."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("palette"),
                                .description =
                                    QStringLiteral("The title in the command palette, or empty when it is not there."),
                                .type = QStringLiteral("string")},
                               {.name = QStringLiteral("stdin"),
                                .description = QStringLiteral("True when the command reads standard input."),
                                .type = QStringLiteral("boolean")},
                               {.name = QStringLiteral("remote"),
                                .description = QStringLiteral("True when a remote host can run the command."),
                                .type = QStringLiteral("boolean")}}}},
        {.name = QStringLiteral("input"),
         .description = QStringLiteral("Sends a part of the standard input of a run before the run starts."),
         .arguments = {run,
                       {.name = QStringLiteral("chunk"), .description = QStringLiteral("The next part of the text.")},
                       {.name = QStringLiteral("eof"), .description = QStringLiteral("True for the last part.")}},
         .result = {.description = QStringLiteral("Always true.")},
         .errors = {{.code = QString::fromLatin1(CommandSocket::InputTooLarge),
                     .description = QStringLiteral("The input of the run is over Scripts.commandStdinLimit.")}}},
        {.name = QStringLiteral("run"),
         .timeoutMs = ProgramMs,
         .description = QStringLiteral("Runs a command of a script and answers when it ends."),
         .arguments =
             {run,
              {.name = QStringLiteral("script"), .description = QStringLiteral("The ID of the script.")},
              {.name = QStringLiteral("command"), .description = QStringLiteral("The name of the command.")},
              {.name = QStringLiteral("args"), .description = QStringLiteral("The arguments of the command.")},
              {.name = QStringLiteral("cwd"),
               .description = remote
                   ? QStringLiteral("The absolute path of the directory of the run on the remote host, or empty.")
                   : QStringLiteral(
                         "The absolute path of the directory of the run, or empty for the directory of the pane.")},
              paneArgument(
                  remote ? QStringLiteral("The ID of the pane of the remote session, or 0 for the same pane.")
                         : QStringLiteral("The ID of the pane that the command acts on, or 0 for the focused pane."))},
         .result = ended,
         .errors = {{.code = QString::fromLatin1(CommandSocket::NoSuchCommand),
                     .description = QStringLiteral("The script or the command does not exist.")}}},
        {.name = QStringLiteral("ack"),
         .description = QStringLiteral("Tells how much output of a run the client wrote, so that more can come."),
         .arguments = {run,
                       {.name = QStringLiteral("bytes"),
                        .description = QStringLiteral("The size of the event lines that the client wrote."),
                        .minimum = 0,
                        .unit = QStringLiteral("bytes")}}},
        {.name = QStringLiteral("cancel"),
         .description = QStringLiteral("Ends a run, or drops the input of a run that did not start."),
         .arguments = {run}},
    };
    // A script without a summary for each command does not load (readCommands).
    for (const ScriptCommand& command : commands) {
        functions.append({.name = command.token(),
                          .timeoutMs = ProgramMs,
                          .description = command.summary,
                          .arguments = {{.name = QStringLiteral("args"),
                                         .description = command.usage.isEmpty()
                                             ? QStringLiteral("The arguments of the command.")
                                             : QStringLiteral("The arguments of the command: %1").arg(command.usage)}},
                          .result = ended});
    }
    return functions;
}

QList<IpcEventInfo> commandEvents()
{
    const IpcArgumentInfo run{.name = QStringLiteral("run"), .description = QStringLiteral("The run ID.")};
    return {
        {.name = QStringLiteral("stdout"),
         .description = QStringLiteral("A run wrote to its standard output, sent only to the client that started it."),
         .arguments = {run,
                       {.name = QStringLiteral("text"),
                        .description = QStringLiteral("The next part of the output.")}}},
        {.name = QStringLiteral("stderr"),
         .description = QStringLiteral("A run wrote to its standard error, sent only to the client that started it."),
         .arguments = {run,
                       {.name = QStringLiteral("text"),
                        .description = QStringLiteral("The next part of the messages.")}}},
    };
}

QList<IpcFunctionInfo> launchFunctions()
{
    return {
        {.name = QStringLiteral("newWindow"),
         .timeoutMs = SlowMs,
         .description = QStringLiteral("Opens a window for another start of afterglow."),
         .arguments = {{.name = QStringLiteral("workingDirectory"),
                        .description = QStringLiteral(
                            "The directory of the other start, which Window.workingDirectory can replace.")},
                       commandArgument(),
                       {.name = QStringLiteral("options"),
                        .description = QStringLiteral("The options directoryGiven, title, hold, activationToken, "
                                                      "session, takeover, sessionHost and profile.")}}},
        {.name = QStringLiteral("splitPane"),
         .timeoutMs = DaemonMs,
         .description = QStringLiteral("Splits an existing pane for another start of afterglow."),
         .arguments =
             {splitDirectionArgument(QStringLiteral("The side of the pane that the new pane takes, or auto.")),
              {.name = QStringLiteral("workingDirectory"),
               .description = QStringLiteral(
                   "The directory of the new pane when directoryGiven is true. Otherwise Afterglow ignores it.")},
              commandArgument(),
              {.name = QStringLiteral("options"),
               .description = QStringLiteral("The options target, directoryGiven, title, hold and activationToken.")}}},
        {.name = QStringLiteral("toggleQuickTerminal"),
         .description = QStringLiteral("Shows or hides the quick terminal.")},
    };
}

QList<IpcFunctionInfo> mediaFunctions()
{
    return {
        {.name = QStringLiteral("sshForwardEnabled"),
         .description =
             QStringLiteral("Tells afterglow ssh whether the settings allow a media socket for a remote host."),
         .result = {.description = QStringLiteral("True when they do.")}},
        {.name = QStringLiteral("sshForwardEnabledForPane"),
         .description =
             QStringLiteral("Tells afterglow ssh whether its pane can have a media socket for a remote host."),
         .arguments = {paneArgument(QStringLiteral("The ID of the pane that afterglow ssh runs in.")),
                       {.name = QStringLiteral("overlay"),
                        .description = QStringLiteral(
                            "True when afterglow ssh runs in the overlay of the pane, which gets no media socket.")}},
         .result = {.description = QStringLiteral("True when it can.")}},
        {.name = QStringLiteral("openRemoteMediaSocket"),
         .description =
             QStringLiteral("Opens the socket that afterglow ssh forwards to a remote host for images and video."),
         .arguments = remoteSocketArguments(),
         .result = {.description = QStringLiteral("The socket, or the reason why there is none."),
                    .fields = remoteSocketFields(
                        QStringLiteral("Why there is no socket, in place of socket and path: length."))}},
        {.name = QStringLiteral("remoteMediaSocketForwarded"),
         .description = QStringLiteral("Tells the pane that ssh forwards the media socket now."),
         .arguments = {{.name = QStringLiteral("token"), .description = QStringLiteral("The token of the socket.")}}},
        {.name = QStringLiteral("remoteMediaSocketFailed"),
         .description = QStringLiteral("Closes a media socket that ssh could not forward."),
         .arguments = forwardFailedArguments()},
    };
}

} // namespace Afterglow::SocketTables
