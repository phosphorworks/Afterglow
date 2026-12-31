// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowsettings.h"

#include "afterglowmodulelogging.h"
#include "configschema.h"

#include "config/SettingRules.h"
#include "config/SettingsFile.h"

#include <PhosphorConfig/JsonBackend.h>

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>

#include <algorithm>
#include <utility>

namespace Afterglow::ControlModule {

using PhosphorConfig::KeyDef;
using PhosphorControl::ConfigKeyList;
using PhosphorFsLoader::SettingsFallback;
using PhosphorFsLoader::SettingsFileWatcher;

namespace {

/// The key that turns off a group that fails closed
constexpr QLatin1StringView kSwitch("enabled");

/// Whether Afterglow makes a difference between the default of @p def in the file and no value there.
[[nodiscard]] bool countsAsGiven(const QString& group, const KeyDef& def)
{
    if (group == QLatin1String("Colors")
        && (def.key == QLatin1String("palette") || def.key == QLatin1String("visualBellIntensity"))) {
        return true;
    }
    return SettingRules::isColorKey(group, def) && !def.defaultValue.toString().isEmpty();
}

/// @p mine with the changes that others made from @p before to @p now. Of a map, each entry counts alone. An invalid
/// value is an entry that is not there. The change of the user wins, and one that the user adds or removes is all of
/// the user.
[[nodiscard]] QVariant withChangesOfOthers(const QVariant& before, const QVariant& mine, const QVariant& now)
{
    if (mine == before) {
        return now;
    }
    const auto isMap = [](const QVariant& value) {
        return value.typeId() == QMetaType::QVariantMap;
    };
    if (now == before || !isMap(before) || !isMap(mine) || !isMap(now)) {
        return mine;
    }
    const QVariantMap old = before.toMap();
    const QVariantMap own = mine.toMap();
    QVariantMap entries = now.toMap();
    QStringList names = old.keys() + own.keys();
    names.removeDuplicates();
    for (const QString& name : std::as_const(names)) {
        if (const QVariant entry = withChangesOfOthers(old.value(name), own.value(name), entries.value(name));
            entry.isValid()) {
            entries.insert(name, entry);
        } else {
            entries.remove(name);
        }
    }
    return entries;
}

} // namespace

AfterglowSettings::AfterglowSettings(PhosphorConfig::JsonBackend& file, PhosphorConfig::Schema schema, QObject* parent)
    : ConfigValueSource(parent)
    , m_file(file)
    , m_store(&file, std::move(schema))
    , m_watcher(file.filePath())
{
    m_notice.setSeverity(PhosphorControl::Notice::Severity::Error);
    for (const Key& key : keys()) {
        // Until the first good read, as in Afterglow: a file that cannot be read may turn them off.
        const bool isOff = SettingRules::failsClosed(key.first) && key.second == kSwitch;
        m_used.insert(key, isOff ? QVariant(false) : keyDef(key.first, key.second)->defaultValue);
        m_onDefault.insert(key);
        m_shown.insert(key, shown(key));
    }
    connect(&m_watcher, &SettingsFileWatcher::settingsRead, this, &AfterglowSettings::reload);
    connect(&m_watcher, &SettingsFileWatcher::mistakeFound, this, &AfterglowSettings::tellMistake);
    connect(&m_watcher, &SettingsFileWatcher::fileRemoved, this, [this] {
        // A link without a target is a file that cannot be read.
        if (!reload()) {
            tell(faultyFileMessage());
        }
    });
    if (!reload()) {
        // It can be a save that is not complete. The watcher waits for the rest before it tells the mistake.
        m_watcher.recheck();
    }
}

AfterglowSettings::~AfterglowSettings() = default;

PhosphorControl::Notice* AfterglowSettings::notice()
{
    return &m_notice;
}

ConfigKeyList AfterglowSettings::keys() const
{
    ConfigKeyList keys;
    const auto& groups = m_store.schema().groups;
    for (auto group = groups.cbegin(); group != groups.cend(); ++group) {
        for (const KeyDef& def : group.value()) {
            keys.append({group.key(), def.key});
        }
    }
    return keys;
}

const KeyDef* AfterglowSettings::keyDef(const QString& group, const QString& key) const
{
    return m_store.schema().findKey(group, key);
}

QVariant AfterglowSettings::value(const QString& group, const QString& key) const
{
    return m_edits.value({group, key}, m_used.value({group, key}));
}

bool AfterglowSettings::isModified(const QString& group, const QString& key) const
{
    return m_edits.contains({group, key});
}

bool AfterglowSettings::isCustomized(const QString& group, const QString& key) const
{
    const KeyDef* const def = keyDef(group, key);
    if (!def) {
        return false;
    }
    const bool isDefault = value(group, key) == def->defaultValue;
    return !isDefault || (m_givenDefaults.contains({group, key}) && !m_edits.contains({group, key}));
}

AfterglowSettings::Shown AfterglowSettings::shown(const Key& key) const
{
    const auto& [group, name] = key;
    return {value(group, name), isModified(group, name), isCustomized(group, name)};
}

bool AfterglowSettings::takes(const QString& group, const QString& key, const QVariant& value) const
{
    const KeyDef* const def = keyDef(group, key);
    return def && valueFor(group, *def, value).isValid();
}

bool AfterglowSettings::stage(const Key& key, const QVariant& value)
{
    const KeyDef* const def = keyDef(key.first, key.second);
    const QVariant typed = def ? valueFor(key.first, *def, value) : QVariant();
    if (!typed.isValid()) {
        return false;
    }
    if (m_isFileRead && typed == m_used.value(key) && !m_wrong.contains(key)) {
        m_edits.remove(key);
    } else {
        m_edits.insert(key, typed);
    }
    return true;
}

void AfterglowSettings::setValue(const QString& group, const QString& key, const QVariant& value)
{
    if (stage({group, key}, value)) {
        announce();
    }
}

void AfterglowSettings::discard(const ConfigKeyList& keys)
{
    for (const Key& key : keys) {
        m_edits.remove(key);
    }
    announce();
}

void AfterglowSettings::reset(const ConfigKeyList& keys)
{
    for (const Key& key : keys) {
        const KeyDef* const def = keyDef(key.first, key.second);
        if (!def) {
            continue;
        }
        if (m_givenDefaults.contains(key)) {
            // The store removes a default from the file.
            m_edits.insert(key, def->defaultValue);
        } else {
            (void)stage(key, def->defaultValue);
        }
    }
    announce();
}

void AfterglowSettings::announce()
{
    // First all of them, so that a listener that reads another key gets its new state.
    ConfigKeyList changed;
    for (auto it = m_shown.begin(); it != m_shown.end(); ++it) {
        if (const Shown now = shown(it.key()); now != it.value()) {
            it.value() = now;
            changed.append(it.key());
        }
    }
    for (const auto& [group, key] : std::as_const(changed)) {
        Q_EMIT valueChanged(group, key);
    }
}

bool AfterglowSettings::reload()
{
    if (!m_file.reload().isEmpty() || m_file.loadFailed() || m_file.blankFile()) {
        m_isFileRead = false;
        return false;
    }
    m_isFileRead = true;
    takeDocument();
    return true;
}

void AfterglowSettings::takeDocument()
{
    const QJsonObject root = m_file.jsonRootSnapshot();
    const QHash<Key, QVariant> before = m_used;
    m_wrong.clear();
    m_keptMistakes.clear();
    m_defaultMistakes.clear();
    m_switchMistakes.clear();
    m_fileFallback = SettingsFallback::Current;
    const auto& groups = m_store.schema().groups;
    for (auto group = groups.cbegin(); group != groups.cend(); ++group) {
        const QString& name = group.key();
        const QJsonValue raw = root.value(name);
        const bool isWrongGroup = !raw.isUndefined() && !raw.isObject();
        const bool isOff = SettingRules::failsClosed(name);
        if (isWrongGroup) {
            const QString reason = SettingRules::wrongGroupReason(name);
            const bool isKept = std::ranges::any_of(group.value(), [&](const KeyDef& def) {
                return !m_onDefault.contains({name, def.key});
            });
            if (isOff) {
                m_switchMistakes.append(SettingRules::switchedOff(reason));
            } else {
                (isKept ? m_keptMistakes : m_defaultMistakes).append(reason);
            }
        }
        const QJsonObject values = raw.toObject();
        for (const KeyDef& def : group.value()) {
            const Key key{name, def.key};
            const QJsonValue text = values.value(def.key);
            const QString reason = text.isUndefined() ? QString() : SettingRules::wrongValueReason(name, def, text);
            if (reason.isEmpty() && !isWrongGroup) {
                m_used.insert(key, m_store.readVariant(name, def.key));
                m_onDefault.remove(key);
                if (!text.isUndefined() && countsAsGiven(name, def) && m_used.value(key) == def.defaultValue) {
                    m_givenDefaults.insert(key);
                } else {
                    m_givenDefaults.remove(key);
                }
                continue;
            }
            // The last good value stays, and also whether the file gave it.
            m_wrong.insert(key);
            const bool isSwitch = isOff && def.key == kSwitch;
            if (isSwitch) {
                m_used.insert(key, false);
            }
            if (!reason.isEmpty()) {
                if (isSwitch) {
                    m_switchMistakes.append(SettingRules::switchedOff(reason));
                } else {
                    (m_onDefault.contains(key) ? m_defaultMistakes : m_keptMistakes).append(reason);
                }
            }
        }
    }
    // A change of one entry of a map, such as one package, keeps what others changed in the rest of it. The value of an
    // edit can also be the one from before, and then it is there to replace a wrong one.
    for (auto edit = m_edits.begin(); edit != m_edits.end(); ++edit) {
        const QVariant old = before.value(edit.key());
        if (old.typeId() == QMetaType::QVariantMap && edit.value() != old) {
            edit.value() = withChangesOfOthers(old, edit.value(), m_used.value(edit.key()));
        }
    }
    m_edits.removeIf([this](const auto& edit) {
        return !m_wrong.contains(edit.key()) && !m_givenDefaults.contains(edit.key())
            && m_used.value(edit.key()) == edit.value();
    });
    tellWrongValues();
    announce();
    if (m_used != before) {
        Q_EMIT baselineChanged();
    }
}

void AfterglowSettings::tellMistake(const PhosphorFsLoader::SettingsFileMistake& mistake)
{
    m_isFileRead = false;
    tell(PhosphorFsLoader::settingsFileMessage(m_file.filePath(), mistake, m_fileFallback));
}

void AfterglowSettings::tellWrongValues()
{
    QStringList messages;
    const auto add = [&](const QStringList& reasons, SettingsFallback fallback) {
        if (!reasons.isEmpty()) {
            messages.append(PhosphorFsLoader::settingsFileMessage(m_file.filePath(), reasons, fallback));
        }
    };
    add(m_keptMistakes, SettingsFallback::Current);
    add(m_defaultMistakes, SettingsFallback::Defaults);
    // They have a text of their own, because no value from before stands in for them.
    for (const QString& reason : std::as_const(m_switchMistakes)) {
        messages.append(messageFor(reason));
    }
    tell(messages.join(QLatin1Char('\n')));
}

QString AfterglowSettings::messageFor(const QString& reason) const
{
    return QFileInfo(m_file.filePath()).fileName() + QStringLiteral(": ") + reason + QLatin1Char('.');
}

void AfterglowSettings::tell(const QString& message)
{
    // The text decides if the notice shows, so it comes last.
    m_notice.setDetail(message);
    m_notice.setText(message.isEmpty() ? QString() : PhosphorFsLoader::settingsFileMessageTitle());
}

QString AfterglowSettings::faultyFileMessage() const
{
    const auto content = PhosphorFsLoader::readSettingsFile(m_file.filePath());
    return content ? QString()
                   : PhosphorFsLoader::settingsFileMessage(m_file.filePath(), content.error(), m_fileFallback);
}

bool AfterglowSettings::commit()
{
    return save().has_value();
}

std::expected<void, QString> AfterglowSettings::save()
{
    if (m_edits.isEmpty()) {
        return {};
    }
    const auto failed = [](const QString& reason = {}) {
        return std::unexpected(
            reason.isEmpty() ? QCoreApplication::translate("afterglow", "Could not save Afterglow configuration file.")
                             : reason);
    };
    if (const auto made = ensureSettingsFile(m_file.filePath()); !made) {
        qCWarning(lcAfterglowControlModule).noquote() << made.error();
        return failed();
    }
    // Start from the file as it is now: edits of others stay.
    if (!reload()) {
        return failed(faultyFileMessage());
    }
    const QJsonObject before = m_file.jsonRootSnapshot();
    const QHash<Key, QVariant> edits = m_edits;
    for (auto edit = edits.cbegin(); edit != edits.cend(); ++edit) {
        const QJsonValue group = before.value(edit.key().first);
        if (!group.isUndefined() && !group.isObject()) {
            // An object in its place would turn on a switch that is off because of the mistake.
            return failed(messageFor(SettingRules::wrongGroupReason(edit.key().first)));
        }
    }
    for (auto edit = edits.cbegin(); edit != edits.cend(); ++edit) {
        const auto& [group, key] = edit.key();
        if (m_wrong.contains(edit.key())) {
            // The store writes nothing when it reads the same value from the file, and it reads 12.7 as 12.
            m_store.reset(group, key);
        }
        m_store.write(group, key, edit.value());
    }
    if (!m_file.commit()) {
        m_file.replaceRoot(before);
        m_file.clearDirty();
        return failed();
    }
    takeDocument();
    return {};
}

} // namespace Afterglow::ControlModule
