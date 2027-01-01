// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Loads the chrome of a window as the app does, with no GPU and no display,
// and opens each of its overlays. A load error or a QML warning fails the
// test, so a change of Phosphor.Design cannot break the chrome unseen.

#include "PluralForms.h"
#include "chrome/ChromeController.h"
#include "chrome/ChromeEngine.h"
#include "chrome/TabDragImage.h"

#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFont>
#include <QImage>
#include <QPixmap>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSet>
#include <QStringList>
#include <QThread>
#include <QVariantMap>
#include <QtQml/QQmlExtensionPlugin>
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <ostream>
#include <vector>

Q_IMPORT_QML_PLUGIN(Phosphor_DesignPlugin)
Q_IMPORT_QML_PLUGIN(Phosphor_StylePlugin)

namespace Afterglow {
namespace {

/// A state of the chrome, and the QML type that shows it.
struct SceneCase
{
    const char* name;
    const char* type;
    std::function<void(ChromeController&)> open;
    /// For a dialog that a click beside it dismisses.
    std::function<bool(const ChromeController&)> isOpen = {};
};

void PrintTo(const SceneCase& scene, std::ostream* out)
{
    *out << scene.name;
}

QVariantMap scriptDialog(const char* kind)
{
    return {{QStringLiteral("open"), true},
            {QStringLiteral("kind"), QLatin1String(kind)},
            {QStringLiteral("title"), QStringLiteral("Title & <b>text</b>")},
            {QStringLiteral("text"), QStringLiteral("text")},
            {QStringLiteral("note"), QStringLiteral("A note of the script")}};
}

QVariantMap transferPrompt(const char* kind)
{
    return {{QStringLiteral("open"), true},
            {QStringLiteral("id"), 7},
            {QStringLiteral("kind"), QLatin1String(kind)},
            {QStringLiteral("title"), QStringLiteral("Allow the transfer?")},
            {QStringLiteral("text"), QStringLiteral("A program asks.")},
            {QStringLiteral("acceptText"), QStringLiteral("Allow")},
            {QStringLiteral("rejectText"), QStringLiteral("Deny")},
            {QStringLiteral("extraText"), QStringLiteral("Save as…")},
            {QStringLiteral("fileName"), QStringLiteral("notes.txt")},
            {QStringLiteral("fileSize"), QStringLiteral("4 KiB")},
            {QStringLiteral("fileSizeKnown"), true},
            {QStringLiteral("clashNotice"), QStringLiteral("The name is in use.")},
            {QStringLiteral("limitNotice"), QStringLiteral("The limit is 1 GiB.")},
            {QStringLiteral("paths"), QStringList{QStringLiteral("/a/one"), QStringLiteral("/a/two")}},
            {QStringLiteral("more"), 3},
            {QStringLiteral("moreText"), QStringLiteral("3 more files")},
            {QStringLiteral("hasDirectory"), true},
            {QStringLiteral("noticeText"), QStringLiteral("A file is refused.")},
            {QStringLiteral("noticeKind"), QStringLiteral("warning")}};
}

const std::vector<SceneCase>& sceneCases()
{
    static const auto transferOpen = [](const ChromeController& c) {
        return c.transferPromptOpen();
    };
    static const auto scriptOpen = [](const ChromeController& c) {
        return c.scriptDialog().value(QStringLiteral("open")).toBool();
    };
    static const auto openTransfer = [](const char* kind) {
        return [kind](ChromeController& c) {
            c.setTransferPrompts({transferPrompt(kind)});
        };
    };
    static const std::vector<SceneCase> cases{
        {"Tabs", "TabBar",
         [](ChromeController& c) {
             c.setTabs({QStringLiteral("one"), QStringLiteral("two & <b>three</b>")}, 1, 36);
             c.setTabColors({QStringLiteral("#ff0000"), QString()});
             c.setTabContexts({QVariantMap{{QStringLiteral("label"), QStringLiteral("root")},
                                           {QStringLiteral("kind"), QStringLiteral("elevated")}},
                               QVariantMap{}});
             c.setAgentMarker(
                 {{QStringLiteral("label"), QStringLiteral("Agent")}, {QStringLiteral("color"), QColor(Qt::magenta)}});
         }},
        {"TabStatus", "StatusIndicator",
         [](ChromeController& c) {
             c.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 0, 36);
             c.setTabStatus({QVariantMap{{QStringLiteral("state"), QStringLiteral("working")},
                                         {QStringLiteral("text"), QStringLiteral("Builds & <b>tests</b>")},
                                         {QStringLiteral("progress"), 40}},
                             QVariantMap{}});
         }},
        {"PaneTitles", "StatusIndicator",
         [](ChromeController& c) {
             c.setPaneTitles({QVariantMap{{QStringLiteral("x"), 0},
                                          {QStringLiteral("y"), 0},
                                          {QStringLiteral("width"), 400},
                                          {QStringLiteral("height"), 300},
                                          {QStringLiteral("focused"), true},
                                          {QStringLiteral("title"), QStringLiteral("shell")},
                                          {QStringLiteral("context"), QStringLiteral("host")},
                                          {QStringLiteral("contextKind"), QStringLiteral("remote")},
                                          {QStringLiteral("status"),
                                           QVariantMap{{QStringLiteral("state"), QStringLiteral("done")},
                                                       {QStringLiteral("text"), QStringLiteral("Done")}}}}});
         }},
        {"Badges", "Osd",
         [](ChromeController& c) {
             c.setKeyMode(QStringLiteral("resize"), QStringLiteral("Resize"), {QStringLiteral("Esc")});
             c.setSyncInput(true);
             c.setReadOnly(true);
             c.setScriptStatus(QStringLiteral("A script runs"));
             c.setTabDropActive(true);
             c.setHistory({{QStringLiteral("x"), 880},
                           {QStringLiteral("y"), 0},
                           {QStringLiteral("width"), 12},
                           {QStringLiteral("height"), 600},
                           {QStringLiteral("size"), 0.5},
                           {QStringLiteral("position"), 0.2},
                           {QStringLiteral("fade"), true},
                           {QStringLiteral("hideDelay"), 1000}});
         }},
        {"UrlHints", "Keycap",
         [](ChromeController& c) {
             c.setUrlHints({QVariantMap{{QStringLiteral("x"), 20},
                                        {QStringLiteral("y"), 20},
                                        {QStringLiteral("label"), QStringLiteral("ab")},
                                        {QStringLiteral("typed"), 1}}});
         }},
        {"UnicodeInput", "Surface",
         [](ChromeController& c) {
             c.setUnicodeInput({{QStringLiteral("active"), true},
                                {QStringLiteral("x"), 20},
                                {QStringLiteral("y"), 60},
                                {QStringLiteral("top"), 40},
                                {QStringLiteral("text"), QStringLiteral("e9")},
                                {QStringLiteral("preview"), QStringLiteral("é")}});
         }},
        {"UpdateToast", "Toast",
         [](ChromeController& c) {
             c.showUpdateToast(QStringLiteral("Afterglow is new"), QStringLiteral("Show"));
         }},
        {"TransferCard", "TaskRow",
         [](ChromeController& c) {
             c.setTransferCard({{QStringLiteral("visible"), true},
                                {QStringLiteral("text"), QStringLiteral("notes.txt")},
                                {QStringLiteral("detail"), QStringLiteral("1 of 2 MiB")},
                                {QStringLiteral("rate"), QStringLiteral("1 MiB/s")},
                                {QStringLiteral("value"), 0.5}});
         }},
        {"Search", "SearchBar",
         [](ChromeController& c) {
             c.setSearchState({{QStringLiteral("count"), 3},
                               {QStringLiteral("index"), 1},
                               {QStringLiteral("busy"), true},
                               {QStringLiteral("stale"), false}});
             c.setSearchOpen(true);
         }},
        {"RedactionBar", "RedactionBar",
         [](ChromeController& c) {
             c.setTabs({QStringLiteral("shell"), QStringLiteral("logs")}, 0, 36);
             c.setRedactionState(true, 5, 3, {QStringLiteral(R"(PROJ-\d{4})"), QStringLiteral(R"(staging\.internal)")});
             c.setRedactionBarOpen(true);
         }},
        // The panel: the menu itself is an item that fills the window.
        {"ContextMenu", "Surface",
         [](ChromeController& c) {
             const QVariantMap copy{{QStringLiteral("id"), 1},
                                    {QStringLiteral("title"), QStringLiteral("Copy & <b>keep</b>")},
                                    {QStringLiteral("icon"), QStringLiteral("copy")},
                                    {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Shift+C")},
                                    {QStringLiteral("keys"), QStringList{QStringLiteral("Ctrl"), QStringLiteral("C")}},
                                    {QStringLiteral("enabled"), true}};
             c.openContextMenu({40, 40},
                               {copy, QVariantMap{{QStringLiteral("separator"), true}},
                                QVariantMap{{QStringLiteral("title"), QStringLiteral("More")},
                                            {QStringLiteral("enabled"), true},
                                            {QStringLiteral("items"), QVariantList{copy}}}});
         }},
        {"CommandPalette", "CommandPalette",
         [](ChromeController& c) {
             c.setActions(
                 {QVariantMap{{QStringLiteral("id"), 1},
                              {QStringLiteral("title"), QStringLiteral("New Tab")},
                              {QStringLiteral("text"), QStringLiteral("New Tab")},
                              {QStringLiteral("icon"), QStringLiteral("folder-plus")},
                              {QStringLiteral("group"), QStringLiteral("Tabs")},
                              {QStringLiteral("detail"), QString()},
                              {QStringLiteral("description"), QStringLiteral("Opens a tab")},
                              {QStringLiteral("shortcut"), QStringLiteral("Ctrl+Shift+T")},
                              {QStringLiteral("keys"), QStringList{QStringLiteral("Ctrl"), QStringLiteral("T")}}}});
             c.setPaletteOpen(true);
         },
         &ChromeController::paletteOpen},
        {"TitlePrompt", "TitlePrompt",
         [](ChromeController& c) {
             c.askTitle(QStringLiteral("Change the title"), QStringLiteral("one"));
         },
         &ChromeController::titlePromptOpen},
        {"ConfirmPrompt", "ConfirmPrompt",
         [](ChromeController& c) {
             c.askConfirm(QStringLiteral("Close the tab?"), QStringLiteral("A program runs."), QStringLiteral("Close"),
                          QStringLiteral("make"));
         },
         &ChromeController::confirmPromptOpen},
        {"ConfirmPromptProcesses", "ConfirmPrompt",
         [](ChromeController& c) {
             c.askConfirm(
                 QStringLiteral("Close tab (3 panes)?"),
                 QStringLiteral("cmake and ssh are still running in this tab. Closing the tab stops all 3 panes."),
                 QStringLiteral("Close tab"), QString(),
                 {QVariantMap{{QStringLiteral("command"), QStringLiteral("cmake")},
                              {QStringLiteral("detail"), QStringLiteral("Running")},
                              {QStringLiteral("status"), QStringLiteral("working")},
                              {QStringLiteral("active"), true}},
                  QVariantMap{{QStringLiteral("command"), QStringLiteral("ssh")},
                              {QStringLiteral("detail"), QStringLiteral("Waiting for input")},
                              {QStringLiteral("status"), QStringLiteral("blocked")},
                              {QStringLiteral("active"), true}},
                  QVariantMap{{QStringLiteral("command"), QStringLiteral("shell")},
                              {QStringLiteral("detail"), QStringLiteral("Idle")},
                              {QStringLiteral("status"), QString()},
                              {QStringLiteral("active"), false}}});
         },
         &ChromeController::confirmPromptOpen},
        {"FlushTabs", "TabBar",
         [](ChromeController& c) {
             c.setDecorations(false);
             c.setTabs({QStringLiteral("build"), QStringLiteral("logs")}, 0, 36);
             c.setTabPanes({QVariantMap{{QStringLiteral("count"), 3}, {QStringLiteral("zoomed"), true}},
                            QVariantMap{{QStringLiteral("count"), 1}, {QStringLiteral("zoomed"), false}}});
         }},
        {"PaneHeaders", "PaneHeaderBar",
         [](ChromeController& c) {
             c.setPaneHeaders({QVariantMap{
                 {QStringLiteral("id"), 1},
                 {QStringLiteral("x"), 0.0},
                 {QStringLiteral("y"), 36.0},
                 {QStringLiteral("width"), 390.0},
                 {QStringLiteral("height"), 30.0},
                 {QStringLiteral("title"), QStringLiteral("build")},
                 {QStringLiteral("detail"), QStringLiteral("~/code/afterglow")},
                 {QStringLiteral("status"), QVariantMap{{QStringLiteral("state"), QStringLiteral("working")}}},
                 {QStringLiteral("context"), QStringLiteral("deploy@prod")},
                 {QStringLiteral("contextKind"), QStringLiteral("remote")},
                 {QStringLiteral("focused"), true},
                 {QStringLiteral("zoomed"), false},
                 {QStringLiteral("splitTotal"), 2},
                 {QStringLiteral("canPromote"), true},
                 {QStringLiteral("canDetach"), true}}});
         }},
        {"PasteConfirm", "PasteConfirm",
         [](ChromeController& c) {
             c.askPaste(QStringLiteral("one\ntwo"), 2, 10);
         },
         &ChromeController::pasteConfirmOpen},
        {"ClipboardPrompt", "ClipboardPrompt",
         [](ChromeController& c) {
             c.askClipboard(QStringLiteral("A program reads the clipboard."), QStringLiteral("vim"));
         },
         &ChromeController::clipboardPromptOpen},
        {"TransferDownload", "TransferPrompt", openTransfer("download"), transferOpen},
        {"TransferUpload", "TransferPrompt", openTransfer("upload"), transferOpen},
        {"TransferRead", "TransferPrompt", openTransfer("read"), transferOpen},
        {"TransferWrite", "TransferPrompt", openTransfer("write"), transferOpen},
        {"ScriptText", "ScriptDialog",
         [](ChromeController& c) {
             c.setScriptDialog(scriptDialog("prompt"));
         },
         scriptOpen},
        {"ScriptSelect", "ScriptDialog",
         [](ChromeController& c) {
             QVariantMap dialog = scriptDialog("select");
             const QVariantMap run{{QStringLiteral("id"), QStringLiteral("run")},
                                   {QStringLiteral("title"), QStringLiteral("Run")},
                                   {QStringLiteral("detail"), QStringLiteral("now")},
                                   {QStringLiteral("icon"), QStringLiteral("play")},
                                   {QStringLiteral("tone"), QStringLiteral("done")}};
             QVariantMap entry = run;
             entry.insert(QStringLiteral("actions"),
                          QVariantMap{{QStringLiteral("title"), QStringLiteral("Actions")},
                                      {QStringLiteral("note"), QStringLiteral("What it does")},
                                      {QStringLiteral("items"), QVariantList{run}}});
             dialog.insert(QStringLiteral("items"), QVariantList{entry, run});
             dialog.insert(QStringLiteral("hints"),
                           QVariantList{QVariantMap{{QStringLiteral("keys"), QStringLiteral("enter")},
                                                    {QStringLiteral("label"), QStringLiteral("run")}}});
             c.setScriptDialog(dialog);
         },
         scriptOpen},
        {"WhatsNew", "WhatsNewDialog",
         [](ChromeController& c) {
             c.openWhatsNew({QVariantMap{{QStringLiteral("version"), QStringLiteral("0.2.0")},
                                         {QStringLiteral("date"), QStringLiteral("2026-12-23")},
                                         {QStringLiteral("highlights"), QStringList{QStringLiteral("New: a test")}}}},
                            false);
         },
         &ChromeController::whatsNewOpen},
        {"WhatsNewFailed", "WhatsNewDialog",
         [](ChromeController& c) {
             c.openWhatsNew({}, true);
         },
         &ChromeController::whatsNewOpen},
    };
    return cases;
}

/// The name of the QML type of @p item: "TabBar" for TabBar_QMLTYPE_12.
QString typeName(const QObject* item)
{
    return QString::fromLatin1(item->metaObject()->className()).section(QStringLiteral("_QML"), 0, 0);
}

void visitVisible(QQuickItem* item, const std::function<void(QQuickItem*)>& visit)
{
    if (!item->isVisible())
        return;
    visit(item);
    for (QQuickItem* child : item->childItems())
        visitVisible(child, visit);
}

class ChromeScene : public testing::Test
{
protected:
    void SetUp() override
    {
        // Not "auto": that scheme asks the session bus for a shell.
        controller.setChromeScheme(QStringLiteral("dark"));
        QObject::connect(&controller, &ChromeController::scriptDialogAnswered, &controller, [this] {
            controller.setScriptDialog({});
        });
        QObject::connect(&controller, &ChromeController::transferPromptAnswered, &controller, [this] {
            controller.setTransferPrompts({});
        });
        QQmlComponent& component = engine.component();
        QObject::connect(component.engine(), &QQmlEngine::warnings, &controller, [this](const QList<QQmlError>& list) {
            for (const QQmlError& error : list)
                warnings.append(error.toString());
        });
        QDeadlineTimer deadline(std::chrono::seconds(30));
        while (component.isLoading() && !deadline.hasExpired()) {
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        ASSERT_TRUE(component.isReady()) << component.errorString().toStdString();
        window.resize(900, 650);
        window.show();
        object.reset(
            component.createWithInitialProperties({{QStringLiteral("controller"), QVariant::fromValue(&controller)}}));
        chrome = qobject_cast<QQuickItem*>(object.get());
        ASSERT_NE(chrome, nullptr) << component.errorString().toStdString();
        chrome->setParentItem(window.contentItem());
        chrome->setSize(QSizeF(window.size()));
        settle();
    }

    void TearDown() override
    {
        EXPECT_TRUE(warnings.isEmpty()) << warnings.join(QLatin1Char('\n')).toStdString();
    }

    /// Runs the bindings, the loaders and the calls that wait for the event
    /// loop, and lays the items out.
    void settle()
    {
        for (int turn = 0; turn < 5; ++turn) {
            QCoreApplication::processEvents();
            for (QQuickItem* item : polished())
                item->ensurePolished();
        }
    }

    // Lets the animations run until @p done. The limit only ends a test that failed.
    static bool waitUntil(const std::function<bool()>& done)
    {
        const QDeadlineTimer limit(std::chrono::seconds(20));
        while (!done()) {
            if (limit.hasExpired())
                return false;
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        }
        return true;
    }

    // Waits until many turns of the event loop in a row do not move @p strip.
    static void waitForRest(const QQuickItem* strip)
    {
        qreal last = -1;
        int still = 0;
        EXPECT_TRUE(waitUntil([&] {
            const qreal now = strip->property("contentX").toReal();
            still = now == last ? still + 1 : 0;
            last = now;
            return still == 100;
        }));
    }

    // The part of the tab bar that scrolls, or null.
    QQuickItem* tabStrip() const
    {
        QQuickItem* strip = nullptr;
        QQuickItem* const bar = shown(QStringLiteral("TabBar"));
        if (!bar)
            return nullptr;
        visitVisible(bar, [&](QQuickItem* item) {
            if (item->property("contentX").isValid())
                strip = item;
        });
        return strip;
    }

    static QStringList nineTabs()
    {
        QStringList titles;
        for (int i = 0; i < 9; ++i)
            titles.append(QString::number(i));
        return titles;
    }

    QList<QQuickItem*> polished() const
    {
        QList<QQuickItem*> items;
        visitVisible(chrome, [&](QQuickItem* item) {
            items.append(item);
        });
        return items;
    }

    /// The first visible item of @p type.
    QQuickItem* shown(const QString& type) const
    {
        QQuickItem* found = nullptr;
        visitVisible(chrome, [&](QQuickItem* item) {
            if (!found && typeName(item) == type && item->width() > 0 && item->height() > 0)
                found = item;
        });
        return found;
    }

    /// How many panels of a menu or a dialog show.
    int panels() const
    {
        int count = 0;
        visitVisible(chrome, [&](QQuickItem* item) {
            if (typeName(item) == QLatin1String("Surface") && item->width() > 0 && item->height() > 0)
                ++count;
        });
        return count;
    }

    void key(Qt::Key key)
    {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &press);
        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &release);
        settle();
    }

    /// Presses @p key and holds it for some repeats, as the platform plugins send them.
    void hold(Qt::Key key)
    {
        const auto send = [this, key](QEvent::Type type, bool isRepeat) {
            QKeyEvent event(type, key, Qt::NoModifier, key == Qt::Key_Space ? QStringLiteral(" ") : QString(),
                            isRepeat);
            QCoreApplication::sendEvent(&window, &event);
            settle();
        };
        send(QEvent::KeyPress, false);
        for (int i = 0; i < 3; ++i) {
            send(QEvent::KeyRelease, true);
            send(QEvent::KeyPress, true);
        }
        send(QEvent::KeyRelease, false);
    }

    void mouse(QEvent::Type type, const QPointF& at, Qt::MouseButton button)
    {
        QMouseEvent event(type, at, at, window.mapToGlobal(at), button,
                          type == QEvent::MouseButtonPress ? button : Qt::NoButton, Qt::NoModifier, source);
        QCoreApplication::sendEvent(&window, &event);
    }

    /// Presses @p button at @p from and releases it at @p to.
    void click(const QPointF& from, const QPointF& to, Qt::MouseButton button)
    {
        mouse(QEvent::MouseButtonPress, from, button);
        mouse(QEvent::MouseButtonRelease, to, button);
        settle();
    }

    /// Waits until an item of @p type shows. Some types fade in.
    bool comes(const char* type)
    {
        QDeadlineTimer deadline(std::chrono::seconds(5));
        settle();
        while (!shown(QLatin1String(type)) && !deadline.hasExpired()) {
            QThread::msleep(5);
            settle();
        }
        return shown(QLatin1String(type)) != nullptr;
    }

    /// How many entries of an open text menu have @p text.
    int entries(const char* text)
    {
        int count = 0;
        visitVisible(window.contentItem(), [&](QQuickItem* item) {
            if (typeName(item) == QLatin1String("MenuEntry")
                && item->property("text").toString() == QLatin1String(text))
                ++count;
        });
        return count;
    }

    /// The window sends a touch to the chrome as a mouse event that Qt made.
    Qt::MouseEventSource source = Qt::MouseEventNotSynthesized;
    QStringList warnings;
    ChromeController controller;
    ChromeEngine engine;
    QQuickWindow window;
    std::unique_ptr<QObject> object;
    QQuickItem* chrome = nullptr;
};

class ChromeSceneOf : public ChromeScene, public testing::WithParamInterface<SceneCase>
{
};

TEST_P(ChromeSceneOf, OpensWithNoWarning)
{
    // Each scheme gives the types other colors, and "theme" other bindings.
    for (const char* scheme : {"dark", "light", "theme"}) {
        controller.setChromeScheme(QLatin1String(scheme));
        GetParam().open(controller);
        settle();
        // Some types fade in, so they show a few frames later.
        const QString type = QLatin1String(GetParam().type);
        QDeadlineTimer deadline(std::chrono::seconds(5));
        while (!shown(type) && !deadline.hasExpired()) {
            QThread::msleep(5);
            settle();
        }
        EXPECT_NE(shown(type), nullptr) << scheme;
    }
}

INSTANTIATE_TEST_SUITE_P(Chrome, ChromeSceneOf, testing::ValuesIn(sceneCases()), [](const auto& info) {
    return std::string(info.param.name);
});

std::vector<SceneCase> dialogCases()
{
    std::vector<SceneCase> dialogs;
    for (const SceneCase& scene : sceneCases()) {
        if (scene.isOpen)
            dialogs.push_back(scene);
    }
    return dialogs;
}

class ChromeDialog : public ChromeSceneOf
{
};

// A click on a dialog that no control takes must not drop a typed text, or
// answer for the user.
TEST_P(ChromeDialog, OnlyALeftClickBesideItDismissesIt)
{
    const auto isOpen = [&] {
        return GetParam().isOpen(controller);
    };
    GetParam().open(controller);
    settle();
    ASSERT_TRUE(isOpen());
    // The panel is a card of the library, or the surface of a list.
    QQuickItem* panel = shown(QStringLiteral("DialogCard"));
    if (!panel)
        panel = shown(QStringLiteral("Surface"));
    ASSERT_NE(panel, nullptr);
    const QPointF inside = panel->mapToScene(QPointF(4, panel->height() / 2));
    const QPointF beside(4, chrome->height() - 4);
    ASSERT_FALSE(panel->contains(panel->mapFromScene(beside)));

    // Each step starts with an open dialog, also after a step that failed.
    const auto staysOpen = [&](const QPointF& from, const QPointF& to, Qt::MouseButton button) {
        GetParam().open(controller);
        settle();
        click(from, to, button);
        return isOpen();
    };
    EXPECT_TRUE(staysOpen(inside, inside, Qt::LeftButton)) << "a click inside";
    EXPECT_TRUE(staysOpen(inside, inside, Qt::RightButton)) << "a right click inside";
    EXPECT_TRUE(staysOpen(beside, beside, Qt::RightButton)) << "a right click beside";
    EXPECT_TRUE(staysOpen(inside, beside, Qt::LeftButton)) << "a press inside with its release beside";
    EXPECT_TRUE(staysOpen(beside, inside, Qt::LeftButton)) << "a press beside with its release inside";
    EXPECT_FALSE(staysOpen(beside, beside, Qt::LeftButton)) << "a click beside";
}

INSTANTIATE_TEST_SUITE_P(Chrome, ChromeDialog, testing::ValuesIn(dialogCases()), [](const auto& info) {
    return std::string(info.param.name);
});

void openCase(const char* name, ChromeController& controller)
{
    for (const SceneCase& scene : sceneCases()) {
        if (qstrcmp(scene.name, name) == 0)
            return scene.open(controller);
    }
    FAIL() << name;
}

TEST_F(ChromeScene, ASubmenuOpensBesideItsMenu)
{
    openCase("ContextMenu", controller);
    settle();
    EXPECT_EQ(panels(), 1);
    key(Qt::Key_End);
    key(Qt::Key_Right);
    EXPECT_EQ(panels(), 2);
}

// The widest entry sets the width of the menu, at each text size and with each font. The hinting of the machine
// changes the width of a text, so the sizes and the fonts are many.
TEST_F(ChromeScene, NoEntryOfTheMenuIsCut)
{
    const auto metrics = [this] {
        return engine.component().engine()->singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"),
                                                                        QStringLiteral("Metrics"));
    };
    ASSERT_NE(metrics(), nullptr);
    const auto restore = qScopeGuard([&metrics] {
        metrics()->setProperty("textScale", 1.0);
        metrics()->setProperty("uiFont", QString());
        metrics()->setProperty("monoFont", QString());
    });
    // The label writes a space as markup, so a title with spaces is not the text of the label.
    const QString title = QStringLiteral("ACommandWithALongNameInTheMenu");
    const QVariantMap plain{{QStringLiteral("id"), 1},
                            {QStringLiteral("title"), title},
                            {QStringLiteral("enabled"), true}};
    QVariantMap keys = plain;
    keys.insert(QStringLiteral("keys"), QStringList{QStringLiteral("Ctrl"), QStringLiteral("Shift")});
    QVariantMap checked = keys;
    checked.insert(QStringLiteral("checked"), true);
    QVariantMap icon = keys;
    icon.insert(QStringLiteral("icon"), QStringLiteral("copy"));
    QVariantMap submenu = plain;
    submenu.insert(QStringLiteral("items"), QVariantList{plain});
    const std::vector<std::pair<const char*, QVariantMap>> rows{{"plain", plain},
                                                                {"keys", keys},
                                                                {"checked", checked},
                                                                {"icon", icon},
                                                                {"submenu", submenu}};
    // The empty name is the font of the design. A machine that does not have one of the others uses that font too.
    for (const char* const font : {"", "JetBrains Mono", "DejaVu Sans", "Noto Sans"}) {
        metrics()->setProperty("uiFont", QString::fromLatin1(font));
        metrics()->setProperty("monoFont", QString::fromLatin1(font));
        for (int percent = 80; percent <= 150; percent += 5) {
            metrics()->setProperty("textScale", percent / 100.0);
            for (const auto& [name, row] : rows) {
                SCOPED_TRACE(testing::Message() << name << " at " << percent << " percent, font '" << font << "'");
                controller.openContextMenu({40, 40}, {row});
                settle();
                const QQuickItem* const panel = shown(QStringLiteral("Surface"));
                ASSERT_NE(panel, nullptr);
                int labels = 0;
                qreal labelEnd = 0;
                qreal chevron = panel->width();
                const std::function<void(const QQuickItem*)> visit = [&](const QQuickItem* item) {
                    if (item->isVisible() && item->property("name").toString() == QLatin1String("chevronRight"))
                        chevron = item->mapToItem(panel, QPointF()).x();
                    if (item->isVisible() && item->property("truncated").isValid()
                        && item->property("text").toString() == title) {
                        ++labels;
                        EXPECT_FALSE(item->property("truncated").toBool())
                            << "needs " << item->implicitWidth() << ", has " << item->width();
                        labelEnd = item->mapToItem(panel, QPointF(item->width(), 0)).x();
                    }
                    for (const QQuickItem* const child : item->childItems())
                        visit(child);
                };
                visit(panel);
                EXPECT_EQ(labels, 1);
                EXPECT_EQ(chevron < panel->width(), row.contains(QStringLiteral("items")));
                EXPECT_LT(labelEnd, chevron) << "the chevron covers the title";
                controller.closeContextMenu();
                settle();
            }
        }
    }
}

// The search field brings the menu of the design, and the search bar around it has no menu.
TEST_F(ChromeScene, TheSearchFieldOpensOneTextMenu)
{
    controller.setSearchOpen(true);
    ASSERT_TRUE(comes("SearchField"));
    QQuickItem* const field = shown(QStringLiteral("SearchField"));
    const QPointF at = field->mapToScene(QPointF(field->width() / 2, field->height() / 2));
    click(at, at, Qt::RightButton);
    EXPECT_EQ(entries("Select all"), 1);
    EXPECT_EQ(entries("Paste"), 1);
    key(Qt::Key_Escape);
    EXPECT_EQ(entries("Select all"), 0);
    EXPECT_NE(shown(QStringLiteral("SearchField")), nullptr) << "Escape closes only the menu";
    EXPECT_EQ(window.activeFocusItem(), field);

    const QQuickItem* const bar = shown(QStringLiteral("SearchBar"));
    ASSERT_NE(bar, nullptr);
    const QPointF edge = bar->mapToScene(QPointF(3, bar->height() / 2));
    ASSERT_FALSE(field->contains(field->mapFromScene(edge)));
    click(edge, edge, Qt::RightButton);
    int popups = 0;
    visitVisible(window.contentItem(), [&](QQuickItem* item) {
        if (typeName(item).startsWith(QLatin1String("Menu")))
            ++popups;
    });
    EXPECT_EQ(popups, 0);
}

// The click or the tap that closes the menu of a field does not close the dialog, which would drop the typed text.
TEST_F(ChromeScene, AClickThatClosesATextMenuKeepsTheDialog)
{
    for (const auto from : {Qt::MouseEventNotSynthesized, Qt::MouseEventSynthesizedByQt}) {
        controller.askTitle(QStringLiteral("Change the title"), QStringLiteral("one"));
        ASSERT_TRUE(comes("DialogCard"));
        const QQuickItem* const card = shown(QStringLiteral("DialogCard"));
        QQuickItem* field = nullptr;
        visitVisible(chrome, [&](QQuickItem* item) {
            if (item->inherits("QQuickTextField"))
                field = item;
        });
        ASSERT_NE(field, nullptr);
        const QPointF at = field->mapToScene(QPointF(field->width() / 2, field->height() / 2));
        const QPointF beside(10, window.height() - 10);
        ASSERT_FALSE(card->contains(card->mapFromScene(beside)));
        source = Qt::MouseEventNotSynthesized;
        click(at, at, Qt::RightButton);
        ASSERT_EQ(entries("Select all"), 1);
        source = from;
        click(beside, beside, Qt::LeftButton);
        EXPECT_EQ(entries("Select all"), 0);
        EXPECT_TRUE(controller.titlePromptOpen());
        // With no menu, the same click closes the dialog.
        click(beside, beside, Qt::LeftButton);
        EXPECT_FALSE(controller.titlePromptOpen());
    }
}

// The click that closes the menu of the field does not choose the entry below it, which would run a command or answer
// a script.
TEST_F(ChromeScene, AClickThatClosesATextMenuChoosesNoEntry)
{
    const auto check = [this](const auto& isOpen, const char* what) {
        SCOPED_TRACE(what);
        ASSERT_TRUE(comes("SearchField"));
        const QQuickItem* const field = shown(QStringLiteral("SearchField"));
        const QQuickItem* row = nullptr;
        visitVisible(chrome, [&](QQuickItem* item) {
            if (item->objectName() == QLatin1String("itemText"))
                row = item;
        });
        ASSERT_NE(row, nullptr);
        // In the middle of the field, so the menu does not cover the start of the row.
        const QPointF at = field->mapToScene(QPointF(field->width() / 2, field->height() / 2));
        const QPointF start = row->mapToScene(QPointF(4, row->height() / 2));
        click(at, at, Qt::RightButton);
        ASSERT_EQ(entries("Select all"), 1);
        click(start, start, Qt::LeftButton);
        EXPECT_EQ(entries("Select all"), 0);
        EXPECT_TRUE(isOpen());
        // With no menu, the same click chooses the entry.
        click(start, start, Qt::LeftButton);
        EXPECT_FALSE(isOpen());
    };
    controller.setActions({QVariantMap{{QStringLiteral("id"), 1}, {QStringLiteral("text"), QStringLiteral("One")}}});
    controller.setPaletteOpen(true);
    check(
        [this] {
            return controller.paletteOpen();
        },
        "the command palette");

    QVariantMap dialog = scriptDialog("select");
    dialog.insert(QStringLiteral("items"),
                  QVariantList{QVariantMap{{QStringLiteral("id"), QStringLiteral("one")},
                                           {QStringLiteral("title"), QStringLiteral("One")}}});
    controller.setScriptDialog(dialog);
    check(
        [this] {
            return controller.scriptDialog().value(QStringLiteral("open")).toBool();
        },
        "the list of a script");
}

// The text of a paste is a TextArea, which has a menu of Qt when nothing replaces it.
TEST_F(ChromeScene, TheTextOfAPasteHasTheMenuOfTheDesign)
{
    controller.askPaste(QStringLiteral("one\ntwo"), 2, 10);
    ASSERT_TRUE(comes("PasteConfirm"));
    const QQuickItem* text = nullptr;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (item->inherits("QQuickTextArea"))
            text = item;
    });
    ASSERT_NE(text, nullptr);
    const QPointF at = text->mapToScene(QPointF(12, 14));
    click(at, at, Qt::RightButton);
    EXPECT_EQ(entries("Select all"), 1);
    key(Qt::Key_Escape);
    EXPECT_EQ(entries("Select all"), 0);
    EXPECT_TRUE(controller.pasteConfirmOpen()) << "Escape closes only the menu";
}

// The text size of the desktop can change while a menu is open.
TEST_F(ChromeScene, AnOpenMenuFollowsTheTextSize)
{
    const auto metrics = [this] {
        return engine.component().engine()->singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"),
                                                                        QStringLiteral("Metrics"));
    };
    ASSERT_NE(metrics(), nullptr);
    const auto restore = qScopeGuard([&metrics] {
        metrics()->setProperty("textScale", 1.0);
    });
    const auto open = [this] {
        const QVariantMap row{{QStringLiteral("id"), 1},
                              {QStringLiteral("title"), QStringLiteral("A command with a long name in the menu")},
                              {QStringLiteral("keys"), QStringList{QStringLiteral("Ctrl"), QStringLiteral("Shift")}},
                              {QStringLiteral("enabled"), true}};
        controller.openContextMenu({40, 40},
                                   {row,
                                    QVariantMap{{QStringLiteral("title"), QStringLiteral("More")},
                                                {QStringLiteral("enabled"), true},
                                                {QStringLiteral("items"), QVariantList{row}}}});
        settle();
    };
    open();
    const QQuickItem* const panel = shown(QStringLiteral("Surface"));
    ASSERT_NE(panel, nullptr);
    const qreal width = panel->width();
    key(Qt::Key_End);
    key(Qt::Key_Right);
    ASSERT_EQ(panels(), 2);
    // The keys stay in a prompt that a program opens over the menu.
    const auto keysIn = [this](const char* type) {
        for (const QQuickItem* item = window.activeFocusItem(); item; item = item->parentItem()) {
            if (typeName(item) == QLatin1String(type))
                return true;
        }
        return false;
    };
    EXPECT_TRUE(keysIn("ChromeContextMenu"));
    controller.askClipboard(QString(), QStringLiteral("vim"));
    settle();
    ASSERT_TRUE(keysIn("DialogCard"));
    metrics()->setProperty("textScale", 1.05);
    settle();
    EXPECT_TRUE(keysIn("DialogCard"));
    controller.answerClipboard(0);
    settle();
    EXPECT_TRUE(keysIn("ChromeContextMenu"));
    ASSERT_EQ(panels(), 1);
    key(Qt::Key_Right);
    ASSERT_EQ(panels(), 2);

    metrics()->setProperty("textScale", 1.15);
    settle();
    // The submenu was beside the narrow panel.
    EXPECT_EQ(panels(), 1);
    const qreal large = shown(QStringLiteral("Surface"))->width();
    EXPECT_GT(large, width);
    // A menu that opens now has the same width.
    controller.closeContextMenu();
    settle();
    open();
    EXPECT_EQ(shown(QStringLiteral("Surface"))->width(), large);
}

TEST_F(ChromeScene, AHeldKeyIsOneAnswerInAMenu)
{
    const QVariantMap inner{{QStringLiteral("id"), 7},
                            {QStringLiteral("title"), QStringLiteral("Inner")},
                            {QStringLiteral("enabled"), true}};
    const QVariantMap more{{QStringLiteral("title"), QStringLiteral("More")},
                           {QStringLiteral("enabled"), true},
                           {QStringLiteral("items"), QVariantList{inner}}};
    QList<int> chosen;
    QObject::connect(&controller, &ChromeController::menuItemActivated, &controller, [&chosen](int id) {
        chosen.append(id);
    });
    for (const Qt::Key held : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) {
        controller.openContextMenu({40, 40}, {more});
        settle();
        key(Qt::Key_Home);
        hold(held);
        EXPECT_EQ(panels(), 2) << held;
        EXPECT_TRUE(chosen.isEmpty()) << held;

        // A held Escape closes one level.
        hold(Qt::Key_Escape);
        EXPECT_EQ(panels(), 1) << held;
        EXPECT_TRUE(controller.contextMenuOpen()) << held;

        // The next press of the key chooses in the submenu.
        key(held);
        key(held);
        EXPECT_EQ(chosen, QList<int>{7}) << held;
        EXPECT_FALSE(controller.contextMenuOpen()) << held;
        chosen.clear();
        settle();
    }
}

TEST_F(ChromeScene, AHeldSpaceIsOneClickInTheRedactionBar)
{
    controller.setRedactionState(true, 5, 2, {QStringLiteral("one"), QStringLiteral("two")});
    controller.setRedactionBarOpen(true);
    settle();
    int toggles = 0;
    int removals = 0;
    QObject::connect(&controller, &ChromeController::redactionToggleRequested, &controller, [&toggles] {
        ++toggles;
    });
    QObject::connect(&controller, &ChromeController::temporaryRedactionPatternRemoved, &controller, [&removals] {
        ++removals;
    });
    for (const auto& [name, clicks] :
         {std::pair("redactionTogglePill", &toggles), std::pair("redactionTempChipRemove", &removals)}) {
        QQuickItem* button = nullptr;
        visitVisible(chrome, [&button, name](QQuickItem* item) {
            if (item->objectName() == QLatin1String(name))
                button = item;
        });
        ASSERT_NE(button, nullptr) << name;
        button->forceActiveFocus(Qt::TabFocusReason);
        ASSERT_EQ(window.activeFocusItem(), button) << name;
        hold(Qt::Key_Space);
        EXPECT_EQ(*clicks, 1) << name;
        // The field has the focus after a pattern goes. The key types nothing there.
        EXPECT_TRUE(controller.redactionDraft().isEmpty()) << name;
    }
}

TEST_F(ChromeScene, TheClipboardPromptShowsATextThatComesLater)
{
    controller.askClipboard(QString(), QStringLiteral("vim"));
    settle();
    const QQuickItem* const card = shown(QStringLiteral("DialogCard"));
    ASSERT_NE(card, nullptr);
    const qreal withoutText = card->height();
    const QString text = QStringLiteral("A program reads the clipboard.");
    controller.askClipboard(text, QStringLiteral("vim"));
    settle();
    EXPECT_GT(card->height(), withoutText);
    int texts = 0;
    visitVisible(chrome, [&](QQuickItem* item) {
        texts += item != card && item->property("text").toString() == text && item->height() > 0 ? 1 : 0;
    });
    EXPECT_EQ(texts, 1);
}

TEST_F(ChromeScene, TheActionsOfAnEntryOpenBesideTheList)
{
    openCase("ScriptSelect", controller);
    settle();
    EXPECT_EQ(panels(), 1);
    key(Qt::Key_Return);
    EXPECT_EQ(panels(), 2);
}

// With the animations of the desktop off, a tab and the strip are at their
// new places in the same turn of the event loop, with no spring.
TEST_F(ChromeScene, TheTabsMoveAtOnceWithoutAnimations)
{
    QObject* const motion = engine.component().engine()->singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"),
                                                                                     QStringLiteral("Motion"));
    ASSERT_NE(motion, nullptr);
    motion->setProperty("reduced", true);
    QStringList titles;
    for (int i = 0; i < 9; ++i)
        titles.append(QString::number(i));
    controller.setTabs(titles, 0, 36);
    settle();
    const QQuickItem* const bar = shown(QStringLiteral("TabBar"));
    ASSERT_NE(bar, nullptr);
    QQuickItem* strip = nullptr;
    QList<QQuickItem*> tabs;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (item->property("shownTitle").isValid())
            tabs.append(item);
        else if (item->property("contentX").isValid())
            strip = item;
    });
    ASSERT_NE(strip, nullptr);
    ASSERT_EQ(tabs.size(), 9);

    const qreal before = bar->property("tabStep").toReal();
    chrome->setWidth(2400);
    const qreal step = bar->property("tabStep").toReal();
    ASSERT_GT(step, before);
    for (const QQuickItem* tab : tabs)
        EXPECT_EQ(tab->x(), tab->property("index").toInt() * step);

    chrome->setWidth(600);
    controller.setTabs(titles, 8, 36);
    QCoreApplication::processEvents(); // the call that shows the current tab
    EXPECT_GT(strip->property("contentX").toReal(), 0);
    EXPECT_EQ(strip->property("contentX").toReal(), strip->property("contentWidth").toReal() - strip->width());
}

// Without tabs there is nothing to scroll to, and the first tabs must not slide
// in from the side. A press on a strip that still moves would drag a tab that is
// partly outside the window.
TEST_F(ChromeScene, TheFirstTabsDoNotSlideIn)
{
    // A scroll without its animation is at its end at once.
    QObject* const motion = engine.component().engine()->singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"),
                                                                                     QStringLiteral("Motion"));
    ASSERT_NE(motion, nullptr);
    motion->setProperty("reduced", true);
    controller.setTabs({}, 0, 36);
    settle();
    const QQuickItem* const strip = tabStrip();
    ASSERT_NE(strip, nullptr);
    EXPECT_EQ(strip->property("contentX").toReal(), 0);
    controller.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 0, 36);
    settle();
    EXPECT_EQ(strip->property("contentX").toReal(), 0);
}

// The strip gets wide enough for all tabs while it still scrolls to the last one.
TEST_F(ChromeScene, AScrollOfTheStripStopsAtItsTabs)
{
    chrome->setWidth(600);
    controller.setTabs(nineTabs(), 0, 36);
    settle();
    const QQuickItem* const strip = tabStrip();
    ASSERT_NE(strip, nullptr);
    ASSERT_EQ(strip->property("contentX").toReal(), 0);
    controller.setTabs(nineTabs(), 8, 36);
    ASSERT_TRUE(waitUntil([&] {
        return strip->property("contentX").toReal() > 0;
    }));
    chrome->setWidth(2400);
    waitForRest(strip);
    EXPECT_EQ(strip->property("contentX").toReal(), 0);
}

// The badge of an agent goes away and gives its room to the strip, which still
// scrolls. The bar keeps its width.
TEST_F(ChromeScene, AScrollOfTheStripStopsAtItsTabsWhenTheBadgeGoes)
{
    chrome->setWidth(600);
    controller.setAgentMarker(
        {{QStringLiteral("label"), QStringLiteral("Agent")}, {QStringLiteral("color"), QColor(Qt::blue)}});
    controller.setTabs(nineTabs(), 0, 36);
    settle();
    const QQuickItem* const strip = tabStrip();
    ASSERT_NE(strip, nullptr);
    const qreal before = strip->width();
    controller.setTabs(nineTabs(), 8, 36);
    ASSERT_TRUE(waitUntil([&] {
        return strip->property("contentX").toReal() > 0;
    }));
    controller.setAgentMarker({});
    settle();
    ASSERT_GT(strip->width(), before);
    waitForRest(strip);
    EXPECT_EQ(strip->property("contentX").toReal(), strip->property("contentWidth").toReal() - strip->width());
}

// The menu of the keyboard opens below the place where the tab stops, also
// when the strip only starts to scroll there.
TEST_F(ChromeScene, TheTabMenuOpensWhereTheTabStops)
{
    std::vector<qreal> places;
    QObject::connect(&controller, &ChromeController::tabMenuRequested, &controller, [&](int index, const QPointF& at) {
        EXPECT_EQ(index, 8);
        places.push_back(at.x());
    });
    chrome->setWidth(600);
    controller.setTabs(nineTabs(), 0, 36);
    settle();
    const QQuickItem* const strip = tabStrip();
    ASSERT_NE(strip, nullptr);
    controller.setTabs(nineTabs(), 8, 36);
    controller.requestTabMenu(8);
    const qreal end = strip->property("contentWidth").toReal() - strip->width();
    ASSERT_GT(end, 0);
    ASSERT_TRUE(waitUntil([&] {
        return strip->property("contentX").toReal() == end;
    })) << strip->property("contentX").toReal();
    controller.requestTabMenu(8);
    ASSERT_EQ(places.size(), 2U);
    EXPECT_NEAR(places[0], places[1], 0.01);
    const QQuickItem* const bar = shown(QStringLiteral("TabBar"));
    QQuickItem* tab = nullptr;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (item->property("shownTitle").toString() == QStringLiteral("8"))
            tab = item;
    });
    ASSERT_NE(tab, nullptr);
    EXPECT_TRUE(waitUntil([&] {
        return std::abs(tab->mapToItem(bar, QPointF(0, 0)).x() - places[1]) < 0.01;
    }));
}

// A tab that leaves the window goes on as the image of a system drag. The
// image has the look of the tab that the bar drew under the pointer.
TEST_F(ChromeScene, TheImageOfADraggedTabHasTheLookOfTheTab)
{
    QObject* const metrics = engine.component().engine()->singletonInstance<QObject*>(QStringLiteral("Phosphor.Design"),
                                                                                      QStringLiteral("Metrics"));
    ASSERT_NE(metrics, nullptr);
    QVariantMap look;
    QObject::connect(&controller, &ChromeController::tabDragRequested, &controller,
                     [&](int index, const QPointF&, const QVariantMap& dragged) {
                         EXPECT_EQ(index, 0);
                         look = dragged;
                     });
    controller.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 0, 36);
    for (const int corners : {0, 16}) {
        metrics->setProperty("corners", corners);
        settle();
        const auto drag = [&](const QPointF& at) {
            QMouseEvent move(QEvent::MouseMove, at, window.mapToGlobal(at), Qt::NoButton, Qt::LeftButton,
                             Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &move);
        };
        mouse(QEvent::MouseButtonPress, {60, 18}, Qt::LeftButton);
        drag({60, 100});
        auto* const ghost = chrome->findChild<QQuickItem*>(QStringLiteral("tabDragGhost"));
        ASSERT_NE(ghost, nullptr);
        ASSERT_TRUE(ghost->isVisible());
        const QSizeF size = ghost->size();
        look.clear();
        drag({60, window.height() + 10.0});
        mouse(QEvent::MouseButtonRelease, {60, window.height() + 10.0}, Qt::LeftButton);
        settle();

        EXPECT_EQ(look.value(QStringLiteral("title")).toString(), QStringLiteral("one"));
        EXPECT_EQ(look.value(QStringLiteral("radius")), metrics->property("radiusControl"));
        const QFont font = look.value(QStringLiteral("font")).value<QFont>();
        EXPECT_EQ(font.family(), metrics->property("fontUi").toString());
        EXPECT_EQ(font.pixelSize(), metrics->property("textLabel").toInt());
        QColor fill = look.value(QStringLiteral("fill")).value<QColor>();
        fill.setAlphaF(fill.alphaF() * float(look.value(QStringLiteral("opacity")).toReal()));

        const QImage image = tabDragImage(look, 2).toImage();
        EXPECT_EQ(image.size(), (size * 2).toSize());
        const QColor middle = image.pixelColor(image.width() / 2, image.height() / 2);
        EXPECT_NEAR(middle.red(), fill.red(), 2);
        EXPECT_NEAR(middle.green(), fill.green(), 2);
        EXPECT_NEAR(middle.blue(), fill.blue(), 2);
        EXPECT_NEAR(middle.alpha(), fill.alpha(), 1);
        EXPECT_EQ(image.pixelColor(1, 1).alpha() == 0, corners > 0) << corners;
    }
}

// The palette is near the top of the window, with the text of the current
// command below the list, and it fits in a low window.
TEST_F(ChromeScene, ThePaletteShowsWhatTheCurrentCommandDoes)
{
    const auto command = [](const char* title, const char* description) {
        return QVariantMap{{QStringLiteral("title"), QLatin1String(title)},
                           {QStringLiteral("text"), QLatin1String(title)},
                           {QStringLiteral("description"), QLatin1String(description)}};
    };
    controller.setActions({command("Deploy: Check", ""), command("Deploy: Status", "Shows the last deploy")});
    controller.setPaletteOpen(true);
    settle();
    const QQuickItem* const panel = shown(QStringLiteral("Surface"));
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(panel->y(), qRound(chrome->height() * 0.1));
    EXPECT_EQ(panel->width(), 520);
    const auto described = [&] {
        QString text;
        visitVisible(chrome, [&](QQuickItem* item) {
            if (item->objectName() == QLatin1String("description"))
                text = item->property("text").toString();
        });
        return text;
    };
    EXPECT_EQ(described(), QString());
    key(Qt::Key_Down);
    EXPECT_EQ(described(), QStringLiteral("Shows the last deploy"));

    chrome->setHeight(150);
    settle();
    EXPECT_GT(panel->height(), 0);
    EXPECT_LT(panel->y() + panel->height(), chrome->height());
}

// The list keeps its order, and Enter runs the command that the typed text means.
TEST_F(ChromeScene, ThePaletteMarksTheCommandThatTheTextMeans)
{
    QVariantList actions;
    const auto add = [&](const char* title, const char* name = "") {
        actions.append(QVariantMap{{QStringLiteral("id"), int(actions.size())},
                                   {QStringLiteral("title"), QString::fromUtf8(title)},
                                   {QStringLiteral("text"), QString::fromUtf8(title)},
                                   {QStringLiteral("name"), QString::fromUtf8(name)}});
    };
    add("Detach Tab to New Window");
    add("New Tab");
    add("Tab Color…");
    add("Tab");
    add("Close Tab");
    add("ci: Show the deploy log", "Show the deploy log");
    add("ci: Deploy to staging", "Deploy to staging");
    add("ci: Burn the CD", "Burn the CD");
    add("cd: Deploy", "Deploy");
    add("cd: Deploy to production", "Deploy to production");
    add("ci: Do not roll back now", "Do not roll back now");
    add("cd:  Roll  back … ", " Roll  back … ");
    controller.setActions(actions);
    controller.setPaletteOpen(true);
    settle();
    const QQuickItem* const palette = shown(QStringLiteral("Palette"));
    ASSERT_NE(palette, nullptr);
    const auto marked = [&] {
        const QVariantList rows = palette->property("model").toList();
        return rows.value(palette->property("current").toInt()).toMap().value(QStringLiteral("title")).toString();
    };
    const auto type = [&](const char* text) {
        controller.setPaletteOpen(false);
        settle();
        controller.setPaletteOpen(true);
        settle();
        for (const QChar c : QString::fromLatin1(text)) {
            QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
            QCoreApplication::sendEvent(&window, &press);
        }
        settle();
        return marked();
    };
    EXPECT_EQ(marked(), QStringLiteral("Detach Tab to New Window"));
    EXPECT_EQ(type("new tab"), QStringLiteral("New Tab"));
    EXPECT_EQ(type("tab"), QStringLiteral("Tab"));
    EXPECT_EQ(type("tab "), QStringLiteral("Tab"));
    EXPECT_EQ(type("tab color"), QStringLiteral("Tab Color…"));
    EXPECT_EQ(type("deploy"), QStringLiteral("cd: Deploy"));
    EXPECT_EQ(type("deploy t"), QStringLiteral("ci: Deploy to staging"));
    EXPECT_EQ(type("cd"), QStringLiteral("cd: Deploy"));
    // The spaces of a name do not count.
    EXPECT_EQ(type("roll back"), QStringLiteral("cd:  Roll  back … "));
    // No name starts so.
    EXPECT_EQ(type("log"), QStringLiteral("ci: Show the deploy log"));
    EXPECT_EQ(type("e"), QStringLiteral("Detach Tab to New Window"));

    // The arrow keys go on from the marked command.
    EXPECT_EQ(type("new tab"), QStringLiteral("New Tab"));
    key(Qt::Key_Up);
    EXPECT_EQ(marked(), QStringLiteral("Detach Tab to New Window"));
    key(Qt::Key_Down);
    EXPECT_EQ(marked(), QStringLiteral("New Tab"));
}

// Typing in the palette underlines the matched characters of each query word
// through Palette's default-on highlightQuery, preserves alignment across
// length-changing case folds, keeps plain text when empty, and escapes markup
// in titles.
TEST_F(ChromeScene, ThePaletteHighlightsMatchedCharacters)
{
    QVariantList actions;
    const auto add = [&](const char* title, const char* description = "") {
        actions.append(QVariantMap{{QStringLiteral("id"), int(actions.size())},
                                   {QStringLiteral("title"), QString::fromUtf8(title)},
                                   {QStringLiteral("text"), QString::fromUtf8(title)},
                                   {QStringLiteral("description"), QString::fromUtf8(description)}});
    };
    add("New Tab", "Opens a tab");
    add("Detach Tab to New Window");
    add("Copy & <b>keep</b>");
    add("\xC4\xB0nspect Tab"); // U+0130: toLowerCase() expands from 1 to 2 UTF-16 units.
    controller.setActions(actions);
    controller.setPaletteOpen(true);
    settle();

    const QQuickItem* const palette = shown(QStringLiteral("Palette"));
    ASSERT_NE(palette, nullptr);
    EXPECT_TRUE(palette->property("highlightQuery").toBool());

    const auto type = [&](const QString& text) {
        controller.setPaletteOpen(false);
        settle();
        controller.setPaletteOpen(true);
        settle();
        for (const QChar c : text) {
            QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(c));
            QCoreApplication::sendEvent(&window, &press);
        }
        settle();
    };
    const auto itemTexts = [&] {
        QList<const QQuickItem*> items;
        visitVisible(chrome, [&](QQuickItem* item) {
            if (item->objectName() == QLatin1String("itemText"))
                items.append(item);
        });
        std::sort(items.begin(), items.end(), [](const QQuickItem* a, const QQuickItem* b) {
            return a->mapToScene(QPointF()).y() < b->mapToScene(QPointF()).y();
        });
        return items;
    };
    const auto expectNoExplicitMarks = [&] {
        for (const QVariant& entry : palette->property("model").toList())
            EXPECT_FALSE(entry.toMap().contains(QStringLiteral("marks")));
    };

    // Empty and whitespace-only queries produce no marks and stay PlainText.
    for (const QString& blank : {QString(), QStringLiteral("   ")}) {
        if (!blank.isEmpty())
            type(blank);
        EXPECT_EQ(palette->property("query").toString(), blank);
        const QList<const QQuickItem*> labels = itemTexts();
        ASSERT_EQ(labels.size(), 4);
        for (const QQuickItem* label : labels) {
            EXPECT_EQ(label->property("textFormat").toInt(), int(Qt::PlainText));
            EXPECT_FALSE(label->property("text").toString().contains(QLatin1String("<u>")));
        }
        expectNoExplicitMarks();
    }

    // Single-word case-insensitive query highlights matched characters, including
    // titles whose case fold changes UTF-16 length (U+0130 "İnspect Tab").
    type(QStringLiteral("TAB"));
    expectNoExplicitMarks();
    {
        const QList<const QQuickItem*> labels = itemTexts();
        ASSERT_EQ(labels.size(), 3);
        EXPECT_NE(labels[0]->property("textFormat").toInt(), int(Qt::PlainText));
        const QString marked = labels[0]->property("text").toString();
        EXPECT_TRUE(marked.startsWith(QLatin1String("New&nbsp;<u><font color=\""))) << marked.toStdString();
        EXPECT_TRUE(marked.endsWith(QLatin1String(">Tab</font></u>"))) << marked.toStdString();

        EXPECT_NE(labels[1]->property("textFormat").toInt(), int(Qt::PlainText));
        const QString detach = labels[1]->property("text").toString();
        EXPECT_TRUE(detach.startsWith(QLatin1String("Detach&nbsp;<u><font color=\""))) << detach.toStdString();
        EXPECT_TRUE(detach.endsWith(QLatin1String(">Tab</font></u>&nbsp;to&nbsp;New&nbsp;Window")))
            << detach.toStdString();

        EXPECT_NE(labels[2]->property("textFormat").toInt(), int(Qt::PlainText));
        const QString dotted = labels[2]->property("text").toString();
        EXPECT_TRUE(dotted.startsWith(QString::fromUtf8("\xC4\xB0nspect&nbsp;<u><font color=\"")))
            << dotted.toStdString();
        EXPECT_TRUE(dotted.endsWith(QLatin1String(">Tab</font></u>"))) << dotted.toStdString();
    }

    // Multi-word out-of-order query highlights every word and deduplicates overlaps.
    type(QStringLiteral("tab new ew"));
    expectNoExplicitMarks();
    {
        const QList<const QQuickItem*> labels = itemTexts();
        ASSERT_EQ(labels.size(), 2);
        const QString marked = labels[0]->property("text").toString();
        EXPECT_NE(labels[0]->property("textFormat").toInt(), int(Qt::PlainText));
        EXPECT_TRUE(marked.startsWith(QLatin1String("<u><font color=\""))) << marked.toStdString();
        EXPECT_TRUE(marked.contains(QLatin1String(">New</font></u>&nbsp;<u><font color=\""))) << marked.toStdString();
        EXPECT_TRUE(marked.endsWith(QLatin1String(">Tab</font></u>"))) << marked.toStdString();

        const QString detach = labels[1]->property("text").toString();
        EXPECT_NE(labels[1]->property("textFormat").toInt(), int(Qt::PlainText));
        EXPECT_TRUE(detach.startsWith(QLatin1String("Detach&nbsp;<u><font color=\""))) << detach.toStdString();
        EXPECT_TRUE(detach.contains(QLatin1String(">Tab</font></u>&nbsp;to&nbsp;<u><font color=\"")))
            << detach.toStdString();
        EXPECT_TRUE(detach.endsWith(QLatin1String(">New</font></u>&nbsp;Window"))) << detach.toStdString();
    }

    // Markup in a matched title is escaped around the underlined match.
    type(QStringLiteral("keep"));
    expectNoExplicitMarks();
    {
        const QList<const QQuickItem*> labels = itemTexts();
        ASSERT_EQ(labels.size(), 1);
        const QString marked = labels[0]->property("text").toString();
        EXPECT_NE(labels[0]->property("textFormat").toInt(), int(Qt::PlainText));
        EXPECT_TRUE(marked.startsWith(QLatin1String("Copy&nbsp;&amp;&nbsp;&lt;b&gt;<u><font color=\"")))
            << marked.toStdString();
        EXPECT_TRUE(marked.endsWith(QLatin1String(">keep</font></u>&lt;/b&gt;"))) << marked.toStdString();
    }

    // Clearing the query in place drops highlights without mutating controller.actions.
    for (int i = 0; i < 4; ++i) {
        QKeyEvent backspace(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &backspace);
    }
    settle();
    EXPECT_TRUE(palette->property("query").toString().isEmpty());
    {
        const QList<const QQuickItem*> labels = itemTexts();
        ASSERT_EQ(labels.size(), 4);
        for (const QQuickItem* label : labels) {
            EXPECT_EQ(label->property("textFormat").toInt(), int(Qt::PlainText));
            EXPECT_FALSE(label->property("text").toString().contains(QLatin1String("<u>")));
        }
        expectNoExplicitMarks();
        for (const QVariant& entry : controller.actions()) {
            EXPECT_FALSE(entry.toMap().contains(QStringLiteral("marks")));
        }
    }
}

TEST_F(ChromeScene, FlushTabsExtendToTopEdgeWhenDecorationsHidden)
{
    controller.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 0, 36);
    controller.setDecorations(false);
    settle();

    const QQuickItem* const bar = shown(QStringLiteral("TabBar"));
    ASSERT_NE(bar, nullptr);
    EXPECT_TRUE(bar->property("flush").toBool());
    EXPECT_DOUBLE_EQ(bar->property("tabGap").toReal(), 0.0);
    EXPECT_DOUBLE_EQ(bar->property("tabHeight").toReal(), bar->height());

    QList<QQuickItem*> tabs;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (item->property("shownTitle").isValid())
            tabs.append(item);
    });
    ASSERT_EQ(tabs.size(), 2);

    // First tab starts flush at (0, 0) for top-left Fitts' Law targeting, and
    // both tabs extend flush to y = 0.
    EXPECT_DOUBLE_EQ(tabs[0]->mapToScene(QPointF(0, 0)).x(), 0.0);
    EXPECT_DOUBLE_EQ(tabs[0]->mapToScene(QPointF(0, 0)).y(), 0.0);
    for (QQuickItem* tab : tabs) {
        EXPECT_DOUBLE_EQ(tab->mapToScene(QPointF(0, 0)).y(), 0.0);
        EXPECT_DOUBLE_EQ(tab->height(), bar->height());
        const auto* bg = tab->findChild<QQuickItem*>(QStringLiteral("tabBackground"));
        ASSERT_NE(bg, nullptr);
        EXPECT_DOUBLE_EQ(bg->property("radius").toReal(), 0.0);
    }

    // Active tab shows the flush top accent marker at y = 0; inactive tab hides it.
    const auto* activeMarker = tabs[0]->findChild<QQuickItem*>(QStringLiteral("flushActiveMarker"));
    const auto* inactiveMarker = tabs[1]->findChild<QQuickItem*>(QStringLiteral("flushActiveMarker"));
    ASSERT_NE(activeMarker, nullptr);
    ASSERT_NE(inactiveMarker, nullptr);
    EXPECT_TRUE(activeMarker->isVisible());
    EXPECT_DOUBLE_EQ(activeMarker->mapToScene(QPointF(0, 0)).y(), 0.0);
    EXPECT_FALSE(inactiveMarker->isVisible());

    // Clicking the very top edge (y = 0) of the second tab activates it.
    int activated = -1;
    QObject::connect(&controller, &ChromeController::activateTabRequested, &controller, [&](int index) {
        activated = index;
    });
    const QPointF topEdge = tabs[1]->mapToScene(QPointF(tabs[1]->width() / 2, 0.5));
    EXPECT_LT(topEdge.y(), 1.0);
    click(topEdge, topEdge, Qt::LeftButton);
    EXPECT_EQ(activated, 1);

    // Switching to tab 1 and clicking the top-left corner (0.5, 0.5) hits tab 0.
    controller.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 1, 36);
    settle();
    activated = -1;
    click(QPointF(0.5, 0.5), QPointF(0.5, 0.5), Qt::LeftButton);
    EXPECT_EQ(activated, 0);

    // Restoring window decorations hides flush markers, restores rounded tabs,
    // and restores the left-edge inset.
    controller.setDecorations(true);
    settle();
    EXPECT_FALSE(bar->property("flush").toBool());
    EXPECT_FALSE(activeMarker->isVisible());
    EXPECT_GT(bar->property("tabGap").toReal(), 0.0);
    EXPECT_GT(tabs[0]->mapToScene(QPointF(0, 0)).x(), 0.0);
}

TEST_F(ChromeScene, MaximizedPaneTabChipShowsOnlyWhenZoomedWithMultiplePanes)
{
    controller.setTabs({QStringLiteral("zoomed-multi"), QStringLiteral("normal-multi"), QStringLiteral("zoomed-one")},
                       0, 36);
    controller.setTabPanes({QVariantMap{{QStringLiteral("count"), 3}, {QStringLiteral("zoomed"), true}},
                            QVariantMap{{QStringLiteral("count"), 3}, {QStringLiteral("zoomed"), false}},
                            QVariantMap{{QStringLiteral("count"), 1}, {QStringLiteral("zoomed"), true}}});
    settle();

    QList<QQuickItem*> tabs;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (item->property("shownTitle").isValid())
            tabs.append(item);
    });
    ASSERT_EQ(tabs.size(), 3);

    const auto* chip0 = tabs[0]->findChild<QQuickItem*>(QStringLiteral("paneZoomChip"));
    const auto* chip1 = tabs[1]->findChild<QQuickItem*>(QStringLiteral("paneZoomChip"));
    const auto* chip2 = tabs[2]->findChild<QQuickItem*>(QStringLiteral("paneZoomChip"));
    ASSERT_NE(chip0, nullptr);
    ASSERT_NE(chip1, nullptr);
    ASSERT_NE(chip2, nullptr);
    EXPECT_TRUE(chip0->isVisible());
    EXPECT_FALSE(chip1->isVisible());
    EXPECT_FALSE(chip2->isVisible());
    EXPECT_EQ(chip0->property("paneCount").toInt(), 3);
}

// The text that the window gives for a status starts with the state, so the words of the mark would say it twice.
TEST_F(ChromeScene, AScreenReaderGetsTheStateOfAProgramOnce)
{
    controller.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 0, 36);
    const auto description = [this](const char* state, const QString& text) {
        controller.setTabStatus({QVariantMap{{QStringLiteral("state"), QLatin1String(state)},
                                             {QStringLiteral("progress"), 40},
                                             {QStringLiteral("text"), text}},
                                 QVariantMap{}});
        settle();
        const QQuickItem* const mark = shown(QStringLiteral("StatusIndicator"));
        return mark ? mark->property("description").toString() : QString();
    };
    for (const auto& [state, text] : {std::pair{"working", QStringLiteral("Working, 40%: Builds (cmake)")},
                                      {"blocked", QStringLiteral("Needs permission")},
                                      {"done", QStringLiteral("Done: 3 tests")},
                                      {"error", QStringLiteral("Failed")}})
        EXPECT_EQ(description(state, text), text);
    // A status without a text still has words.
    EXPECT_EQ(description("working", {}), QStringLiteral("Working, 40 percent"));
    EXPECT_EQ(description("blocked", {}), QStringLiteral("Waiting for input"));
    EXPECT_EQ(description("done", {}), QStringLiteral("Done"));
    EXPECT_EQ(description("error", {}), QStringLiteral("Failed"));
}

// Russian has a form for 2 to 4, and another one for 5.
TEST_F(ChromeScene, TheProgressForScreenReadersHasTheFormOfItsNumber)
{
    controller.setTabs({QStringLiteral("one"), QStringLiteral("two")}, 0, 36);
    const auto description = [this](int progress) {
        controller.setTabStatus(
            {QVariantMap{{QStringLiteral("state"), QStringLiteral("working")}, {QStringLiteral("progress"), progress}},
             QVariantMap{}});
        settle();
        const QQuickItem* const mark = shown(QStringLiteral("StatusIndicator"));
        return mark ? mark->property("description").toString() : QString();
    };
    EXPECT_EQ(description(1), QStringLiteral("Working, 1 percent"));
    EXPECT_EQ(description(40), QStringLiteral("Working, 40 percent"));
    const PluralForms forms("StatusIndicator");
    EXPECT_EQ(description(3), QStringLiteral("few: Working, 3 percent"));
    EXPECT_EQ(description(5), QStringLiteral("many: Working, 5 percent"));
}

// Polish has a form for 2 to 4, and another one for 5.
TEST_F(ChromeScene, EachCountHasTheFormOfItsNumber)
{
    const auto shows = [this](const QString& text) {
        bool found = false;
        visitVisible(chrome, [&](QQuickItem* item) {
            found = found || item->property("text").toString() == text;
        });
        return found;
    };
    controller.setTabs({QStringLiteral("shell"), QStringLiteral("logs")}, 0, 36);
    const auto show = [this](int count) {
        controller.setTabPanes({QVariantMap{{QStringLiteral("count"), count}, {QStringLiteral("zoomed"), true}}, {}});
        controller.setPaneHeaders({QVariantMap{{QStringLiteral("id"), 11},
                                               {QStringLiteral("x"), 0.0},
                                               {QStringLiteral("y"), 36.0},
                                               {QStringLiteral("width"), 700.0},
                                               {QStringLiteral("height"), 30.0},
                                               {QStringLiteral("title"), QStringLiteral("build")},
                                               {QStringLiteral("zoomed"), true},
                                               {QStringLiteral("splitTotal"), count}}});
        settle();
    };
    show(6);
    EXPECT_TRUE(shows(QStringLiteral("6 panes")));
    EXPECT_TRUE(shows(QStringLiteral("Maximized · 6 panes")));
    {
        const PluralForms forms("TabBar");
        show(3);
        EXPECT_TRUE(shows(QStringLiteral("few: 3 panes")));
        show(5);
        EXPECT_TRUE(shows(QStringLiteral("many: 5 panes")));
    }
    {
        const PluralForms forms("PaneHeaderBar");
        show(3);
        EXPECT_TRUE(shows(QStringLiteral("few: Maximized · 3 panes")));
        show(5);
        EXPECT_TRUE(shows(QStringLiteral("many: Maximized · 5 panes")));
    }

    const QStringList two{QStringLiteral("a"), QStringLiteral("b")};
    controller.setRedactionState(true, 6, 6, two);
    controller.setRedactionBarOpen(true);
    settle();
    const auto* const bar = chrome->findChild<QQuickItem*>(QStringLiteral("redactionBar"));
    ASSERT_NE(bar, nullptr);
    const auto summary = [bar] {
        return bar->property("_summaryText").toString();
    };
    EXPECT_EQ(summary(), QStringLiteral("6 presets · 6 saved · 2 temporary"));
    {
        const PluralForms forms("RedactionBar");
        controller.setRedactionState(true, 3, 5, {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
        EXPECT_EQ(summary(), QStringLiteral("few: 3 presets · many: 5 saved · few: 3 temporary"));
        chrome->setWidth(600);
        settle();
        EXPECT_EQ(summary(), QStringLiteral("many: 11 rules"));
        controller.setRedactionState(true, 3, 0, {});
        EXPECT_EQ(summary(), QStringLiteral("few: 3 rules"));
    }
    controller.setRedactionBarOpen(false);
    chrome->setWidth(900);

    const PluralForms forms("PasteConfirm");
    controller.askPaste(QStringLiteral("a\nb\nc"), 3, 5);
    ASSERT_TRUE(comes("PasteConfirm"));
    EXPECT_TRUE(shows(QStringLiteral("few: Paste 3 lines?")));
    EXPECT_TRUE(shows(QStringLiteral("many: The preview leaves out 5 more bytes.")));
}

TEST_F(ChromeScene, PaneZoomChipStaysWithinTabBesideContextAndCloseAtMinWidth)
{
    // Narrow the bar so each tab hits minTab (110 px) with context chip,
    // zoomed pane chip and active close button all visible together.
    QStringList titles;
    QVariantList contexts;
    QVariantList panes;
    for (int i = 0; i < 8; ++i) {
        titles.append(QStringLiteral("build-tab-%1").arg(i));
        contexts.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("deploy@prod")},
                                    {QStringLiteral("kind"), QStringLiteral("remote")}});
        panes.append(QVariantMap{{QStringLiteral("count"), 4}, {QStringLiteral("zoomed"), true}});
    }
    chrome->setWidth(600);
    controller.setTabs(titles, 0, 36);
    controller.setTabContexts(contexts);
    controller.setTabPanes(panes);
    settle();

    QQuickItem* activeTab = nullptr;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (item->property("shownTitle").isValid() && item->property("current").toBool())
            activeTab = item;
    });
    ASSERT_NE(activeTab, nullptr);
    EXPECT_DOUBLE_EQ(activeTab->width(), 110.0);
    EXPECT_TRUE(activeTab->clip());

    const auto* paneChip = activeTab->findChild<QQuickItem*>(QStringLiteral("paneZoomChip"));
    const auto* closeBtn = activeTab->findChild<QQuickItem*>(QStringLiteral("close"));
    ASSERT_NE(paneChip, nullptr);
    ASSERT_NE(closeBtn, nullptr);
    EXPECT_TRUE(paneChip->isVisible());
    EXPECT_TRUE(closeBtn->isVisible());
    EXPECT_LE(paneChip->x() + paneChip->width(), closeBtn->x());
    EXPECT_LE(paneChip->x() + paneChip->width(), activeTab->width());
}

TEST_F(ChromeScene, ConfirmPromptShowsStructuredProcessesList)
{
    controller.askConfirm(
        QStringLiteral("Close this pane?"),
        QStringLiteral("cmake is still running in this pane. The other 2 panes in this tab stay open."),
        QStringLiteral("Close pane"), QString(),
        {QVariantMap{{QStringLiteral("command"), QStringLiteral("cmake")},
                     {QStringLiteral("detail"), QStringLiteral("~/code · Running")},
                     {QStringLiteral("status"), QStringLiteral("working")},
                     {QStringLiteral("active"), true}}});
    ASSERT_TRUE(comes("ConfirmPrompt"));
    const QQuickItem* const card = shown(QStringLiteral("DialogCard"));
    ASSERT_NE(card, nullptr);
    EXPECT_DOUBLE_EQ(card->width(), 460.0);
    const auto* processesBox = chrome->findChild<QQuickItem*>(QStringLiteral("confirmProcesses"));
    ASSERT_NE(processesBox, nullptr);
    EXPECT_TRUE(processesBox->isVisible());
    EXPECT_GT(processesBox->height(), 0.0);

    // Without processes, the box hides and standard width is restored.
    controller.askConfirm(QStringLiteral("Open this link?"), QStringLiteral("The link opens."), QStringLiteral("Open"),
                          QStringLiteral("https://example.com"));
    settle();
    EXPECT_DOUBLE_EQ(card->width(), 440.0);
    EXPECT_FALSE(processesBox->isVisible());
}

TEST_F(ChromeScene, TheThirdActionOfAQuestionAnswersIt)
{
    int answered = 0;
    int extraAnswered = 0;
    QObject::connect(&controller, &ChromeController::confirmAnswered, chrome, [&answered] {
        ++answered;
    });
    QObject::connect(&controller, &ChromeController::confirmExtraAnswered, chrome, [&extraAnswered] {
        ++extraAnswered;
    });
    controller.askConfirm(QStringLiteral("Turn on Tool?"), QStringLiteral("It runs programs."),
                          QStringLiteral("Turn On"), {}, {}, QStringLiteral("Turn Off"));
    ASSERT_TRUE(comes("ConfirmPrompt"));
    QQuickItem* const card = shown(QStringLiteral("DialogCard"));
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->property("extraText"), QVariant(QStringLiteral("Turn Off")));
    ASSERT_TRUE(QMetaObject::invokeMethod(card, "extraClicked"));
    EXPECT_FALSE(controller.confirmPromptOpen());
    EXPECT_EQ(extraAnswered, 1);
    EXPECT_EQ(answered, 0);
}

// A new QML file of the chrome needs a case above that shows it.
TEST_F(ChromeScene, PaneHeaderBarDisplaysMetadataChipsActionsAndWantsPointer)
{
    controller.setPaneHeaders(
        {QVariantMap{{QStringLiteral("id"), 11},
                     {QStringLiteral("x"), 0.0},
                     {QStringLiteral("y"), 0.0},
                     {QStringLiteral("width"), 440.0},
                     {QStringLiteral("height"), 30.0},
                     {QStringLiteral("title"), QStringLiteral("cmake build")},
                     {QStringLiteral("detail"), QStringLiteral("~/Projects/phosphor-works/Afterglow")},
                     {QStringLiteral("context"), QStringLiteral("prod")},
                     {QStringLiteral("contextKind"), QStringLiteral("remote")},
                     {QStringLiteral("focused"), true},
                     {QStringLiteral("zoomed"), true},
                     {QStringLiteral("splitTotal"), 3},
                     {QStringLiteral("canPromote"), true},
                     {QStringLiteral("canDetach"), true}},
         QVariantMap{{QStringLiteral("id"), 12},
                     {QStringLiteral("x"), 440.0},
                     {QStringLiteral("y"), 0.0},
                     {QStringLiteral("width"), 360.0},
                     {QStringLiteral("height"), 30.0},
                     {QStringLiteral("title"), QStringLiteral("single")},
                     {QStringLiteral("detail"), QStringLiteral("~/tmp")},
                     {QStringLiteral("focused"), false},
                     {QStringLiteral("zoomed"), false},
                     {QStringLiteral("splitTotal"), 1},
                     {QStringLiteral("canPromote"), false},
                     {QStringLiteral("canDetach"), false}}});
    settle();

    QList<QQuickItem*> headers;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (typeName(item) == QLatin1String("PaneHeaderBar"))
            headers.append(item);
    });
    ASSERT_EQ(headers.size(), 2);

    // Active header shows active accent marker, context chip, maximized chip, and all 5 actions.
    auto* activeMarker = headers[0]->findChild<QQuickItem*>(QStringLiteral("paneHeaderActiveMarker"));
    auto* contextChip = headers[0]->findChild<QQuickItem*>(QStringLiteral("paneHeaderContextChip"));
    auto* maxChip = headers[0]->findChild<QQuickItem*>(QStringLiteral("paneHeaderMaxChip"));
    auto* zoomBtn0 = headers[0]->findChild<QQuickItem*>(QStringLiteral("paneToggleZoom"));
    auto* promoteBtn0 = headers[0]->findChild<QQuickItem*>(QStringLiteral("panePromoteTab"));
    ASSERT_NE(activeMarker, nullptr);
    ASSERT_NE(contextChip, nullptr);
    ASSERT_NE(maxChip, nullptr);
    ASSERT_NE(zoomBtn0, nullptr);
    ASSERT_NE(promoteBtn0, nullptr);
    EXPECT_TRUE(activeMarker->isVisible());
    EXPECT_TRUE(contextChip->isVisible());
    EXPECT_TRUE(maxChip->isVisible());
    EXPECT_TRUE(zoomBtn0->isVisible());
    EXPECT_TRUE(promoteBtn0->isVisible());

    // Inactive single-pane header hides active marker, zoom, promote, and disables detach.
    auto* inactiveMarker = headers[1]->findChild<QQuickItem*>(QStringLiteral("paneHeaderActiveMarker"));
    auto* zoomBtn1 = headers[1]->findChild<QQuickItem*>(QStringLiteral("paneToggleZoom"));
    auto* promoteBtn1 = headers[1]->findChild<QQuickItem*>(QStringLiteral("panePromoteTab"));
    auto* detachBtn1 = headers[1]->findChild<QQuickItem*>(QStringLiteral("paneDetachWindow"));
    ASSERT_NE(inactiveMarker, nullptr);
    ASSERT_NE(zoomBtn1, nullptr);
    ASSERT_NE(promoteBtn1, nullptr);
    ASSERT_NE(detachBtn1, nullptr);
    EXPECT_FALSE(inactiveMarker->isVisible());
    EXPECT_FALSE(zoomBtn1->isVisible());
    EXPECT_FALSE(promoteBtn1->isVisible());
    EXPECT_FALSE(detachBtn1->isEnabled());

    // Chrome.wantsPointer returns true over any header bar and false below it.
    const auto wants = [&](double x, double y, bool wheel = false) {
        bool result = false;
        QMetaObject::invokeMethod(chrome, "wantsPointer", Q_RETURN_ARG(bool, result), Q_ARG(double, x),
                                  Q_ARG(double, y), Q_ARG(bool, wheel));
        return result;
    };
    EXPECT_TRUE(wants(50.0, 15.0));
    EXPECT_TRUE(wants(500.0, 15.0, true));
    EXPECT_FALSE(wants(50.0, 45.0));

    // Clicking the header focuses; double-clicking renames; clicking action buttons fires paneAction.
    quint32 focusedId = 0;
    quint32 renamedId = 0;
    QPair<quint32, QString> ranAction;
    QObject::connect(&controller, &ChromeController::focusPaneRequested, &controller, [&](quint32 id) {
        focusedId = id;
    });
    QObject::connect(&controller, &ChromeController::renamePaneRequested, &controller, [&](quint32 id) {
        renamedId = id;
    });
    QObject::connect(&controller, &ChromeController::paneActionRequested, &controller,
                     [&](quint32 id, const QString& action) {
                         ranAction = {id, action};
                     });

    click({60, 15}, {60, 15}, Qt::LeftButton);
    EXPECT_EQ(focusedId, 11u);
    click({60, 15}, {60, 15}, Qt::LeftButton);
    EXPECT_EQ(renamedId, 11u);

    auto* splitBtn = headers[0]->findChild<QQuickItem*>(QStringLiteral("paneSplitAuto"));
    ASSERT_NE(splitBtn, nullptr);
    const QPointF splitCenter = splitBtn->mapToScene(QPointF(splitBtn->width() / 2.0, splitBtn->height() / 2.0));
    click(splitCenter, splitCenter, Qt::LeftButton);
    EXPECT_EQ(ranAction.first, 11u);
    EXPECT_EQ(ranAction.second, QStringLiteral("split_auto"));

    // Dragging a header past startDragDistance emits paneDragRequested.
    quint32 draggedId = 0;
    QObject::connect(&controller, &ChromeController::paneDragRequested, &controller,
                     [&](quint32 id, const QPointF&, const QVariantMap&) {
                         draggedId = id;
                     });
    mouse(QEvent::MouseButtonPress, {480, 15}, Qt::LeftButton);
    QMouseEvent move(QEvent::MouseMove, QPointF(540, 40), window.mapToGlobal(QPointF(540, 40)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &move);
    mouse(QEvent::MouseButtonRelease, {540, 40}, Qt::LeftButton);
    EXPECT_EQ(draggedId, 12u);

    // Narrow-width layout (240 px and 140 px) with title, detail, long context, and zoomed chip
    // never yields negative metadata width, never starves the title, and keeps actions from overlapping
    // the active marker.
    for (const double narrowWidth : {240.0, 140.0}) {
        controller.setPaneHeaders(
            {QVariantMap{{QStringLiteral("id"), 21},
                         {QStringLiteral("x"), 0.0},
                         {QStringLiteral("y"), 0.0},
                         {QStringLiteral("width"), narrowWidth},
                         {QStringLiteral("height"), 30.0},
                         {QStringLiteral("title"), QStringLiteral("long-running-build-task")},
                         {QStringLiteral("detail"), QStringLiteral("~/Projects/phosphor-works/Afterglow")},
                         {QStringLiteral("context"), QStringLiteral("deploy@production-cluster-eu-west-1")},
                         {QStringLiteral("contextKind"), QStringLiteral("remote")},
                         {QStringLiteral("focused"), true},
                         {QStringLiteral("zoomed"), true},
                         {QStringLiteral("splitTotal"), 3},
                         {QStringLiteral("canPromote"), true},
                         {QStringLiteral("canDetach"), true}}});
        settle();

        QList<QQuickItem*> narrowHeaders;
        visitVisible(chrome, [&](QQuickItem* item) {
            if (typeName(item) == QLatin1String("PaneHeaderBar"))
                narrowHeaders.append(item);
        });
        ASSERT_EQ(narrowHeaders.size(), 1) << narrowWidth;
        auto* h = narrowHeaders[0];
        auto* marker = h->findChild<QQuickItem*>(QStringLiteral("paneHeaderActiveMarker"));
        auto* metaRow = h->findChild<QQuickItem*>(QStringLiteral("paneHeaderMetaRow"));
        auto* actionsHost = h->findChild<QQuickItem*>(QStringLiteral("paneHeaderActionsHost"));
        auto* titleItem = h->findChild<QQuickItem*>(QStringLiteral("paneHeaderTitle"));
        auto* detailItem = h->findChild<QQuickItem*>(QStringLiteral("paneHeaderDetail"));
        auto* ctxChip = h->findChild<QQuickItem*>(QStringLiteral("paneHeaderContextChip"));
        auto* maxChipItem = h->findChild<QQuickItem*>(QStringLiteral("paneHeaderMaxChip"));
        ASSERT_NE(marker, nullptr);
        ASSERT_NE(metaRow, nullptr);
        ASSERT_NE(actionsHost, nullptr);
        ASSERT_NE(titleItem, nullptr);
        ASSERT_NE(detailItem, nullptr);
        ASSERT_NE(ctxChip, nullptr);
        ASSERT_NE(maxChipItem, nullptr);

        EXPECT_GE(metaRow->width(), 0.0) << narrowWidth;
        EXPECT_EQ(metaRow->isVisible(), metaRow->width() > 0.0) << narrowWidth;
        if (metaRow->width() > 0.0) {
            EXPECT_LE(metaRow->x() + metaRow->width(), actionsHost->x() + 0.5) << narrowWidth;
        }
        EXPECT_GE(actionsHost->x(), marker->x() + marker->width()) << narrowWidth;
        EXPECT_LE(actionsHost->x() + actionsHost->width(), h->width() + 0.5) << narrowWidth;
        if (narrowWidth >= 240.0) {
            EXPECT_GT(titleItem->width(), 0.0);
            if (ctxChip->isVisible() || maxChipItem->isVisible()) {
                EXPECT_GE(titleItem->width(), 48.0);
            }
        } else {
            EXPECT_FALSE(ctxChip->isVisible());
            EXPECT_FALSE(maxChipItem->isVisible());
            EXPECT_FALSE(detailItem->isVisible());
        }
    }
}

TEST_F(ChromeScene, PaneDropPreviewAndDragSourceOverlaysRenderCleanly)
{
    controller.setPaneDropPreview({{QStringLiteral("visible"), true},
                                   {QStringLiteral("x"), 200.0},
                                   {QStringLiteral("y"), 36.0},
                                   {QStringLiteral("width"), 300.0},
                                   {QStringLiteral("height"), 240.0},
                                   {QStringLiteral("zone"), QStringLiteral("right")},
                                   {QStringLiteral("icon"), QStringLiteral("paneRight")},
                                   {QStringLiteral("label"), QStringLiteral("Dock right")}});
    controller.setPaneDragSource({{QStringLiteral("visible"), true},
                                  {QStringLiteral("x"), 0.0},
                                  {QStringLiteral("y"), 36.0},
                                  {QStringLiteral("width"), 320.0},
                                  {QStringLiteral("height"), 240.0},
                                  {QStringLiteral("showDetachHint"), true}});
    settle();

    auto* preview = chrome->findChild<QQuickItem*>(QStringLiteral("paneDropPreview"));
    auto* previewLabel = chrome->findChild<QQuickItem*>(QStringLiteral("paneDropPreviewLabel"));
    auto* dragSource = chrome->findChild<QQuickItem*>(QStringLiteral("paneDragSource"));
    auto* detachCard = chrome->findChild<QQuickItem*>(QStringLiteral("paneDetachHintCard"));
    ASSERT_NE(preview, nullptr);
    ASSERT_NE(previewLabel, nullptr);
    ASSERT_NE(dragSource, nullptr);
    ASSERT_NE(detachCard, nullptr);
    EXPECT_TRUE(preview->isVisible());
    EXPECT_EQ(previewLabel->property("text").toString(), QStringLiteral("Dock right"));
    EXPECT_TRUE(dragSource->isVisible());
    EXPECT_TRUE(detachCard->isVisible());

    controller.setPaneDropPreview({});
    controller.setPaneDragSource({});
    settle();
    EXPECT_FALSE(preview->isVisible());
    EXPECT_FALSE(dragSource->isVisible());
}

TEST_F(ChromeScene, TabBarDropIndicatorAndLocalNonCurrentTabDrag)
{
    controller.setTabs({QStringLiteral("first"), QStringLiteral("second"), QStringLiteral("third")}, 0, 36);
    controller.setTabPanes({QVariantMap{{QStringLiteral("count"), 1}, {QStringLiteral("zoomed"), false}},
                            QVariantMap{{QStringLiteral("count"), 1}, {QStringLiteral("zoomed"), false}},
                            QVariantMap{{QStringLiteral("count"), 2}, {QStringLiteral("zoomed"), false}}});
    settle();

    auto* indicator = chrome->findChild<QQuickItem*>(QStringLiteral("tabDropIndicator"));
    ASSERT_NE(indicator, nullptr);
    EXPECT_FALSE(indicator->isVisible());

    // Setting tabDropIndex shows the indicator and advances its x across slots 0..3.
    qreal prevX = -1.0;
    for (int slot = 0; slot <= 3; ++slot) {
        controller.setTabDropIndex(slot);
        settle();
        EXPECT_TRUE(indicator->isVisible());
        EXPECT_GT(indicator->x(), prevX) << slot;
        prevX = indicator->x();
    }
    controller.setTabDropIndex(-1);
    settle();
    EXPECT_FALSE(indicator->isVisible());

    // tabDropSlot maps left and right edges to 0 and count.
    int leftSlot = -1;
    int rightSlot = -1;
    QMetaObject::invokeMethod(chrome, "tabDropSlot", Q_RETURN_ARG(int, leftSlot), Q_ARG(double, 0.0));
    QMetaObject::invokeMethod(chrome, "tabDropSlot", Q_RETURN_ARG(int, rightSlot), Q_ARG(double, 700.0));
    EXPECT_EQ(leftSlot, 0);
    EXPECT_EQ(rightSlot, 3);

    // Dragging non-current single-pane tab 1 downward over the pane area emits
    // localTabDragUpdated and localTabDragFinished without switching tabs first.
    QList<QQuickItem*> tabs;
    visitVisible(chrome, [&](QQuickItem* item) {
        if (item->property("shownTitle").isValid())
            tabs.append(item);
    });
    ASSERT_EQ(tabs.size(), 3);
    int activated = -1;
    int updatedIndex = -1;
    int finishedIndex = -1;
    QObject::connect(&controller, &ChromeController::activateTabRequested, &controller, [&](int idx) {
        activated = idx;
    });
    QObject::connect(&controller, &ChromeController::localTabDragUpdated, &controller, [&](int idx, const QPointF&) {
        updatedIndex = idx;
    });
    QObject::connect(&controller, &ChromeController::localTabDragFinished, &controller, [&](int idx, const QPointF&) {
        finishedIndex = idx;
    });

    const QPointF tab1 = tabs[1]->mapToScene(QPointF(tabs[1]->width() / 2.0, tabs[1]->height() / 2.0));
    const QPointF panePoint(tab1.x(), 140.0);
    mouse(QEvent::MouseButtonPress, tab1, Qt::LeftButton);
    EXPECT_EQ(activated, -1); // single-pane non-current tab waits for release
    QMouseEvent drag(QEvent::MouseMove, panePoint, window.mapToGlobal(panePoint), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &drag);
    EXPECT_EQ(updatedIndex, 1);
    mouse(QEvent::MouseButtonRelease, panePoint, Qt::LeftButton);
    EXPECT_EQ(finishedIndex, 1);
    EXPECT_EQ(activated, -1);

    // Changing tab count mid-local-drag clears the local drag preview before ending the drag.
    int clearedCount = 0;
    QObject::connect(&controller, &ChromeController::localTabDragCleared, &controller, [&]() {
        ++clearedCount;
    });
    mouse(QEvent::MouseButtonPress, tab1, Qt::LeftButton);
    QMouseEvent drag2(QEvent::MouseMove, panePoint, window.mapToGlobal(panePoint), Qt::NoButton, Qt::LeftButton,
                      Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &drag2);
    const int clearedBefore = clearedCount;
    controller.setTabs({QStringLiteral("first"), QStringLiteral("second")}, 0, 36);
    settle();
    EXPECT_GT(clearedCount, clearedBefore);
}

TEST_F(ChromeScene, RedactionBarValidatesManagesTemporaryPatternsAndDocksBelowTabBar)
{
    controller.setTabs({QStringLiteral("shell"), QStringLiteral("logs")}, 0, 36);
    controller.setRedactionState(true, 5, 2, {});
    settle();

    // When active with bar closed, TabBar shows the compact Redaction chip.
    auto* tabChip = chrome->findChild<QQuickItem*>(QStringLiteral("tabBarRedactionChip"));
    ASSERT_NE(tabChip, nullptr);
    EXPECT_TRUE(tabChip->isVisible());
    EXPECT_EQ(controller.redactionBarHeight(), 0.0);

    // Clicking the compact tab-bar chip opens the docked RedactionBar.
    const QPointF chipCenter = tabChip->mapToScene(QPointF(tabChip->width() / 2.0, tabChip->height() / 2.0));
    mouse(QEvent::MouseButtonPress, chipCenter, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, chipCenter, Qt::LeftButton);
    settle();
    EXPECT_TRUE(controller.redactionBarOpen());
    EXPECT_FALSE(tabChip->isVisible());

    auto* bar = chrome->findChild<QQuickItem*>(QStringLiteral("redactionBar"));
    ASSERT_NE(bar, nullptr);
    EXPECT_TRUE(bar->isVisible());
    EXPECT_DOUBLE_EQ(bar->y(), 36.0);
    EXPECT_GT(controller.redactionBarHeight(), 0.0);
    EXPECT_TRUE(controller.wantsKeyboard());

    // Compact clickable toggle pill emits redactionToggleRequested.
    bool toggledValue = true;
    int toggleCount = 0;
    QObject::connect(&controller, &ChromeController::redactionToggleRequested, &controller, [&](bool on) {
        toggledValue = on;
        ++toggleCount;
    });
    auto* togglePill = bar->findChild<QQuickItem*>(QStringLiteral("redactionTogglePill"));
    ASSERT_NE(togglePill, nullptr);
    const QPointF pillCenter = togglePill->mapToScene(QPointF(togglePill->width() / 2.0, togglePill->height() / 2.0));
    mouse(QEvent::MouseButtonPress, pillCenter, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, pillCenter, Qt::LeftButton);
    settle();
    EXPECT_EQ(toggleCount, 1);
    EXPECT_FALSE(toggledValue);

    // Invalid PCRE2 regex shows inline error banner and disables Add.
    auto* errorBanner = bar->findChild<QQuickItem*>(QStringLiteral("redactionErrorBanner"));
    auto* addButton = bar->findChild<QQuickItem*>(QStringLiteral("redactionAddButton"));
    ASSERT_NE(errorBanner, nullptr);
    ASSERT_NE(addButton, nullptr);
    EXPECT_FALSE(errorBanner->isVisible());
    EXPECT_FALSE(addButton->isEnabled());

    controller.setRedactionDraft(QStringLiteral("(?P<secret>[0-9"));
    settle();
    EXPECT_TRUE(errorBanner->isVisible());
    EXPECT_FALSE(addButton->isEnabled());
    EXPECT_FALSE(controller.addTemporaryRedactionPattern(controller.redactionDraft()));

    // Valid regex clears error, enables Add, and emits temporaryRedactionPatternAdded.
    QStringList added;
    QObject::connect(&controller, &ChromeController::temporaryRedactionPatternAdded, &controller,
                     [&](const QString& pat) {
                         added.append(pat);
                     });
    controller.setRedactionDraft(QStringLiteral(R"(PROJ-\d{4})"));
    settle();
    EXPECT_FALSE(errorBanner->isVisible());
    EXPECT_TRUE(addButton->isEnabled());
    const QPointF addCenter = addButton->mapToScene(QPointF(addButton->width() / 2.0, addButton->height() / 2.0));
    mouse(QEvent::MouseButtonPress, addCenter, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, addCenter, Qt::LeftButton);
    settle();
    EXPECT_EQ(added, (QStringList{QStringLiteral(R"(PROJ-\d{4})")}));
    EXPECT_TRUE(controller.redactionDraft().isEmpty());

    // Pressing Escape immediately after Add closes the bar reliably.
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &esc);
        settle();
        EXPECT_FALSE(controller.redactionBarOpen());
        controller.setRedactionBarOpen(true);
        settle();
    }

    // Whitespace-sensitive patterns are preserved verbatim, and setRedactionState avoids spurious draftChanged.
    int draftSignals = 0;
    QObject::connect(&controller, &ChromeController::redactionDraftChanged, &controller, [&]() {
        ++draftSignals;
    });
    const QString longPattern = QString(120, QLatin1Char('X'));
    controller.setRedactionState(true, 5, 2, {QStringLiteral(R"(PROJ-\d{4})"), longPattern});
    settle();
    EXPECT_EQ(draftSignals, 0);
    EXPECT_TRUE(controller.addTemporaryRedactionPattern(QStringLiteral(" secret ")));
    EXPECT_EQ(added.last(), QStringLiteral(" secret "));

    QList<QQuickItem*> chips;
    visitVisible(bar, [&](QQuickItem* item) {
        if (item->objectName() == QLatin1String("redactionTempChip"))
            chips.append(item);
    });
    ASSERT_EQ(chips.size(), 2);
    EXPECT_LE(chips.first()->height(), 28.0);
    EXPECT_LE(chips.last()->width(), bar->width());

    int removedIndex = -1;
    QObject::connect(&controller, &ChromeController::temporaryRedactionPatternRemoved, &controller, [&](int idx) {
        removedIndex = idx;
        controller.setRedactionState(true, 5, 2, {longPattern});
    });
    QQuickItem* removeBtn = nullptr;
    visitVisible(chips.first(), [&](QQuickItem* item) {
        if (item->objectName() == QLatin1String("redactionTempChipRemove"))
            removeBtn = item;
    });
    ASSERT_NE(removeBtn, nullptr);
    const QPointF rmCenter = removeBtn->mapToScene(QPointF(removeBtn->width() / 2.0, removeBtn->height() / 2.0));
    mouse(QEvent::MouseButtonPress, rmCenter, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, rmCenter, Qt::LeftButton);
    settle();
    EXPECT_EQ(removedIndex, 0);

    // Pressing Escape immediately after Remove closes the bar reliably.
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &esc);
        settle();
        EXPECT_FALSE(controller.redactionBarOpen());
        controller.setRedactionBarOpen(true);
        settle();
    }

    int clearedCount = 0;
    QObject::connect(&controller, &ChromeController::temporaryRedactionPatternsCleared, &controller, [&]() {
        ++clearedCount;
        controller.setRedactionState(true, 5, 2, {});
    });
    auto* clearBtn = bar->findChild<QQuickItem*>(QStringLiteral("redactionClearButton"));
    ASSERT_NE(clearBtn, nullptr);
    const QPointF clearCenter = clearBtn->mapToScene(QPointF(clearBtn->width() / 2.0, clearBtn->height() / 2.0));
    mouse(QEvent::MouseButtonPress, clearCenter, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, clearCenter, Qt::LeftButton);
    settle();
    EXPECT_EQ(clearedCount, 1);

    // Pressing Escape immediately after Clear all closes the bar reliably.
    {
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &esc);
        settle();
        EXPECT_FALSE(controller.redactionBarOpen());
        controller.setRedactionBarOpen(true);
        settle();
    }

    // Redaction bar is mutually exclusive with search and command palette.
    controller.setSearchOpen(true);
    EXPECT_FALSE(controller.redactionBarOpen());
    EXPECT_TRUE(controller.searchOpen());
    controller.setRedactionBarOpen(true);
    EXPECT_TRUE(controller.redactionBarOpen());
    EXPECT_FALSE(controller.searchOpen());
    controller.setPaletteOpen(true);
    EXPECT_FALSE(controller.redactionBarOpen());
    EXPECT_TRUE(controller.paletteOpen());
    controller.setRedactionBarOpen(true);
    EXPECT_TRUE(controller.redactionBarOpen());
    EXPECT_FALSE(controller.paletteOpen());
    settle();

    int settingsRequests = 0;
    QObject::connect(&controller, &ChromeController::privacySettingsRequested, &controller, [&]() {
        ++settingsRequests;
    });
    auto* settingsBtn = bar->findChild<QQuickItem*>(QStringLiteral("redactionSettingsButton"));
    ASSERT_NE(settingsBtn, nullptr);
    const QPointF settingsCenter =
        settingsBtn->mapToScene(QPointF(settingsBtn->width() / 2.0, settingsBtn->height() / 2.0));
    mouse(QEvent::MouseButtonPress, settingsCenter, Qt::LeftButton);
    mouse(QEvent::MouseButtonRelease, settingsCenter, Qt::LeftButton);
    settle();
    EXPECT_EQ(settingsRequests, 1);

    // Pressing Escape closes the bar, resets reported height, and brings back the tab-bar chip.
    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &esc);
    settle();
    EXPECT_FALSE(controller.redactionBarOpen());
    EXPECT_EQ(controller.redactionBarHeight(), 0.0);
    EXPECT_TRUE(tabChip->isVisible());
    EXPECT_TRUE(warnings.isEmpty()) << qPrintable(warnings.join(QLatin1Char('\n')));
}

TEST_F(ChromeScene, TheCasesShowEachTypeOfTheChrome)
{
    QSet<QString> seen{QStringLiteral("Chrome")};
    for (const SceneCase& scene : sceneCases()) {
        scene.open(controller);
        settle();
        visitVisible(chrome, [&](QQuickItem* item) {
            seen.insert(typeName(item));
        });
    }
    const QStringList files =
        QDir(QStringLiteral(":/qt/qml/Afterglow/Chrome/qml")).entryList({QStringLiteral("*.qml")}, QDir::Files);
    ASSERT_FALSE(files.isEmpty());
    for (const QString& file : files)
        EXPECT_TRUE(seen.contains(file.section(QLatin1Char('.'), 0, 0))) << file.toStdString();
}

} // namespace
} // namespace Afterglow

int main(int argc, char** argv)
{
    PhosphorPaths::setAppDirectoryName(QStringLiteral("afterglow"));
    PhosphorPaths::applyQmlRuntimeFixes();
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qunsetenv("QT_QPA_PLATFORMTHEME");
    // The default colors come from KDE Plasma in its session, a test that wants them says so.
    qunsetenv("XDG_CURRENT_DESKTOP");
    QQuickStyle::setStyle(QStringLiteral("Phosphor.Style"));
    QGuiApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
