// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#include "scripting/ScriptState.h"
#include "QStringPrinter.h" // IWYU pragma: keep (gtest finds PrintTo(QString) by ADL)
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <limits>
using namespace Afterglow;
namespace {
void put(const QString& path, const QByteArray& bytes)
{
    ASSERT_TRUE(QDir().mkpath(QFileInfo(path).absolutePath())) << path.toStdString();
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly)) << path.toStdString();
    // A short write would leave another file than the one under test.
    ASSERT_EQ(f.write(bytes), bytes.size()) << path.toStdString();
    ASSERT_TRUE(f.flush()) << path.toStdString();
}
// A failed write stops the test, not only the helper.
#define PUT(...) ASSERT_NO_FATAL_FAILURE(put(__VA_ARGS__))
}
TEST(ScriptState, AtomicRevisionChecksAndRoundTrip)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ScriptState store(dir.path());
    ScriptState::Snapshot s;
    ASSERT_TRUE(store.read(QStringLiteral("navigator"), s).isEmpty());
    EXPECT_EQ(s.revision, 0);
    const QVariantMap value{{QStringLiteral("favorites"), QVariantList{QStringLiteral("/tmp/project")}},
                            {QStringLiteral("count"), 2}};
    ASSERT_TRUE(store.write(QStringLiteral("navigator"), 1, 0, value, s).isEmpty());
    EXPECT_EQ(s.revision, 1);
    ScriptState::Snapshot read;
    ASSERT_TRUE(store.read(QStringLiteral("navigator"), read).isEmpty());
    EXPECT_EQ(read.value, value);
    EXPECT_FALSE(store.write(QStringLiteral("navigator"), 1, 0, {}, s).isEmpty());
    ASSERT_TRUE(store.write(QStringLiteral("navigator"), 2, 1, {{QStringLiteral("migrated"), true}}, s).isEmpty());
    EXPECT_FALSE(store.write(QStringLiteral("navigator"), 1, 2, {}, s).isEmpty());
    EXPECT_FALSE(store.write(QStringLiteral("../escape"), 1, 0, {}, s).isEmpty());
}
TEST(ScriptState, RejectsCorruptionSymlinksAndUnserializableValues)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ScriptState store(dir.path());
    ScriptState::Snapshot s;
    PUT(dir.filePath(QStringLiteral("bad.json")), "{oops");
    EXPECT_FALSE(store.read(QStringLiteral("bad"), s).isEmpty());
    EXPECT_FALSE(store.write(QStringLiteral("bad"), 1, 0, {}, s).isEmpty());
    // A link to a valid state: only the symlink rule can refuse it.
    ASSERT_TRUE(store.write(QStringLiteral("good"), 1, 0, {{QStringLiteral("x"), 1}}, s).isEmpty());
    ASSERT_TRUE(QFile::link(dir.filePath(QStringLiteral("good.json")), dir.filePath(QStringLiteral("link.json"))));
    EXPECT_TRUE(store.read(QStringLiteral("link"), s).contains(QStringLiteral("symlinks")));
    EXPECT_FALSE(store.write(QStringLiteral("link"), 1, 1, {{QStringLiteral("x"), 2}}, s).isEmpty());
    ASSERT_TRUE(store.read(QStringLiteral("good"), s).isEmpty());
    EXPECT_EQ(s.value.value(QStringLiteral("x")).toInt(), 1);
    EXPECT_FALSE(ScriptState::validate({{QStringLiteral("nan"), std::numeric_limits<double>::quiet_NaN()}}).isEmpty());
    EXPECT_FALSE(ScriptState::validate({{QStringLiteral("large"), QString(300000, QLatin1Char('x'))}}).isEmpty());
    EXPECT_FALSE(ScriptState::validate({{QStringLiteral("huge"), 1e300}}).isEmpty());
    EXPECT_FALSE(ScriptState::validate({{QString(257, QLatin1Char('k')), 1}}).isEmpty());
    QVariantMap nested;
    for (int i = 0; i < 20; ++i)
        nested = {{QStringLiteral("child"), nested}};
    EXPECT_FALSE(ScriptState::validate(nested).isEmpty());
}

TEST(ScriptState, LimitsSizeCountAndDepth)
{
    // Every string is under its own limit, so only the encoded size refuses this.
    QVariantMap large;
    for (int i = 0; i < 5; ++i)
        large.insert(QStringLiteral("k%1").arg(i), QString(60000, QLatin1Char('x')));
    EXPECT_TRUE(ScriptState::validate(large).contains(QStringLiteral("255 KiB")));
    // 8192 values, the top-level object and the list included, and no more.
    QVariantList many;
    for (int i = 0; i < 8191; ++i)
        many.append(i);
    EXPECT_FALSE(ScriptState::validate({{QStringLiteral("many"), many}}).isEmpty());
    many.removeLast();
    EXPECT_TRUE(ScriptState::validate({{QStringLiteral("many"), many}}).isEmpty());
    // Sixteen tables, the top-level object included, and no more.
    QVariantMap deep{{QStringLiteral("leaf"), 1}};
    for (int i = 0; i < 15; ++i)
        deep = {{QStringLiteral("child"), deep}};
    EXPECT_TRUE(ScriptState::validate(deep).isEmpty());
    EXPECT_FALSE(ScriptState::validate({{QStringLiteral("child"), deep}}).isEmpty());
}
