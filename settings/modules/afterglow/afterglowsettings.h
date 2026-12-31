// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorConfig/Store.h>
#include <PhosphorControl/ConfigValueSource.h>
#include <PhosphorControl/Notice.h>
#include <PhosphorFsLoader/SettingsFile.h>
#include <PhosphorFsLoader/SettingsFileWatcher.h>

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <expected>

namespace PhosphorConfig {
class JsonBackend;
}

namespace Afterglow::ControlModule {

/// The settings in config.json, for the pages, and the changes of the user that are not in the file yet.
///
/// The running Afterglow follows its file, so nothing else needs to know about a save. A mistake in the file shows as
/// one notice, and the last good values stay. Scripts.enabled and Control.enabled are off then, as in Afterglow.
class AfterglowSettings final : public PhosphorControl::ConfigValueSource
{
    Q_OBJECT

public:
    /// @p file is the document of config.json. It must outlive this object.
    AfterglowSettings(PhosphorConfig::JsonBackend& file, PhosphorConfig::Schema schema, QObject* parent = nullptr);
    ~AfterglowSettings() override;

    /// The message about a mistake in the file. It shows until the user corrects the file.
    [[nodiscard]] PhosphorControl::Notice* notice();
    /// Each setting of the schema.
    [[nodiscard]] PhosphorControl::ConfigKeyList keys() const;

    [[nodiscard]] const PhosphorConfig::KeyDef* keyDef(const QString& group, const QString& key) const override;
    [[nodiscard]] QVariant value(const QString& group, const QString& key) const override;
    /// Whether the file can hold @p value for the setting.
    [[nodiscard]] bool takes(const QString& group, const QString& key, const QVariant& value) const;
    /// A value that the file cannot hold changes nothing.
    void setValue(const QString& group, const QString& key, const QVariant& value) override;
    [[nodiscard]] bool isModified(const QString& group, const QString& key) const override;
    /// Whether the user gives the setting a value of its own. A color in the file counts also when it is the default
    /// one, because Afterglow then does not take the color of the desktop. A reset removes it from the file.
    [[nodiscard]] bool isCustomized(const QString& group, const QString& key) const;
    bool commit() override;
    void discard(const PhosphorControl::ConfigKeyList& keys) override;
    void reset(const PhosphorControl::ConfigKeyList& keys) override;

    /// Writes each change, those of all pages, because a settings app applies all pages together. So the running
    /// Afterglow reads the file one time. A failure writes nothing and keeps the changes. The error is a text for the
    /// user.
    [[nodiscard]] std::expected<void, QString> save();

private:
    using Key = PhosphorControl::ConfigKey;

    /// What the object told its listeners about a key.
    struct Shown
    {
        QVariant value;
        bool isModified = false;
        bool isCustomized = false;
        bool operator==(const Shown&) const = default;
    };

    /// Reads the file again. False when it cannot be read, and then nothing changes.
    bool reload();
    /// Takes the values of the document in memory.
    void takeDocument();
    [[nodiscard]] Shown shown(const Key& key) const;
    [[nodiscard]] bool stage(const Key& key, const QVariant& value);
    /// Tells each key that is not as before.
    void announce();
    void tellMistake(const PhosphorFsLoader::SettingsFileMistake& mistake);
    /// The message about the wrong values in the file. It is empty when there are none.
    void tellWrongValues();
    void tell(const QString& message);
    /// @p reason with the name of the file, as a text for the user.
    [[nodiscard]] QString messageFor(const QString& reason) const;
    /// Why the file cannot be read now, as a text for the user.
    [[nodiscard]] QString faultyFileMessage() const;

    PhosphorConfig::JsonBackend& m_file;
    PhosphorConfig::Store m_store;
    PhosphorFsLoader::SettingsFileWatcher m_watcher;
    PhosphorControl::Notice m_notice;
    /// The values in use: those of the file, and the last good one for a wrong value.
    QHash<Key, QVariant> m_used;
    /// The keys with a wrong value in the file. A change can put one to the value in use, so that the file is good
    /// again.
    QSet<Key> m_wrong;
    /// The keys of Colors that the file has with their default value. See isCustomized().
    QSet<Key> m_givenDefaults;
    /// The values in use are those of the file. Else a change to one of them is a change too: the file can have
    /// another.
    bool m_isFileRead = false;
    QHash<Key, QVariant> m_edits;
    QHash<Key, Shown> m_shown;
    /// The reasons for the wrong values that have a good one from before.
    QStringList m_keptMistakes;
    /// The same for those that have only the default.
    QStringList m_defaultMistakes;
    /// The same for the switches that are off because of them.
    QStringList m_switchMistakes;
    /// The keys that never had a good value in this process, so the default stands in for them.
    QSet<Key> m_onDefault;
    /// What stands in for a file that cannot be read: the defaults until the first read.
    PhosphorFsLoader::SettingsFallback m_fileFallback = PhosphorFsLoader::SettingsFallback::Defaults;
};

} // namespace Afterglow::ControlModule
