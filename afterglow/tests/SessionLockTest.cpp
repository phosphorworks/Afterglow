// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The lock state of the session, from a logind that this test plays on the
// private bus of dbus-run-session (CMakeLists.txt).

#include "app/SessionLock.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QElapsedTimer>

#include <gtest/gtest.h>

#include <functional>

using namespace Afterglow;

namespace {

const QString Service = QStringLiteral("org.freedesktop.login1");
const QString Root = QStringLiteral("/org/freedesktop/login1");
const QString SessionPath = QStringLiteral("/org/freedesktop/login1/session/_37");

class FakeLogind : public QDBusVirtualObject
{
public:
    bool isLocked = false;
    bool hasHint = true;
    int reads = 0; ///< of LockedHint

    QString introspect(const QString&) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        const auto answer = [&](const QVariant& value) {
            return connection.send(message.createReply(value));
        };
        if (message.member() == QLatin1String("GetSession") && message.arguments().value(0) == QStringLiteral("7"))
            return answer(QVariant::fromValue(QDBusObjectPath(SessionPath)));
        const QString property = message.arguments().value(1).toString();
        if (property == QLatin1String("Id") && message.path() == Root + QStringLiteral("/session/auto"))
            return answer(QVariant::fromValue(QDBusVariant(QStringLiteral("7"))));
        if (property == QLatin1String("LockedHint") && message.path() == SessionPath) {
            ++reads;
            if (!hasHint)
                return connection.send(
                    message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"), {}));
            return answer(QVariant::fromValue(QDBusVariant(isLocked)));
        }
        return connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.Failed"), {}));
    }
};

bool waitFor(const std::function<bool()>& done, int ms = 5000)
{
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

class SessionLockTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS"))
            GTEST_SKIP() << "no private session bus (run under dbus-run-session)";
        bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-logind"));
        ASSERT_TRUE(bus.isConnected());
    }
    void TearDown() override
    {
        bus.unregisterObject(Root, QDBusConnection::UnregisterTree);
        bus.unregisterService(Service);
        QDBusConnection::disconnectFromBus(QStringLiteral("fake-logind"));
    }
    void serve()
    {
        ASSERT_TRUE(bus.registerVirtualObject(Root, &logind, QDBusConnection::SubPath));
        ASSERT_TRUE(bus.registerService(Service));
    }
    void change(bool locked, const QString& interface = QStringLiteral("org.freedesktop.login1.Session"))
    {
        logind.isLocked = locked;
        QDBusMessage changed = QDBusMessage::createSignal(
            SessionPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        changed << interface << QVariantMap{{QStringLiteral("LockedHint"), locked}} << QStringList();
        bus.send(changed);
    }

    QDBusConnection bus{QString()};
    FakeLogind logind;
};

TEST_F(SessionLockTest, FollowsTheHintOfTheSession)
{
    logind.isLocked = true;
    serve();
    SessionLockWatch watch(QDBusConnection::sessionBus());
    QList<bool> states;
    QObject::connect(&watch, &SessionLockWatch::lockedChanged, &watch, [&states](bool locked) {
        states << locked;
    });
    int known = 0;
    QObject::connect(&watch, &SessionLockWatch::known, &watch, [&watch, &known] {
        ++known;
        EXPECT_TRUE(watch.isLocked());
    });
    EXPECT_FALSE(watch.isLocked());
    watch.start();
    ASSERT_TRUE(waitFor([&watch] {
        return watch.isLocked();
    }));
    change(false);
    ASSERT_TRUE(waitFor([&watch] {
        return !watch.isLocked();
    }));
    change(true);
    ASSERT_TRUE(waitFor([&watch] {
        return watch.isLocked();
    }));
    EXPECT_EQ(states, (QList<bool>{true, false, true}));
    EXPECT_EQ(known, 1);
}

TEST_F(SessionLockTest, AnOpenSessionIsKnownToo)
{
    serve();
    SessionLockWatch watch(QDBusConnection::sessionBus());
    bool known = false;
    QObject::connect(&watch, &SessionLockWatch::known, &watch, [&known] {
        known = true;
    });
    watch.start();
    EXPECT_TRUE(waitFor([&known] {
        return known;
    }));
    EXPECT_FALSE(watch.isLocked());
    // The answer of logind, not an error.
    EXPECT_EQ(logind.reads, 1);
}

TEST_F(SessionLockTest, ReadsOnlyForAChangeOfTheHint)
{
    serve();
    SessionLockWatch watch(QDBusConnection::sessionBus());
    watch.start();
    ASSERT_TRUE(waitFor([this] {
        return logind.reads == 1;
    }));
    change(true, QStringLiteral("org.freedesktop.login1.User"));
    EXPECT_FALSE(waitFor(
        [this] {
            return logind.reads > 1;
        },
        200));
    // logind can leave the value out.
    QDBusMessage changed = QDBusMessage::createSignal(SessionPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                      QStringLiteral("PropertiesChanged"));
    changed << QStringLiteral("org.freedesktop.login1.Session") << QVariantMap()
            << QStringList{QStringLiteral("LockedHint")};
    bus.send(changed);
    EXPECT_TRUE(waitFor([&watch] {
        return watch.isLocked();
    }));
}

// Without it, the messages could wait until the next lock.
TEST_F(SessionLockTest, ALogindThatStartsAgainIsReadAgain)
{
    logind.isLocked = true;
    serve();
    SessionLockWatch watch(QDBusConnection::sessionBus());
    watch.start();
    ASSERT_TRUE(waitFor([&watch] {
        return watch.isLocked();
    }));
    ASSERT_TRUE(bus.unregisterService(Service));
    logind.isLocked = false;
    ASSERT_TRUE(bus.registerService(Service));
    EXPECT_TRUE(waitFor([&watch] {
        return !watch.isLocked();
    }));
}

TEST_F(SessionLockTest, AHintThatCannotBeReadIsNoLock)
{
    logind.isLocked = true;
    serve();
    SessionLockWatch watch(QDBusConnection::sessionBus());
    watch.start();
    ASSERT_TRUE(waitFor([&watch] {
        return watch.isLocked();
    }));
    logind.hasHint = false;
    change(false);
    EXPECT_TRUE(waitFor([&watch] {
        return !watch.isLocked();
    }));
}

TEST_F(SessionLockTest, WithoutLogindTheSessionIsNotLocked)
{
    SessionLockWatch watch(QDBusConnection::sessionBus());
    bool known = false;
    QObject::connect(&watch, &SessionLockWatch::known, &watch, [&known] {
        known = true;
    });
    watch.start();
    EXPECT_TRUE(waitFor([&known] {
        return known;
    }));
    EXPECT_FALSE(watch.isLocked());
}

} // namespace
