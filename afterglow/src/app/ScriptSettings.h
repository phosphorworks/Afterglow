// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "../config/Settings.h"
#include "../scripting/ScriptHost.h"

#include <QKeySequence>
#include <QMap>
#include <QObject>
#include <QSet>

#include <memory>
#include <utility>

namespace Afterglow {

/// The Scripts.command* limits and Control.allowRemoteReadText as the script host takes them.
inline ScriptHost::CommandLimits commandLimits(const Settings& settings)
{
    return {settings.scriptCommandTimeout, settings.scriptCommandStdinLimit, settings.scriptCommandRunLimit,
            settings.scriptCommandOutputLimit, settings.control.allowRemoteReadText};
}

/// Keybinds.leader and the chords of the script commands, as ev.keybinds gives them.
inline ScriptHost::KeybindSnapshot keybindSnapshot(const Settings& settings)
{
    ScriptHost::KeybindSnapshot snapshot;
    snapshot.leader = settings.keyModes.leader();
    const auto singles = settings.keybinds.scriptKeys();
    for (auto it = singles.cbegin(); it != singles.cend(); ++it) {
        for (int combo : it.value())
            snapshot.scripts[it.key()].append(
                QKeySequence(QKeyCombination::fromCombined(combo)).toString(QKeySequence::PortableText));
    }
    const auto modes = settings.keyModes.scriptBindings();
    for (auto it = modes.cbegin(); it != modes.cend(); ++it) {
        auto& list = snapshot.scripts[it.key()];
        for (const QString& binding : it.value()) {
            if (!list.contains(binding))
                list.append(binding);
        }
    }
    return snapshot;
}

/// What the windows of a profile with @p settings give packages.
inline ScriptHost::ProfileScripts profileScripts(const Settings& settings)
{
    return {settings.scriptConfigs, settings.scriptPackages, keybindSnapshot(settings)};
}

/// The diagnostics rows of the packages that the file of a profile with no
/// open window turns on, when no instance of the config file runs them
/// (status no-window): they load for the windows of the profile when one
/// opens. An ID that no script or package has is unused-package. @p rows
/// are the rows of the script host, @p used the profiles of the open
/// windows, @p states the profilePackageStates() of each profile. An
/// instance that still serves a profile whose last window closed runs
/// until its delay ends: no row for it.
inline QVariantList noWindowRows(const QVariantList& rows, const QSet<QString>& used,
                                 const QMap<QString, QHash<QString, bool>>& states)
{
    QSet<std::pair<QString, QString>> served;
    QSet<QString> known;
    QSet<QString> running;
    QSet<QString> single; // a profile never turns a single-file script on
    for (const QVariant& row : rows) {
        const QVariantMap fields = row.toMap();
        const QString id = fields.value(QStringLiteral("id")).toString();
        const QString path = fields.value(QStringLiteral("path")).toString();
        if (!path.isEmpty() && !path.endsWith(QLatin1String("/package.json")))
            single.insert(id);
        const QString status = fields.value(QStringLiteral("status")).toString();
        for (const QString& name : fields.value(QStringLiteral("profiles")).toStringList())
            served.insert({id, name});
        if (status != QLatin1String("unused-package") && status != QLatin1String("unused-config"))
            known.insert(id);
        if (fields.contains(QStringLiteral("scope")) && fields.value(QStringLiteral("scope")).toString().isEmpty())
            running.insert(id);
    }
    QVariantList out;
    for (auto profile = states.cbegin(); profile != states.cend(); ++profile) {
        const QString& name = profile.key();
        if (used.contains(name))
            continue;
        QStringList ids = profile->keys();
        ids.sort();
        for (const QString& id : std::as_const(ids)) {
            // The instance of the config file runs: it serves the windows of
            // the profile when the profile gives the package the same
            // settings, and else ctl scripts shows it already.
            if (!profile->value(id) || served.contains({id, name}) || running.contains(id) || single.contains(id))
                continue;
            out << (known.contains(id)
                        ? QVariantMap{{QStringLiteral("id"), id},
                                      {QStringLiteral("status"), QStringLiteral("no-window")},
                                      {QStringLiteral("profiles"), QStringList{name}},
                                      {QStringLiteral("error"),
                                       QStringLiteral("Profile %1 turns it on. It loads for the windows of the "
                                                      "profile when one opens")
                                           .arg(name)}}
                        : QVariantMap{{QStringLiteral("id"), id},
                                      {QStringLiteral("status"), QStringLiteral("unused-package")},
                                      {QStringLiteral("profiles"), QStringList{name}},
                                      {QStringLiteral("error"),
                                       QStringLiteral("Profile %1 turns on %2, but no script or package has that ID")
                                           .arg(name, id)}});
        }
    }
    return out;
}

/// noWindowRows() for the profiles beside the config file of @p base.
inline QVariantList noWindowRows(const QVariantList& rows, const QSet<QString>& used, const SettingsStore& base)
{
    QMap<QString, QHash<QString, bool>> states;
    for (const QString& name : base.profileNames())
        if (!used.contains(name))
            states.insert(name, base.profilePackageStates(name));
    return noWindowRows(rows, used, states);
}

/// Applies Scripts.enabled, Scripts.config, Scripts.allowAgentSessions, the
/// key bindings and the command limits to @p scripts now, and on
/// each change of @p settings. Call it once the CommandSocket exists, which
/// follows the same settings: its slot then runs first. So when
/// Scripts.enabled goes off, the runs of `aglow run` fail with that
/// reason before the scripts stop, which would end them as "the script
/// stopped".
inline void followScriptSettings(ScriptHost& scripts, SettingsStore& settings)
{
    const auto apply = [&scripts, &settings] {
        const Settings& s = settings.settings();
        scripts.setCommandLimits(commandLimits(s));
        scripts.setCpuBudget(s.scriptCpuBudget);
        scripts.setScriptConfigs(s.scriptConfigs);
        scripts.setPackageStates(s.scriptPackages, s.scriptPackagePermissions);
        scripts.setAllowAgentSessions(s.scriptsAllowAgentSessions);
        scripts.setKeybinds(keybindSnapshot(s));
        scripts.setEnabled(s.scripts);
    };
    apply();
    QObject::connect(&settings, &SettingsStore::changed, &scripts, apply);
}

} // namespace Afterglow
