// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "chrome/ChromeController.h"
#include "config/Keybinds.h"

#include <PhosphorFsLoader/ReleaseNotes.h>
#include <PhosphorPaths/QmlRuntime.h>

#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>
#include <QtCore/qtestsupport_core.h>
#include <QtQml/QQmlExtensionPlugin>
#include <gtest/gtest.h>

#include <memory>

Q_IMPORT_QML_PLUGIN(Phosphor_DesignPlugin)
Q_IMPORT_QML_PLUGIN(Phosphor_StylePlugin)

namespace Afterglow {
namespace {

using PhosphorFsLoader::ReleaseNotesStore;
using PhosphorFsLoader::ReleaseNotesStoreOptions;

QString writeJson(const QTemporaryDir& dir, const QString& name, const QByteArray& data)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(data);
    file.close();
    return path;
}

QQuickItem* findQuickItem(QQuickItem* root, const QString& objectName)
{
    if (!root)
        return nullptr;
    if (root->objectName() == objectName)
        return root;
    for (QQuickItem* child : root->childItems()) {
        if (QQuickItem* found = findQuickItem(child, objectName))
            return found;
    }
    return nullptr;
}

void sendKey(QQuickWindow& window, Qt::Key key)
{
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &release);
    QCoreApplication::processEvents();
}

void sendClick(QQuickWindow& window, const QPointF& pos, Qt::MouseButton button)
{
    const QPointF globalPos = window.mapToGlobal(pos);
    QMouseEvent press(QEvent::MouseButtonPress, pos, globalPos, button, button, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, pos, globalPos, button, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &release);
    QCoreApplication::processEvents();
}

void collectWarnings(QQmlEngine& engine, QStringList& warnings)
{
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError>& list) {
        for (const QQmlError& error : list)
            warnings.append(error.toString());
    });
}

TEST(WhatsNewStoreTest, BundledResourceValidatesAndSeedsFreshInstall)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString statePath = dir.filePath(QStringLiteral("state/whatsnew.json"));

    ReleaseNotesStore store(ReleaseNotesStoreOptions{
        .stateFilePath = statePath,
        .releaseFilePath = QStringLiteral(":/whatsnew.json"),
        .appVersion = QStringLiteral(AFTERGLOW_VERSION),
    });
    EXPECT_FALSE(store.failed());
    EXPECT_EQ(store.latestVersion(), QStringLiteral(AFTERGLOW_VERSION));
    ASSERT_FALSE(store.releases().isEmpty());
    const QVariantMap latest = store.releases().at(0).toMap();
    EXPECT_EQ(latest.value(QStringLiteral("version")).toString(), QStringLiteral(AFTERGLOW_VERSION));
    EXPECT_FALSE(latest.value(QStringLiteral("highlights")).toStringList().isEmpty());
    const QVariantList notes = latest.value(QStringLiteral("notes")).toList();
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

    const ReleaseNotesStoreOptions opts{
        .stateFilePath = statePath,
        .releaseFilePath = releasesPath,
        .appVersion = QStringLiteral("0.2.0"),
    };

    ReleaseNotesStore first(opts);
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
    ReleaseNotesStore second(opts);
    EXPECT_TRUE(second.hasUnseen());
    EXPECT_TRUE(second.takeStartupToast().isEmpty());

    int unseenSignals = 0;
    QObject::connect(&second, &ReleaseNotesStore::unseenChanged, [&] {
        ++unseenSignals;
    });
    second.markSeen();
    EXPECT_EQ(unseenSignals, 1);
    EXPECT_FALSE(second.hasUnseen());

    // Persisted across restarts.
    ReleaseNotesStore third(opts);
    EXPECT_FALSE(third.hasUnseen());
    EXPECT_TRUE(third.takeStartupToast().isEmpty());
}

TEST(WhatsNewStoreTest, ReloadStateObservesExternalMarkSeen)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString releasesPath = writeJson(dir, QStringLiteral("releases.json"), R"({
        "releases": [
            {"version": "0.1.0", "date": "2026-10-01", "highlights": ["New: Initial release"]},
            {"version": "0.2.0", "date": "2026-11-01", "highlights": ["Fixed: Scrollback stays put"]}
        ]
    })");
    const QString statePath =
        writeJson(dir, QStringLiteral("state.json"), R"({"lastSeenVersion":"0.1.0","lastNotifiedVersion":"0.1.0"})");

    ReleaseNotesStore store(ReleaseNotesStoreOptions{
        .stateFilePath = statePath,
        .releaseFilePath = releasesPath,
        .appVersion = QStringLiteral("0.2.0"),
    });
    ASSERT_TRUE(store.hasUnseen());

    int unseenSignals = 0;
    QObject::connect(&store, &ReleaseNotesStore::unseenChanged, [&] {
        ++unseenSignals;
    });

    // Simulate another process updating the shared state file.
    writeJson(dir, QStringLiteral("state.json"), R"({"lastSeenVersion":"0.2.0","lastNotifiedVersion":"0.2.0"})");
    store.reloadState();

    EXPECT_FALSE(store.hasUnseen());
    EXPECT_EQ(unseenSignals, 1);
}

TEST(WhatsNewStoreTest, ReloadStateBeforeTakeStartupToastSuppressesDuplicateAndPreservesDiskState)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString releasesPath = writeJson(dir, QStringLiteral("releases.json"), R"({
        "releases": [
            {"version": "0.1.0", "date": "2026-10-01", "highlights": ["New: Initial release"]},
            {"version": "0.2.0", "date": "2026-11-01", "highlights": ["Fixed: Scrollback stays put"]}
        ]
    })");
    const QString statePath =
        writeJson(dir, QStringLiteral("state.json"), R"({"lastSeenVersion":"0.1.0","lastNotifiedVersion":"0.1.0"})");

    // Process started (for example with only a quick terminal), so takeStartupToast() has not run yet.
    ReleaseNotesStore store(ReleaseNotesStoreOptions{
        .stateFilePath = statePath,
        .releaseFilePath = releasesPath,
        .appVersion = QStringLiteral("0.2.0"),
    });
    ASSERT_TRUE(store.hasUnseen());

    // Another process marks 0.2.0 seen on disk before the first normal window opens.
    writeJson(dir, QStringLiteral("state.json"), R"({"lastSeenVersion":"0.2.0","lastNotifiedVersion":"0.2.0"})");

    store.reloadState();
    EXPECT_TRUE(store.takeStartupToast().isEmpty());
    EXPECT_FALSE(store.hasUnseen());

    // Verify on-disk lastSeenVersion was not regressed back to 0.1.0.
    QFile stateFile(statePath);
    ASSERT_TRUE(stateFile.open(QIODevice::ReadOnly));
    const QJsonObject persisted = QJsonDocument::fromJson(stateFile.readAll()).object();
    EXPECT_EQ(persisted.value(QLatin1String("lastSeenVersion")).toString(), QStringLiteral("0.2.0"));
    EXPECT_EQ(persisted.value(QLatin1String("lastNotifiedVersion")).toString(), QStringLiteral("0.2.0"));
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
    ReleaseNotesStore store(ReleaseNotesStoreOptions{
        .stateFilePath = dir.filePath(QStringLiteral("state.json")),
        .releaseFilePath = bad,
        .appVersion = QStringLiteral("0.1.0"),
    });
    EXPECT_TRUE(store.failed());
    EXPECT_TRUE(store.releases().isEmpty());
    EXPECT_FALSE(store.hasUnseen());
}

TEST(WhatsNewStoreTest, CommandPaletteActionTitleMatchesDesignLanguage)
{
    EXPECT_EQ(Keybinds::title(Action::WhatsNew), QStringLiteral("What is new"));
}

TEST(WhatsNewDialogTest, RendersBundledReleasesHandlesClicksReturnAndEscape)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ReleaseNotesStore store(ReleaseNotesStoreOptions{
        .stateFilePath = dir.filePath(QStringLiteral("whatsnew.json")),
        .releaseFilePath = QStringLiteral(":/whatsnew.json"),
        .appVersion = QStringLiteral(AFTERGLOW_VERSION),
    });
    ASSERT_FALSE(store.failed());

    ChromeController controller;
    controller.openWhatsNew(store.releases(), store.failed());
    ASSERT_TRUE(controller.whatsNewOpen());

    int closedCount = 0;
    QObject::connect(&controller, &ChromeController::whatsNewClosed, [&] {
        ++closedCount;
    });

    QString activatedIssue;
    QObject::connect(&controller, &ChromeController::whatsNewIssueRequested, [&](const QString& number) {
        activatedIssue = number;
    });

    QQuickWindow window;
    window.resize(800, 600);
    window.show();
    QCoreApplication::processEvents();

    QStringList qmlWarnings;
    QQmlEngine engine;
    collectWarnings(engine, qmlWarnings);

    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qt/qml/Afterglow/Chrome/qml/WhatsNewDialog.qml")),
                            QQmlComponent::PreferSynchronous);
    ASSERT_FALSE(component.isError()) << component.errorString().toStdString();

    std::unique_ptr<QObject> object(
        component.createWithInitialProperties({{QStringLiteral("controller"), QVariant::fromValue(&controller)}}));
    ASSERT_NE(object, nullptr) << component.errorString().toStdString();
    auto* dialog = qobject_cast<QQuickItem*>(object.get());
    ASSERT_NE(dialog, nullptr);
    dialog->setParentItem(window.contentItem());
    dialog->setSize(QSizeF(800, 600));
    QCoreApplication::processEvents();

    auto* releaseList = findQuickItem(dialog, QStringLiteral("releaseList"));
    ASSERT_NE(releaseList, nullptr);
    EXPECT_TRUE(releaseList->isVisible());
    EXPECT_GT(releaseList->property("count").toInt(), 0);

    auto* failedBanner = findQuickItem(dialog, QStringLiteral("failedBanner"));
    ASSERT_NE(failedBanner, nullptr);
    EXPECT_FALSE(failedBanner->isVisible());

    // Close-only DialogCard: accept button visible, reject button hidden.
    auto* acceptButton = findQuickItem(dialog, QStringLiteral("accept"));
    ASSERT_NE(acceptButton, nullptr);
    EXPECT_TRUE(acceptButton->isVisible());
    auto* rejectButton = findQuickItem(dialog, QStringLiteral("reject"));
    ASSERT_NE(rejectButton, nullptr);
    EXPECT_FALSE(rejectButton->isVisible());

    // Left and right clicks on DialogCard's title must not fall through to Scrim.
    auto* titleItem = findQuickItem(dialog, QStringLiteral("title"));
    ASSERT_NE(titleItem, nullptr);
    const QPointF titleCenter = titleItem->mapToScene(QPointF(titleItem->width() / 2.0, titleItem->height() / 2.0));
    sendClick(window, titleCenter, Qt::LeftButton);
    EXPECT_TRUE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 0);
    sendClick(window, titleCenter, Qt::RightButton);
    EXPECT_TRUE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 0);

    // Clicking outside DialogCard on the scrim dismisses the dialog.
    sendClick(window, QPointF(10, 10), Qt::LeftButton);
    EXPECT_FALSE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 1);

    // Reopen and focus search field: Return/Enter must not close the dialog,
    // first Escape clears the query, second Escape closes the dialog.
    controller.openWhatsNew(store.releases(), store.failed());
    ASSERT_TRUE(controller.whatsNewOpen());

    auto* searchField = findQuickItem(dialog, QStringLiteral("searchField"));
    ASSERT_NE(searchField, nullptr);
    searchField->forceActiveFocus();
    searchField->setProperty("text", QStringLiteral("Vulkan"));
    QCoreApplication::processEvents();
    ASSERT_TRUE(searchField->hasActiveFocus());

    sendKey(window, Qt::Key_Return);
    EXPECT_TRUE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 1);
    sendKey(window, Qt::Key_Enter);
    EXPECT_TRUE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 1);

    sendKey(window, Qt::Key_Escape);
    EXPECT_TRUE(searchField->property("text").toString().isEmpty());
    EXPECT_TRUE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 1);

    sendKey(window, Qt::Key_Escape);
    EXPECT_FALSE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 2);

    // Reopen and verify takeFocus() + Escape closes directly.
    controller.openWhatsNew(store.releases(), store.failed());
    ASSERT_TRUE(controller.whatsNewOpen());
    ASSERT_TRUE(QMetaObject::invokeMethod(dialog, "takeFocus"));
    QCoreApplication::processEvents();

    sendKey(window, Qt::Key_Escape);
    EXPECT_FALSE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 3);

    // Reopen: the keys that scroll work at once, and Return closes from the card.
    QVariantList manyReleases;
    for (int i = 40; i > 0; --i) {
        manyReleases.append(QVariantMap{{QStringLiteral("version"), QStringLiteral("1.%1.0").arg(i)},
                                        {QStringLiteral("date"), QStringLiteral("2026-01-01")},
                                        {QStringLiteral("highlights"), QStringList{QStringLiteral("New: a test")}}});
    }
    controller.openWhatsNew(manyReleases, false);
    ASSERT_TRUE(controller.whatsNewOpen());
    ASSERT_TRUE(QMetaObject::invokeMethod(dialog, "takeFocus"));
    QCoreApplication::processEvents();
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return releaseList->property("contentHeight").toReal() > releaseList->height();
    }));
    const qreal top = releaseList->property("contentY").toReal();
    sendKey(window, Qt::Key_PageDown);
    EXPECT_TRUE(QTest::qWaitFor([&] {
        return releaseList->property("contentY").toReal() > top;
    }));
    sendKey(window, Qt::Key_Return);
    EXPECT_FALSE(controller.whatsNewOpen());
    EXPECT_EQ(closedCount, 4);

    // Issue activation from ReleaseNotes forwards the issue number to ChromeController.
    ASSERT_NE(releaseList->parentItem(), nullptr);
    ASSERT_TRUE(QMetaObject::invokeMethod(releaseList->parentItem(), "issueActivated",
                                          Q_ARG(QString, QStringLiteral("42")), Q_ARG(QString, QString())));
    EXPECT_EQ(activatedIssue, QStringLiteral("42"));

    EXPECT_TRUE(qmlWarnings.isEmpty()) << qmlWarnings.join(QStringLiteral("\n")).toStdString();
}

TEST(WhatsNewDialogTest, RendersFailedAndUnseenStates)
{
    ChromeController controller;
    controller.openWhatsNew({}, true);
    ASSERT_TRUE(controller.whatsNewOpen());

    QQuickWindow window;
    window.resize(800, 600);
    window.show();
    QCoreApplication::processEvents();

    QStringList qmlWarnings;
    QQmlEngine engine;
    collectWarnings(engine, qmlWarnings);

    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qt/qml/Afterglow/Chrome/qml/WhatsNewDialog.qml")),
                            QQmlComponent::PreferSynchronous);
    ASSERT_FALSE(component.isError()) << component.errorString().toStdString();

    std::unique_ptr<QObject> object(
        component.createWithInitialProperties({{QStringLiteral("controller"), QVariant::fromValue(&controller)}}));
    ASSERT_NE(object, nullptr) << component.errorString().toStdString();
    auto* dialog = qobject_cast<QQuickItem*>(object.get());
    ASSERT_NE(dialog, nullptr);
    dialog->setParentItem(window.contentItem());
    dialog->setSize(QSizeF(800, 600));
    QCoreApplication::processEvents();

    auto* failedBanner = findQuickItem(dialog, QStringLiteral("failedBanner"));
    ASSERT_NE(failedBanner, nullptr);
    EXPECT_TRUE(failedBanner->isVisible());

    auto* releaseList = findQuickItem(dialog, QStringLiteral("releaseList"));
    ASSERT_NE(releaseList, nullptr);
    EXPECT_FALSE(releaseList->isVisible());
    // Failed state uses compact height instead of reserving a full release list.
    ASSERT_NE(releaseList->parentItem(), nullptr);
    EXPECT_LT(releaseList->parentItem()->height(), 120.0);

    // Switch to a valid unseen release and verify the unseen badge is shown.
    const QVariantList unseenReleases = {
        QVariantMap{
            {QStringLiteral("version"), QStringLiteral("0.2.0")},
            {QStringLiteral("date"), QStringLiteral("2026-12-23")},
            {QStringLiteral("highlights"), QStringList{QStringLiteral("New: Shared release notes store")}},
            {QStringLiteral("unseen"), true},
        },
    };
    controller.openWhatsNew(unseenReleases, false);
    QCoreApplication::processEvents();

    EXPECT_FALSE(failedBanner->isVisible());
    EXPECT_TRUE(releaseList->isVisible());
    EXPECT_EQ(releaseList->property("count").toInt(), 1);

    auto* unseenBadge = findQuickItem(dialog, QStringLiteral("unseenBadge"));
    ASSERT_NE(unseenBadge, nullptr);
    EXPECT_TRUE(unseenBadge->isVisible());

    EXPECT_TRUE(qmlWarnings.isEmpty()) << qmlWarnings.join(QStringLiteral("\n")).toStdString();
}

TEST(WhatsNewDialogTest, FullChromeLoadsWithoutWarningsAndOpensWhatsNew)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ReleaseNotesStore store(ReleaseNotesStoreOptions{
        .stateFilePath = dir.filePath(QStringLiteral("whatsnew.json")),
        .releaseFilePath = QStringLiteral(":/whatsnew.json"),
        .appVersion = QStringLiteral(AFTERGLOW_VERSION),
    });
    ASSERT_FALSE(store.failed());

    ChromeController controller;

    QQuickWindow window;
    window.resize(900, 650);
    window.show();
    QCoreApplication::processEvents();

    QStringList qmlWarnings;
    QQmlEngine engine;
    collectWarnings(engine, qmlWarnings);

    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qt/qml/Afterglow/Chrome/qml/Chrome.qml")),
                            QQmlComponent::PreferSynchronous);
    ASSERT_FALSE(component.isError()) << component.errorString().toStdString();

    std::unique_ptr<QObject> object(
        component.createWithInitialProperties({{QStringLiteral("controller"), QVariant::fromValue(&controller)}}));
    ASSERT_NE(object, nullptr) << component.errorString().toStdString();
    auto* chrome = qobject_cast<QQuickItem*>(object.get());
    ASSERT_NE(chrome, nullptr);
    chrome->setParentItem(window.contentItem());
    chrome->setSize(QSizeF(900, 650));
    QCoreApplication::processEvents();

    controller.openWhatsNew(store.releases(), store.failed());
    // Let Loader activate and Qt.callLater(restoreFocus) run.
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();

    auto* releaseList = findQuickItem(chrome, QStringLiteral("releaseList"));
    ASSERT_NE(releaseList, nullptr);
    EXPECT_TRUE(releaseList->isVisible());
    EXPECT_GT(releaseList->property("count").toInt(), 0);

    sendKey(window, Qt::Key_Escape);
    EXPECT_FALSE(controller.whatsNewOpen());

    EXPECT_TRUE(qmlWarnings.isEmpty()) << qmlWarnings.join(QStringLiteral("\n")).toStdString();
}

} // namespace
} // namespace Afterglow

int main(int argc, char** argv)
{
    PhosphorPaths::applyQmlRuntimeFixes();
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qunsetenv("QT_QPA_PLATFORMTHEME");
    QQuickStyle::setStyle(QStringLiteral("Phosphor.Style"));
    QGuiApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
