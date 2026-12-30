// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowconfigstore.h"
#include "afterglowmodulelogging.h"

#include "config/SettingsFile.h"

#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QCoreApplication>
#include <QDir>

#include <utility>

namespace Afterglow::ControlModule {

AfterglowConfigStore::AfterglowConfigStore(PhosphorConfig::JsonBackend* sharedBackend, QObject* parent)
    : QObject(parent)
    , m_backend(sharedBackend)
{
}

AfterglowConfigStore::AfterglowConfigStore(QString configPath, QObject* parent)
    : QObject(parent)
    , m_ownedBackend(std::make_unique<PhosphorConfig::JsonBackend>(configPath.isEmpty() ? defaultConfigPath()
                                                                                        : std::move(configPath)))
    , m_backend(m_ownedBackend.get())
{
}

AfterglowConfigStore::~AfterglowConfigStore() = default;

QString AfterglowConfigStore::defaultConfigPath()
{
    const QString configDir = PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME));
    return QDir(configDir).filePath(QStringLiteral("config.json"));
}

QString AfterglowConfigStore::configPath() const
{
    return m_backend ? m_backend->filePath() : QString();
}

bool AfterglowConfigStore::readRoot(QJsonObject& outRoot, QString& errorOut) const
{
    errorOut.clear();
    if (!m_backend) {
        errorOut = QCoreApplication::translate("afterglow", "Configuration backend is unavailable.");
        return false;
    }
    QString reloadErr = m_backend->reload();
    if (reloadErr.isEmpty() && m_backend->loadFailed() && m_backend->blankFile()) {
        reloadErr = QCoreApplication::translate("afterglow", "%1 is empty").arg(m_backend->filePath());
    }
    if (!reloadErr.isEmpty() || m_backend->loadFailed()) {
        errorOut = reloadErr.isEmpty()
            ? QCoreApplication::translate("afterglow", "Could not read Afterglow configuration file.")
            : QCoreApplication::translate("afterglow", "Could not read Afterglow configuration file: %1")
                  .arg(reloadErr);
        return false;
    }
    outRoot = m_backend->jsonRootSnapshot();
    return true;
}

bool AfterglowConfigStore::readSectionObject(const QString& section, QJsonObject& outObj, QString& errorOut) const
{
    QJsonObject root;
    if (!readRoot(root, errorOut)) {
        return false;
    }
    outObj = root.value(section).toObject();
    return true;
}

bool AfterglowConfigStore::saveSectionDiff(const QString& section, const QJsonObject& shown, const QJsonObject& edited,
                                           QString& errorOut)
{
    // A save keeps the permissions of the file, and the file can come to hold a password. So it starts private.
    if (m_backend) {
        if (const auto made = ensureSettingsFile(m_backend->filePath()); !made) {
            qCWarning(lcAfterglowControlModule).noquote() << made.error();
        }
    }
    QJsonObject diskRoot;
    if (!readRoot(diskRoot, errorOut)) {
        return false;
    }
    QJsonObject root = diskRoot;
    QJsonObject current = root.value(section).toObject();
    for (auto it = edited.constBegin(); it != edited.constEnd(); ++it) {
        if (shown.value(it.key()) != it.value()) {
            current.insert(it.key(), it.value());
        }
    }
    for (auto it = shown.constBegin(); it != shown.constEnd(); ++it) {
        if (!edited.contains(it.key())) {
            current.remove(it.key());
        }
    }
    if (current.isEmpty()) {
        root.remove(section);
    } else {
        root.insert(section, current);
    }
    m_backend->replaceRoot(root);
    if (!m_backend->commit()) {
        m_backend->replaceRoot(diskRoot);
        m_backend->clearDirty();
        errorOut = QCoreApplication::translate("afterglow", "Could not save Afterglow configuration file.");
        return false;
    }
    Q_EMIT fileWritten(section);
    return true;
}

} // namespace Afterglow::ControlModule
