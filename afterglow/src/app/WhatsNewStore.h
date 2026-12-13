// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace Afterglow {

/// Loads and validates Afterglow's bundled release notes (whatsnew.json) and
/// tracks the last seen and last notified versions in XDG_STATE_HOME.
///
/// On a first install (no state file yet), the store seeds both versions to
/// the newest release so a fresh user does not get a misleading "Updated to"
/// toast. On an upgrade from an older recorded version, takeStartupToast()
/// returns the new version once for the non-modal startup toast, and
/// hasUnseen() stays true until markSeen() runs when the user opens the
/// release notes dialog.
class WhatsNewStore : public QObject
{
    Q_OBJECT

public:
    struct Note
    {
        QString kind;
        QString title;
        QStringList paragraphs;
    };

    struct Release
    {
        QString version;
        QString date;
        QList<Note> notes;
        QStringList highlights;
    };

    explicit WhatsNewStore(const QString& stateFilePath,
                           const QString& resourcePath = QStringLiteral(":/whatsnew.json"),
                           const QString& schemaPath = QStringLiteral(":/schemas/whatsnew.schema.json"),
                           const QString& appVersion = QString(), QObject* parent = nullptr);

    /// True when the bundled release notes could not be loaded or validated.
    bool failed() const
    {
        return m_failed;
    }

    /// Newest version in the clamped release list, or empty when none loaded.
    QString latestVersion() const;

    /// Last version the user opened in the release notes dialog.
    QString lastSeenVersion() const
    {
        return m_lastSeenVersion;
    }

    /// Last version for which the startup update toast was shown.
    QString lastNotifiedVersion() const
    {
        return m_lastNotifiedVersion;
    }

    /// True when the newest clamped release is newer than lastSeenVersion().
    bool hasUnseen() const;

    /// Releases formatted for Phosphor.Design.ReleaseNotes:
    /// [{ version, date, highlights, unseen }], newest first.
    QVariantList releases() const;

    /// Returns latestVersion() once when an unseen release has not yet shown
    /// its startup toast, persisting lastNotifiedVersion. Returns empty when
    /// no toast should show.
    QString takeStartupToast();

    /// Marks the newest release as both seen and notified, persisting state.
    void markSeen();

Q_SIGNALS:
    void unseenChanged();

private:
    void loadReleases(const QString& resourcePath, const QString& schemaPath, const QString& appVersion);
    void loadState();
    bool saveState() const;

    QString m_stateFilePath;
    QList<Release> m_releases;
    QString m_lastSeenVersion;
    QString m_lastNotifiedVersion;
    bool m_failed = false;
};

} // namespace Afterglow
