// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Afterglow {

/// Follows LockedHint of the logind session, which the desktop sets while
/// its session is locked. A system without logind, or a session that it does
/// not know, counts as not locked.
class SessionLockWatch : public QObject
{
    Q_OBJECT

public:
    /// The logind of @p bus: the system bus, or a test's own.
    explicit SessionLockWatch(QDBusConnection bus, QObject* parent = nullptr);

    /// Asks logind for the session. known() follows, also without an answer.
    void start();
    bool isLocked() const
    {
        return m_locked;
    }

Q_SIGNALS:
    /// isLocked() is what logind says. Emitted one time.
    void known();
    void lockedChanged(bool locked);

private Q_SLOTS:
    void propertiesChanged(const QString& interface, const QVariantMap& changed, const QStringList& invalidated);

private:
    void follow(const QString& path);
    void readHint();
    void setLocked(bool locked);
    void setKnown();

    QDBusConnection m_bus;
    QString m_path; ///< the object of the session, empty until logind gave it
    bool m_locked = false;
    bool m_known = false;
};

} // namespace Afterglow
