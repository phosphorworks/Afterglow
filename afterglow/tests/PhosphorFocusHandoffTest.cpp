// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SplitTree.h"
#include "desktop/PhosphorFocusHandoff.h"

#include <PhosphorIpc/IpcRouter.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <utility>

namespace Afterglow {
namespace {

class MockWindowsTarget final : public QObject
{
    Q_OBJECT

public:
    explicit MockWindowsTarget(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    Q_INVOKABLE QVariant focusDirection(const QString& direction)
    {
        directions.append(direction);
        if (answersWithObject) {
            return QVariantMap{{QStringLiteral("changed"), allowMove}};
        }
        return allowMove;
    }

    QStringList directions;
    bool allowMove = true;
    /// The answer of a new Phosphor. An older one gives only the bool.
    bool answersWithObject = true;
};

struct ScopedPhosphorSocketEnv
{
    ScopedPhosphorSocketEnv()
        : hadPrev(qEnvironmentVariableIsSet("PHOSPHOR_SOCKET"))
        , prev(qgetenv("PHOSPHOR_SOCKET"))
    {
    }

    ~ScopedPhosphorSocketEnv()
    {
        if (hadPrev) {
            qputenv("PHOSPHOR_SOCKET", prev);
        } else {
            qunsetenv("PHOSPHOR_SOCKET");
        }
    }

    bool hadPrev = false;
    QByteArray prev;
};

bool pumpUntil(const std::function<bool()>& pred, int timeoutMs = 2000)
{
    QElapsedTimer timer;
    timer.start();
    while (!pred() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return pred();
}

TEST(PhosphorFocusHandoff, RejectsEmptyRelativeMissingAndNonSocketPaths)
{
    PhosphorFocusHandoff handoff;
    handoff.setSocketPathOverride(QString());
    EXPECT_TRUE(handoff.effectiveSocketPath().isEmpty());
    EXPECT_FALSE(handoff.handoff(SplitTree::Neighbor::Left));

    handoff.setSocketPathOverride(QStringLiteral("relative/phosphor.sock"));
    EXPECT_TRUE(handoff.effectiveSocketPath().isEmpty());
    EXPECT_FALSE(handoff.handoff(SplitTree::Neighbor::Right));

    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    handoff.setSocketPathOverride(dir.filePath(QStringLiteral("missing.sock")));
    EXPECT_FALSE(handoff.handoff(SplitTree::Neighbor::Up));

    // Existing non-socket regular file fails synchronously and must return false.
    const QString stalePath = dir.filePath(QStringLiteral("not-a-socket.sock"));
    {
        QFile f(stalePath);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("stale");
    }
    handoff.setSocketPathOverride(stalePath);
    EXPECT_FALSE(handoff.handoff(SplitTree::Neighbor::Down));
}

TEST(PhosphorFocusHandoff, ReadsEnvironmentVariableWhenOverrideCleared)
{
    ScopedPhosphorSocketEnv envGuard;
    qunsetenv("PHOSPHOR_SOCKET");

    PhosphorFocusHandoff handoff;
    EXPECT_TRUE(handoff.effectiveSocketPath().isEmpty());
    EXPECT_FALSE(handoff.handoff(SplitTree::Neighbor::Left));

    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString sockPath = dir.filePath(QStringLiteral("env-phosphor.sock"));

    PhosphorIpc::IpcRouter router;
    MockWindowsTarget windows;
    ASSERT_TRUE(router.registerTarget(QStringLiteral("windows"), &windows));
    ASSERT_TRUE(router.start(sockPath));

    const QString padded = QStringLiteral("  ") + sockPath + QStringLiteral(" \n");
    qputenv("PHOSPHOR_SOCKET", padded.toUtf8());
    EXPECT_EQ(handoff.effectiveSocketPath(), sockPath);

    // Override takes precedence, and clearing override falls back to PHOSPHOR_SOCKET.
    handoff.setSocketPathOverride(QString());
    EXPECT_TRUE(handoff.effectiveSocketPath().isEmpty());
    handoff.setSocketPathOverride(std::nullopt);
    EXPECT_EQ(handoff.effectiveSocketPath(), sockPath);

    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Right));
    ASSERT_TRUE(pumpUntil([&]() {
        return windows.directions.size() == 1;
    }));
    EXPECT_EQ(windows.directions.first(), QStringLiteral("right"));

    router.stop();
}

TEST(PhosphorFocusHandoff, SendsAllFourDirectionsAndReportsBoundaryAndErrors)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString sockPath = dir.filePath(QStringLiteral("phosphor.sock"));

    PhosphorIpc::IpcRouter router;
    MockWindowsTarget windows;
    ASSERT_TRUE(router.registerTarget(QStringLiteral("windows"), &windows));
    ASSERT_TRUE(router.start(sockPath));

    PhosphorFocusHandoff handoff;
    handoff.setSocketPathOverride(sockPath);

    QList<std::pair<SplitTree::Neighbor, bool>> results;
    QObject::connect(&handoff, &PhosphorFocusHandoff::handoffCompleted, &handoff,
                     [&results](SplitTree::Neighbor dir, bool moved) {
                         results.append({dir, moved});
                     });

    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Left));
    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Right));
    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Up));
    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Down));

    ASSERT_TRUE(pumpUntil([&]() {
        return results.size() == 4;
    }));
    ASSERT_EQ(
        windows.directions,
        (QStringList{QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("up"), QStringLiteral("down")}));
    const QList<SplitTree::Neighbor> expectedDirs{SplitTree::Neighbor::Left, SplitTree::Neighbor::Right,
                                                  SplitTree::Neighbor::Up, SplitTree::Neighbor::Down};
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(results[i].first, expectedDirs[i]);
        EXPECT_TRUE(results[i].second);
    }

    windows.answersWithObject = false;
    for (const bool moves : {true, false}) {
        windows.allowMove = moves;
        results.clear();
        EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Right));
        ASSERT_TRUE(pumpUntil([&]() {
            return results.size() == 1;
        }));
        EXPECT_EQ(results.first().second, moves);
    }
    windows.answersWithObject = true;
    results.resize(4);

    // Compositor boundary (changed is false) completes with moved == false.
    windows.allowMove = false;
    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Right));
    ASSERT_TRUE(pumpUntil([&]() {
        return results.size() == 5;
    }));
    EXPECT_EQ(results.last().first, SplitTree::Neighbor::Right);
    EXPECT_FALSE(results.last().second);

    // Explicit close() disconnects, and a subsequent handoff reconnects cleanly.
    handoff.close();
    EXPECT_FALSE(handoff.isConnected());
    windows.allowMove = true;
    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Left));
    ASSERT_TRUE(pumpUntil([&]() {
        return results.size() == 6;
    }));
    EXPECT_EQ(results.last().first, SplitTree::Neighbor::Left);
    EXPECT_TRUE(results.last().second);

    // Switching to a second router without a `windows` target emits moved == false on error reply.
    const QString sock2 = dir.filePath(QStringLiteral("phosphor-no-target.sock"));
    PhosphorIpc::IpcRouter router2;
    ASSERT_TRUE(router2.start(sock2));
    handoff.setSocketPathOverride(sock2);
    EXPECT_TRUE(handoff.handoff(SplitTree::Neighbor::Up));
    ASSERT_TRUE(pumpUntil([&]() {
        return results.size() == 7;
    }));
    EXPECT_EQ(results.last().first, SplitTree::Neighbor::Up);
    EXPECT_FALSE(results.last().second);

    router2.stop();
    router.stop();
}

TEST(PhosphorFocusHandoff, SplitTreeInternalMoveDoesNotHandoffEdgeMoveDoes)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString sockPath = dir.filePath(QStringLiteral("phosphor-edge.sock"));

    PhosphorIpc::IpcRouter router;
    MockWindowsTarget windows;
    ASSERT_TRUE(router.registerTarget(QStringLiteral("windows"), &windows));
    ASSERT_TRUE(router.start(sockPath));

    // Two panes side by side: p1 on left, p2 on right. SplitTree treats Pane* as opaque tokens.
    int tag1 = 1;
    int tag2 = 2;
    auto* const p1 = reinterpret_cast<Pane*>(&tag1);
    auto* const p2 = reinterpret_cast<Pane*>(&tag2);
    SplitTree tree(p1);
    tree.split(p1, p2, SplitTree::Direction::Right);
    tree.layout(QRect(0, 0, 1000, 600), 0);

    PhosphorFocusHandoff handoff;
    handoff.setSocketPathOverride(sockPath);

    Pane* focusedPane = p1;
    auto focusMove = [&](SplitTree::Neighbor side) {
        if (Pane* const n = tree.neighbor(focusedPane, side)) {
            focusedPane = n;
            return true;
        }
        return handoff.handoff(side);
    };

    // Moving right from p1 stays inside Afterglow's split tree (no IPC call).
    EXPECT_TRUE(focusMove(SplitTree::Neighbor::Right));
    EXPECT_EQ(focusedPane, p2);
    QCoreApplication::processEvents();
    EXPECT_TRUE(windows.directions.isEmpty());

    // Moving right again from p2 hits the outer edge and hands off to Phosphor.
    EXPECT_TRUE(focusMove(SplitTree::Neighbor::Right));
    ASSERT_TRUE(pumpUntil([&]() {
        return windows.directions.size() == 1;
    }));
    EXPECT_EQ(windows.directions.first(), QStringLiteral("right"));

    // Wait for disconnect to propagate cleanly before restarting the server.
    router.stop();
    ASSERT_TRUE(pumpUntil([&]() {
        return !handoff.isConnected();
    }));
    ASSERT_TRUE(router.start(sockPath));
    EXPECT_TRUE(focusMove(SplitTree::Neighbor::Up));
    ASSERT_TRUE(pumpUntil([&]() {
        return windows.directions.size() == 2;
    }));
    EXPECT_EQ(windows.directions.last(), QStringLiteral("up"));

    router.stop();
}

TEST(PhosphorFocusHandoff, DestroyingDuringInFlightCallIsSafe)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString sockPath = dir.filePath(QStringLiteral("phosphor-drop.sock"));

    PhosphorIpc::IpcRouter router;
    MockWindowsTarget windows;
    ASSERT_TRUE(router.registerTarget(QStringLiteral("windows"), &windows));
    ASSERT_TRUE(router.start(sockPath));

    {
        auto handoff = std::make_unique<PhosphorFocusHandoff>();
        handoff->setSocketPathOverride(sockPath);
        EXPECT_TRUE(handoff->handoff(SplitTree::Neighbor::Left));
    }
    QCoreApplication::processEvents();
    router.stop();
}

} // namespace
} // namespace Afterglow

int main(int argc, char** argv)
{
    qunsetenv("PHOSPHOR_SOCKET");
    QCoreApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

#include "PhosphorFocusHandoffTest.moc"
