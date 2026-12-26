// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SessionLock.h"

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

#include <utility>

namespace Afterglow {

namespace {

const QString Service = QStringLiteral("org.freedesktop.login1");
const QString ManagerPath = QStringLiteral("/org/freedesktop/login1");
const QString Manager = QStringLiteral("org.freedesktop.login1.Manager");
const QString Session = QStringLiteral("org.freedesktop.login1.Session");
const QString Properties = QStringLiteral("org.freedesktop.DBus.Properties");
/// The session of the caller. For a program outside of a session, such as a user service, it is the graphical session
/// of the user. It sends no signals: they come from the path with the ID of the session.
const QString OwnSession = QStringLiteral("/org/freedesktop/login1/session/auto");
const QString LockedHint = QStringLiteral("LockedHint");

QDBusMessage getProperty(const QString& path, const QString& name)
{
    QDBusMessage get = QDBusMessage::createMethodCall(Service, path, Properties, QStringLiteral("Get"));
    get << Session << name;
    return get;
}

} // namespace

SessionLockWatch::SessionLockWatch(QDBusConnection bus, QObject* parent)
    : QObject(parent)
    , m_bus(std::move(bus))
{
}

void SessionLockWatch::start()
{
    if (!m_bus.isConnected()) {
        setKnown();
        return;
    }
    auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(getProperty(OwnSession, QStringLiteral("Id"))), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* done) {
        done->deleteLater();
        const QDBusPendingReply<QDBusVariant> id = *done;
        if (id.isError()) {
            setKnown();
            return;
        }
        QDBusMessage get = QDBusMessage::createMethodCall(Service, ManagerPath, Manager, QStringLiteral("GetSession"));
        get << id.value().variant().toString();
        auto* next = new QDBusPendingCallWatcher(m_bus.asyncCall(get), this);
        connect(next, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* answer) {
            answer->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> path = *answer;
            if (path.isError())
                setKnown();
            else
                follow(path.value().path());
        });
    });
}

void SessionLockWatch::follow(const QString& path)
{
    m_path = path;
    // The signal first, so that no change is lost between the two.
    m_bus.connect(Service, m_path, Properties, QStringLiteral("PropertiesChanged"), this,
                  SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
    // A logind that starts again can have another hint, and sends no signal for it.
    auto* owner = new QDBusServiceWatcher(Service, m_bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(owner, &QDBusServiceWatcher::serviceRegistered, this, &SessionLockWatch::readHint);
    readHint();
}

void SessionLockWatch::readHint()
{
    auto* watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(getProperty(m_path, LockedHint)), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* done) {
        done->deleteLater();
        const QDBusPendingReply<QDBusVariant> hint = *done;
        setLocked(!hint.isError() && hint.value().variant().toBool());
        setKnown();
    });
}

void SessionLockWatch::propertiesChanged(const QString& interface, const QVariantMap& changed,
                                         const QStringList& invalidated)
{
    if (interface != Session)
        return;
    // Read again, not taken from the signal: an answer to an earlier read that comes later would undo it.
    if (changed.contains(LockedHint) || invalidated.contains(LockedHint))
        readHint();
}

void SessionLockWatch::setKnown()
{
    if (!std::exchange(m_known, true))
        Q_EMIT known();
}

void SessionLockWatch::setLocked(bool locked)
{
    if (std::exchange(m_locked, locked) != locked)
        Q_EMIT lockedChanged(locked);
}

} // namespace Afterglow
