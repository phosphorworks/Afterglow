// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../src/app/WhatsNewStore.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QVariantMap>
#include <gtest/gtest.h>

namespace Afterglow {
namespace {

QString writeJson(const QTemporaryDir& dir, const QString& name, const QByteArray& data)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(data);
    file.close();
    return path;
}

TEST(WhatsNewStoreTest, BundledResourceValidatesAndSeedsFreshInstall)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString statePath = dir.filePath(QStringLiteral("state/whatsnew.json"));

    WhatsNewStore store(statePath, QStringLiteral(":/whatsnew.json"), QStringLiteral(":/schemas/whatsnew.schema.json"),
                        QStringLiteral(AFTERGLOW_VERSION));
    EXPECT_FALSE(store.failed());
    ASSERT_FALSE(store.latestVersion().isEmpty());
    ASSERT_FALSE(store.releases().isEmpty());
    const QVariantList notes = store.releases().at(0).toMap().value(QStringLiteral("notes")).toList();
    ASSERT_FALSE(notes.isEmpty());
    EXPECT_EQ(notes.at(0).toMap().value(QStringLiteral("kind")).toString(), QStringLiteral("announcement"));
    // Fresh install seeds lastSeen/lastNotified silently: no "Updated to" toast.
    EXPECT_FALSE(store.hasUnseen());
    EXPECT_TRUE(store.takeStartupToast().isEmpty());
    EXPECT_TRUE(QFile::exists(statePath));
}

TEST(WhatsNewStoreTest, UpgradeShowsToastOnceAndKeepsUnseenUntilMarkSeen)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString releasesPath = writeJson(dir, QStringLiteral("releases.json"), R"({
        "releases": [
            {"version": "0.1.0", "date": "2026-10-01", "highlights": ["New: Initial release"]},
            {"version": "0.2.0", "date": "2026-11-01", "highlights": ["Fixed: Scrollback stays put"]},
            {"version": "0.3.0", "date": "2026-12-01", "highlights": ["New: Future unreleased feature"]}
        ]
    })");
    const QString statePath =
        writeJson(dir, QStringLiteral("state.json"), R"({"lastSeenVersion":"0.1.0","lastNotifiedVersion":"0.1.0"})");

    WhatsNewStore first(statePath, releasesPath, QStringLiteral(":/schemas/whatsnew.schema.json"),
                        QStringLiteral("0.2.0"));
    EXPECT_FALSE(first.failed());
    EXPECT_EQ(first.latestVersion(), QStringLiteral("0.2.0"));
    ASSERT_EQ(first.releases().size(), 2);
    // Newest first, 0.3.0 clamped away, only 0.2.0 marked unseen.
    EXPECT_EQ(first.releases().at(0).toMap().value(QStringLiteral("version")).toString(), QStringLiteral("0.2.0"));
    EXPECT_TRUE(first.releases().at(0).toMap().value(QStringLiteral("unseen")).toBool());
    EXPECT_EQ(first.releases().at(1).toMap().value(QStringLiteral("version")).toString(), QStringLiteral("0.1.0"));
    EXPECT_FALSE(first.releases().at(1).toMap().value(QStringLiteral("unseen")).toBool());
    EXPECT_TRUE(first.hasUnseen());
    EXPECT_EQ(first.takeStartupToast(), QStringLiteral("0.2.0"));
    EXPECT_TRUE(first.takeStartupToast().isEmpty());

    // Next start without having opened What is new: no second toast, still unseen.
    WhatsNewStore second(statePath, releasesPath, QStringLiteral(":/schemas/whatsnew.schema.json"),
                         QStringLiteral("0.2.0"));
    EXPECT_TRUE(second.hasUnseen());
    EXPECT_TRUE(second.takeStartupToast().isEmpty());

    int unseenSignals = 0;
    QObject::connect(&second, &WhatsNewStore::unseenChanged, [&] {
        ++unseenSignals;
    });
    second.markSeen();
    EXPECT_EQ(unseenSignals, 1);
    EXPECT_FALSE(second.hasUnseen());

    // Persisted across restarts.
    WhatsNewStore third(statePath, releasesPath, QStringLiteral(":/schemas/whatsnew.schema.json"),
                        QStringLiteral("0.2.0"));
    EXPECT_FALSE(third.hasUnseen());
    EXPECT_TRUE(third.takeStartupToast().isEmpty());
}

TEST(WhatsNewStoreTest, SchemaViolationMarksStoreFailed)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString bad = writeJson(dir, QStringLiteral("bad.json"), R"({
        "releases": [
            {"version": "0.1.0", "date": "2026-10-01", "highlights": ["Missing prefix"]}
        ]
    })");
    WhatsNewStore store(dir.filePath(QStringLiteral("state.json")), bad,
                        QStringLiteral(":/schemas/whatsnew.schema.json"), QStringLiteral("0.1.0"));
    EXPECT_TRUE(store.failed());
    EXPECT_TRUE(store.releases().isEmpty());
    EXPECT_FALSE(store.hasUnseen());
}

} // namespace
} // namespace Afterglow
