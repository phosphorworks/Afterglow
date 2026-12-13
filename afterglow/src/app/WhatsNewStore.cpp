// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "WhatsNewStore.h"

#include <PhosphorFsLoader/SchemaValidator.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QVariantMap>
#include <QVersionNumber>

#include <algorithm>

namespace Afterglow {

namespace {

Q_LOGGING_CATEGORY(lcWhatsNew, "afterglow.whatsnew", QtInfoMsg)

constexpr QFileDevice::Permissions OwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
constexpr QFileDevice::Permissions OwnerFolder = OwnerOnly | QFileDevice::ExeOwner;

QVersionNumber parseVersion(const QString& text)
{
    qsizetype suffix = 0;
    const QVersionNumber v = QVersionNumber::fromString(text, &suffix);
    return (v.isNull() || suffix != text.size()) ? QVersionNumber() : v;
}

bool isNewer(const QString& candidate, const QString& baseline)
{
    const QVersionNumber cand = parseVersion(candidate);
    if (cand.isNull())
        return false;
    if (baseline.isEmpty())
        return true;
    const QVersionNumber base = parseVersion(baseline);
    return base.isNull() || cand > base;
}

} // namespace

WhatsNewStore::WhatsNewStore(const QString& stateFilePath, const QString& resourcePath, const QString& schemaPath,
                             const QString& appVersion, QObject* parent)
    : QObject(parent)
    , m_stateFilePath(stateFilePath)
{
    loadReleases(resourcePath, schemaPath, appVersion);
    loadState();
}

void WhatsNewStore::loadReleases(const QString& resourcePath, const QString& schemaPath, const QString& appVersion)
{
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcWhatsNew) << "release notes missing at" << resourcePath;
        m_failed = true;
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        qCWarning(lcWhatsNew) << "release notes are not valid JSON at offset" << parseError.offset << ":"
                              << parseError.errorString();
        m_failed = true;
        return;
    }

    const auto validator = PhosphorFsLoader::SchemaValidator::fromResource(schemaPath, lcWhatsNew());
    if (const auto errors = validator.validate(doc.object())) {
        qCWarning(lcWhatsNew) << "release notes failed schema validation";
        PhosphorFsLoader::logSchemaErrors(lcWhatsNew(), *errors);
        m_failed = true;
        return;
    }

    const QVersionNumber cap = parseVersion(appVersion);
    const QJsonArray releasesArray = doc.object().value(QLatin1String("releases")).toArray();
    for (const QJsonValue& value : releasesArray) {
        const QJsonObject obj = value.toObject();
        const QString version = obj.value(QLatin1String("version")).toString();
        const QVersionNumber parsed = parseVersion(version);
        if (parsed.isNull())
            continue;
        if (!cap.isNull() && parsed > cap)
            continue;

        Release release;
        release.version = version;
        release.date = obj.value(QLatin1String("date")).toString();
        const QJsonArray notesArray = obj.value(QLatin1String("notes")).toArray();
        QList<Note> announcements;
        QList<Note> plainNotes;
        for (const QJsonValue& n : notesArray) {
            const QJsonObject noteObj = n.toObject();
            Note note;
            note.kind = noteObj.value(QLatin1String("kind")).toString();
            note.title = noteObj.value(QLatin1String("title")).toString();
            const QJsonArray paragraphs = noteObj.value(QLatin1String("paragraphs")).toArray();
            for (const QJsonValue& p : paragraphs) {
                const QString text = p.toString();
                if (!text.isEmpty())
                    note.paragraphs.append(text);
            }
            if (note.paragraphs.isEmpty() && note.title.isEmpty())
                continue;
            if (note.kind == QLatin1String("announcement"))
                announcements.append(std::move(note));
            else
                plainNotes.append(std::move(note));
        }
        release.notes = std::move(announcements);
        release.notes.append(std::move(plainNotes));
        const QJsonArray highlights = obj.value(QLatin1String("highlights")).toArray();
        for (const QJsonValue& h : highlights) {
            const QString text = h.toString();
            if (!text.isEmpty())
                release.highlights.append(text);
        }
        m_releases.append(std::move(release));
    }

    std::stable_sort(m_releases.begin(), m_releases.end(), [](const Release& a, const Release& b) {
        return parseVersion(a.version) > parseVersion(b.version);
    });
}

void WhatsNewStore::loadState()
{
    if (m_stateFilePath.isEmpty())
        return;

    QFile file(m_stateFilePath);
    if (!file.exists()) {
        // Brand-new install: record the current release silently so the user
        // does not see an "Updated to" toast before any update happens.
        const QString latest = latestVersion();
        if (!latest.isEmpty()) {
            m_lastSeenVersion = latest;
            m_lastNotifiedVersion = latest;
            saveState();
        }
        return;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcWhatsNew) << "could not read" << m_stateFilePath << ":" << file.errorString();
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        qCWarning(lcWhatsNew) << "ignoring unreadable state file" << m_stateFilePath;
        return;
    }
    const QJsonObject obj = doc.object();
    m_lastSeenVersion = obj.value(QLatin1String("lastSeenVersion")).toString();
    m_lastNotifiedVersion = obj.value(QLatin1String("lastNotifiedVersion")).toString();
}

bool WhatsNewStore::saveState() const
{
    if (m_stateFilePath.isEmpty())
        return false;

    const QFileInfo info(m_stateFilePath);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QFile::setPermissions(info.absolutePath(), OwnerFolder);

    QJsonObject obj;
    if (!m_lastSeenVersion.isEmpty())
        obj.insert(QStringLiteral("lastSeenVersion"), m_lastSeenVersion);
    if (!m_lastNotifiedVersion.isEmpty())
        obj.insert(QStringLiteral("lastNotifiedVersion"), m_lastNotifiedVersion);

    QSaveFile out(m_stateFilePath);
    if (!out.open(QIODevice::WriteOnly)) {
        qCWarning(lcWhatsNew) << "could not write" << m_stateFilePath << ":" << out.errorString();
        return false;
    }
    out.setPermissions(OwnerOnly);
    out.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    out.write("\n");
    if (!out.commit()) {
        qCWarning(lcWhatsNew) << "could not commit" << m_stateFilePath << ":" << out.errorString();
        return false;
    }
    QFile::setPermissions(m_stateFilePath, OwnerOnly);
    return true;
}

QString WhatsNewStore::latestVersion() const
{
    return m_releases.isEmpty() ? QString() : m_releases.first().version;
}

bool WhatsNewStore::hasUnseen() const
{
    const QString latest = latestVersion();
    return !latest.isEmpty() && isNewer(latest, m_lastSeenVersion);
}

QVariantList WhatsNewStore::releases() const
{
    QVariantList list;
    list.reserve(m_releases.size());
    for (const Release& release : m_releases) {
        QVariantMap entry;
        entry.insert(QStringLiteral("version"), release.version);
        entry.insert(QStringLiteral("date"), release.date);
        if (!release.notes.isEmpty()) {
            QVariantList notesList;
            notesList.reserve(release.notes.size());
            for (const Note& note : release.notes) {
                QVariantMap noteMap;
                noteMap.insert(QStringLiteral("kind"), note.kind);
                if (!note.title.isEmpty())
                    noteMap.insert(QStringLiteral("title"), note.title);
                noteMap.insert(QStringLiteral("paragraphs"), note.paragraphs);
                notesList.append(noteMap);
            }
            entry.insert(QStringLiteral("notes"), notesList);
        }
        entry.insert(QStringLiteral("highlights"), release.highlights);
        entry.insert(QStringLiteral("unseen"), isNewer(release.version, m_lastSeenVersion));
        list.append(entry);
    }
    return list;
}

QString WhatsNewStore::takeStartupToast()
{
    if (!hasUnseen())
        return {};
    const QString latest = latestVersion();
    if (!isNewer(latest, m_lastNotifiedVersion))
        return {};
    m_lastNotifiedVersion = latest;
    saveState();
    return latest;
}

void WhatsNewStore::markSeen()
{
    const QString latest = latestVersion();
    if (latest.isEmpty())
        return;
    const bool wasUnseen = hasUnseen();
    if (m_lastSeenVersion == latest && m_lastNotifiedVersion == latest)
        return;
    m_lastSeenVersion = latest;
    m_lastNotifiedVersion = latest;
    saveState();
    if (wasUnseen)
        Q_EMIT unseenChanged();
}

} // namespace Afterglow
