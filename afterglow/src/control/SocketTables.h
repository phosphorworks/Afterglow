// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/IpcAccess.h>

#include <QList>

namespace Afterglow {

struct ScriptCommand;

/// What the schema of the socket tells about the calls and the events of each
/// target, beside their signatures: `afterglow ctl help TARGET.NAME` and the
/// shell completions show it. A description is one sentence, and
/// docs/CONTROL.md has the details. A call or an argument without a
/// description fails a test (IpcRouter::withoutDescription).
namespace SocketTables {

/// The "control" target (ControlApi).
QList<PhosphorIpc::IpcFunctionInfo> controlFunctions();
QList<PhosphorIpc::IpcEventInfo> controlEvents();
/// The "commands" target (CommandApi), with an entry for the SCRIPT.COMMAND
/// call of each of @p commands. With @p remote, for the socket of an ssh
/// session, whose runs act on the pane of that session.
QList<PhosphorIpc::IpcFunctionInfo> commandFunctions(const QList<ScriptCommand>& commands, bool remote);
QList<PhosphorIpc::IpcEventInfo> commandEvents();
/// The "launch" target (LaunchApi).
QList<PhosphorIpc::IpcFunctionInfo> launchFunctions();
/// The "media" target (MediaSocketApi).
QList<PhosphorIpc::IpcFunctionInfo> mediaFunctions();

} // namespace SocketTables

} // namespace Afterglow
