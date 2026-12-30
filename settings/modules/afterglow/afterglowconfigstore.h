// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>

namespace PhosphorConfig {
class JsonBackend;
}

namespace Afterglow::ControlModule {

/// Shared reader and atomic writer for Afterglow's JSON configuration file
/// (`$XDG_CONFIG_HOME/phosphor-works/afterglow/config.json`, redirected by
/// ModuleHost in tests).
///
/// Uses PhosphorConfig::JsonBackend so malformed files are never clobbered,
/// concurrent edits to unrelated sections merge cleanly, and running Afterglow
/// windows reload automatically through their file watcher.
class AfterglowConfigStore final : public QObject
{
    Q_OBJECT

public:
    explicit AfterglowConfigStore(PhosphorConfig::JsonBackend* sharedBackend, QObject* parent = nullptr);
    explicit AfterglowConfigStore(QString configPath, QObject* parent = nullptr);
    ~AfterglowConfigStore() override;

    [[nodiscard]] static QString defaultConfigPath();
    [[nodiscard]] QString configPath() const;

    [[nodiscard]] bool readRoot(QJsonObject& outRoot, QString& errorOut) const;
    [[nodiscard]] bool readSectionObject(const QString& section, QJsonObject& outObj, QString& errorOut) const;

    /// Merges only keys whose values differ between @p shown and @p edited inside
    /// @p section so unrelated keys and concurrent edits stay intact.
    bool saveSectionDiff(const QString& section, const QJsonObject& shown, const QJsonObject& edited,
                         QString& errorOut);

Q_SIGNALS:
    void fileWritten(const QString& section);

private:
    std::unique_ptr<PhosphorConfig::JsonBackend> m_ownedBackend;
    PhosphorConfig::JsonBackend* m_backend = nullptr;
};

} // namespace Afterglow::ControlModule
