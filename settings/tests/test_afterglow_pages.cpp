// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The QML pages of the control module, with the mouse and the keys of the user, over a config.json in a folder of the
// test.

#include "afterglowpages.h"
#include "afterglowsettings.h"
#include "configschema.h"

#include "PluralForms.h"
#include "SavedEnvironment.h"
#include "config/SettingRules.h"
#include "shaders/PackFiles.h"

#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QAccessible>
#include <QColor>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QtQml/QQmlExtensionPlugin>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <tuple>
#include <utility>

Q_IMPORT_QML_PLUGIN(Phosphor_DesignPlugin)
Q_IMPORT_QML_PLUGIN(Phosphor_StylePlugin)
Q_IMPORT_QML_PLUGIN(Phosphor_SettingsPlugin)
Q_IMPORT_QML_PLUGIN(org_phosphor_controlPlugin)
Q_IMPORT_QML_PLUGIN(org_phosphor_afterglow_controlmodulePlugin)

namespace Afterglow::ControlModule {
namespace {

/// The warnings of a test. Each page shows without one.
QStringList& warnings()
{
    static QStringList list;
    return list;
}

void takeMessage(QtMsgType type, const QMessageLogContext&, const QString& text)
{
    if (type != QtDebugMsg && type != QtInfoMsg) {
        warnings().append(text);
    }
    fprintf(stderr, "%s\n", qPrintable(text));
}

/// The pages use no Kirigami, and a computer can be without it. So the engine finds none here, also when it is
/// installed.
class NoKirigami : public QQmlAbstractUrlInterceptor
{
public:
    QUrl intercept(const QUrl& url, DataType) override
    {
        return url.path().contains(QLatin1String("/org/kde/kirigami")) ? QUrl() : url;
    }
};

/// A failed ASSERT in a helper ends the test too, so no test goes on with a page that did not load.
class EndTestOnFailure : public ::testing::EmptyTestEventListener
{
    void OnTestPartResult(const ::testing::TestPartResult& result) override
    {
        if (result.fatally_failed()) {
            throw ::testing::AssertionException(result);
        }
    }
};

template<typename Predicate>
[[nodiscard]] QQuickItem* findItem(QQuickItem* root, const Predicate& matches)
{
    if (!root || matches(root)) {
        return root;
    }
    for (QQuickItem* const child : root->childItems()) {
        if (QQuickItem* const found = findItem(child, matches)) {
            return found;
        }
    }
    return nullptr;
}

class AfterglowPagesTest : public ::testing::Test
{
protected:
    QTemporaryDir m_dir;
    std::unique_ptr<PhosphorConfig::JsonBackend> m_file;
    std::unique_ptr<AfterglowSettings> m_settings;
    std::unique_ptr<AfterglowPageController> m_controller;
    QStringList m_modules{QStringLiteral("afterglow"), QStringLiteral("plasmazones")};
    PhosphorControl::ApplicationController m_app;
    NoKirigami m_noKirigami;
    std::unique_ptr<QQmlEngine> m_engine;
    std::unique_ptr<QQuickWindow> m_window;
    QQuickItem* m_page = nullptr;

    void SetUp() override
    {
        warnings().clear();
        qInstallMessageHandler(takeMessage);
        ASSERT_TRUE(m_dir.isValid());
    }
    void TearDown() override
    {
        m_window.reset();
        m_engine.reset();
        m_controller.reset();
        m_settings.reset();
        m_file.reset();
        qInstallMessageHandler(nullptr);
        EXPECT_TRUE(warnings().isEmpty()) << qPrintable(warnings().join(QLatin1Char('\n')));
    }

    [[nodiscard]] QString path() const
    {
        return m_dir.filePath(QStringLiteral("config.json"));
    }
    [[nodiscard]] QJsonObject saved(const char* group) const
    {
        QFile file(path());
        EXPECT_TRUE(file.open(QIODevice::ReadOnly));
        return QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String(group)).toObject();
    }

    /// Opens a page over a config file with the text @p config.
    void open(const char* id, const char* qmlFile, const QByteArray& config = "{}")
    {
        QFile file(path());
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        ASSERT_EQ(file.write(config), config.size());
        file.close();
        m_file = std::make_unique<PhosphorConfig::JsonBackend>(path());
        m_settings = std::make_unique<AfterglowSettings>(*m_file, readConfigSchema(builtInConfigSchemaPath()).value());
        const PageData& page = *std::ranges::find(afterglowPages(), QString::fromLatin1(id), &PageData::id);
        if (page.id == QLatin1String("colors")) {
            m_controller = std::make_unique<ColorsPageController>(page.id, *m_settings, page.entries);
        } else if (page.id == QLatin1String("effects")) {
            m_controller = std::make_unique<EffectsPageController>(page.id, *m_settings, shownEntries(page, m_modules));
        } else if (page.id == QLatin1String("mouse")) {
            m_controller = std::make_unique<MousePageController>(page.id, *m_settings, shownEntries(page, m_modules));
        } else if (page.id == QLatin1String("permissions")) {
            m_controller =
                std::make_unique<PermissionsPageController>(page.id, *m_settings, shownEntries(page, m_modules));
        } else if (page.id == QLatin1String("behavior")) {
            m_controller =
                std::make_unique<BehaviorPageController>(page.id, *m_settings, shownEntries(page, m_modules));
        } else if (page.id != QLatin1String("font")) {
            m_controller =
                std::make_unique<AfterglowPageController>(page.id, *m_settings, shownEntries(page, m_modules));
        } else {
            m_controller = std::make_unique<FontPageController>(page.id, *m_settings, page.entries);
        }

        m_engine = std::make_unique<QQmlEngine>();
        m_engine->addUrlInterceptor(&m_noKirigami);
        QQmlComponent component(
            m_engine.get(),
            QUrl(QStringLiteral("qrc:/qt/qml/org/phosphor/afterglow/controlmodule/qml/") + QLatin1String(qmlFile)));
        QObject* const object = component.createWithInitialProperties(
            {{QStringLiteral("controller"), QVariant::fromValue(m_controller.get())},
             {QStringLiteral("settingsApp"), QVariant::fromValue(&m_app)}});
        ASSERT_TRUE(object) << qPrintable(component.errorString());
        m_page = qobject_cast<QQuickItem*>(object);
        ASSERT_TRUE(m_page);
        m_window = std::make_unique<QQuickWindow>();
        // The page has no part below the window, so each click arrives.
        m_window->resize(800, 2400);
        m_page->setParent(m_window.get());
        m_page->setParentItem(m_window->contentItem());
        m_page->setSize(m_window->size());
        m_window->show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(m_window.get()));
        m_window->requestActivate();
        ASSERT_TRUE(QTest::qWaitForWindowActive(m_window.get()));
        settle();
    }
    void openFont(const QByteArray& config = "{}")
    {
        open("font", "FontPage.qml", config);
        expand({"fontShape", "otherFonts"}, "fontFallbackFamilies");
    }
    void openColors(const QByteArray& config = "{}")
    {
        open("colors", "ColorsPage.qml", config);
        expand({"customColors"}, "colorsPalette");
    }
    void openWindow(const QByteArray& config = "{}")
    {
        open("window", "WindowPage.qml", config);
        expand({"colorsAndPopups"}, "colorsPopupDim");
    }
    void openMouse(const QByteArray& config = "{}")
    {
        open("mouse", "MousePage.qml", config);
        expand({"linkHints"}, "hintsAlphabet");
    }
    void openBehavior(const QByteArray& config = "{}")
    {
        open("behavior", "BehaviorPage.qml", config);
        expand({"blinkSpeed", "flashAndSound"}, "terminalBellSoundInterval");
    }
    void openPermissions(const QByteArray& config = "{}")
    {
        open("permissions", "PermissionsPage.qml", config);
    }
    /// Opens @p groups, the last one of which has the row @p last.
    void expand(std::initializer_list<const char*> groups, const char* last)
    {
        for (const char* const group : groups) {
            row(group)->setProperty("expanded", true);
        }
        ASSERT_TRUE(QTest::qWaitFor([&] {
            return row(last)->isVisible();
        }));
        waitForMotion();
    }
    /// Rows open with a motion, and only then each one is in its place.
    void waitForMotion() const
    {
        qreal before = -1;
        ASSERT_TRUE(QTest::qWaitFor([&] {
            QTest::qWait(50);
            const qreal height = m_page->property("naturalContentHeight").toReal();
            return std::exchange(before, height) == height;
        }));
        settle();
    }
    /// The items get their places with a frame.
    void settle() const
    {
        QTest::qWait(20);
        ASSERT_FALSE(m_window->grabWindow().isNull());
    }

    /// The row of a setting, or the rows that open with a name.
    [[nodiscard]] QQuickItem* row(const char* anchor) const
    {
        return findItem(m_page, [anchor](const QQuickItem* item) {
            return item->property("anchor").toString() == QLatin1String(anchor);
        });
    }
    [[nodiscard]] QQuickItem* object(const char* name) const
    {
        return findItem(m_page, [name](const QQuickItem* item) {
            return item->objectName() == QLatin1String(name);
        });
    }
    /// The first control of a Qt type below @p root.
    [[nodiscard]] static QQuickItem* control(QQuickItem* root, const char* type)
    {
        return findItem(root, [type](const QQuickItem* item) {
            return item->inherits(type);
        });
    }
    [[nodiscard]] static QQuickItem* colorButton(QQuickItem* root)
    {
        return findItem(root, [](const QQuickItem* item) {
            return item->property("automatic").isValid();
        });
    }
    [[nodiscard]] static QQuickItem* named(QQuickItem* root, const char* text)
    {
        return findItem(root, [text](const QQuickItem* item) {
            return item->property("text").toString() == QString::fromUtf8(text) && item->isVisible();
        });
    }
    void click(QQuickItem* item) const
    {
        ASSERT_TRUE(item);
        // A new row lies on the first one until the next frame, and would take the click.
        ASSERT_FALSE(m_window->grabWindow().isNull());
        ASSERT_GT(item->width(), 0);
        QTest::mouseClick(m_window.get(), Qt::LeftButton, Qt::NoModifier,
                          item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }
    void press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const
    {
        QTest::keyClick(m_window.get(), key, modifiers);
    }
    void press(QQuickItem* item, Qt::Key key) const
    {
        item->forceActiveFocus(Qt::TabFocusReason);
        press(key);
    }
    void type(const char* text) const
    {
        press(Qt::Key_A, Qt::ControlModifier);
        for (const char* key = text; *key; ++key) {
            QTest::keyClick(m_window.get(), *key);
        }
    }
    /// Types a color into the open color picker.
    void pick(const char* color) const
    {
        QQuickItem* const field = findItem(m_window->contentItem(), [](const QQuickItem* item) {
            return item->inherits("QQuickTextField") && item->isVisible();
        });
        ASSERT_TRUE(field);
        field->forceActiveFocus(Qt::TabFocusReason);
        type(color);
        press(Qt::Key_Return);
    }
    /// The visible item with the object name @p name, also in a dialog.
    [[nodiscard]] QQuickItem* shown(const char* name) const
    {
        return findItem(m_window->contentItem(), [name](const QQuickItem* item) {
            return item->isVisible() && item->objectName() == QLatin1String(name);
        });
    }
    /// Replaces the text of the field @p name of a dialog.
    void fill(const char* name, const char* text) const
    {
        QQuickItem* const field = shown(name);
        ASSERT_TRUE(field) << name;
        field->forceActiveFocus(Qt::TabFocusReason);
        ASSERT_TRUE(QMetaObject::invokeMethod(field, "selectAll"));
        press(Qt::Key_Delete);
        type(text);
    }
    [[nodiscard]] QVariant value(const char* anchor) const
    {
        return m_controller->values()->value(QLatin1String(anchor));
    }
    /// The text that a slider shows. The unit is not in it.
    [[nodiscard]] static QString readout(QQuickItem* slider)
    {
        QVariant text;
        QMetaObject::invokeMethod(slider, "_text", Q_RETURN_ARG(QVariant, text),
                                  Q_ARG(QVariant, slider->property("value")));
        return text.toString();
    }
    /// What a screen reader says of an item after its name.
    [[nodiscard]] static QString description(QQuickItem* item)
    {
        QAccessibleInterface* const accessible = QAccessible::queryAccessibleInterface(item);
        return accessible ? accessible->text(QAccessible::Description) : QString();
    }
    /// Moves the pressed pointer in steps from the handle of a slider to @p to, from 0 to 1 of the track, and past it.
    void drag(QQuickItem* slider, double to) const
    {
        const auto place = [slider](double position) {
            const double width = slider->property("availableWidth").toDouble();
            return slider->mapToScene(QPointF(position * width, slider->height() / 2)).toPoint();
        };
        const QPoint start = place(slider->property("visualPosition").toDouble()) + QPoint(3, 0);
        const QPoint end = place(to);
        QTest::mousePress(m_window.get(), Qt::LeftButton, Qt::NoModifier, start);
        for (int i = 1; i <= 20; ++i) {
            QTest::mouseMove(m_window.get(), start + (end - start) * i / 20);
            settle();
        }
        QTest::mouseRelease(m_window.get(), Qt::LeftButton, Qt::NoModifier, end);
    }
    /// The codes in the list of the font features.
    [[nodiscard]] QStringList featureChips() const
    {
        QQuickItem* const list = findItem(object("fontFeatures"), [](const QQuickItem* item) {
            return item->property("values").isValid();
        });
        return list ? list->property("values").toStringList() : QStringList();
    }
    void addFeature(const char* code) const
    {
        click(object("chipAdd"));
        type(code);
        press(Qt::Key_Return);
        settle();
    }
    [[nodiscard]] static QStringList words(const char* text)
    {
        return QString::fromLatin1(text).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    }
};

// The sidebar of the settings app draws only the icons of Phosphor.Design. Another name shows nothing.
TEST_F(AfterglowPagesTest, EachEntryOfTheSidebarHasAnIcon)
{
    open("font", "FontPage.qml");
    QObject* const icons = m_engine->singletonInstance<QObject*>("Phosphor.Design", "Icons");
    ASSERT_TRUE(icons);
    QFile file(QStringLiteral(AFTERGLOW_MODULE_METADATA));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QJsonObject module = QJsonDocument::fromJson(file.readAll()).object();
    QJsonArray entries = module.value(QLatin1String("Pages")).toArray();
    ASSERT_FALSE(entries.isEmpty());
    entries.prepend(module);
    for (const QJsonValue& entry : std::as_const(entries)) {
        const QString icon = entry[QLatin1String("Icon")].toString();
        bool isThere = false;
        ASSERT_TRUE(QMetaObject::invokeMethod(icons, "has", Q_RETURN_ARG(bool, isThere), Q_ARG(QString, icon)));
        EXPECT_TRUE(isThere) << qPrintable(entry[QLatin1String("Id")].toString()) << ": " << qPrintable(icon);
    }
}

// The storybook names the group in the sidebar after its use, not after the program.
TEST(AfterglowModuleTest, TheSidebarNamesTheTerminal)
{
    QFile file(QStringLiteral(AFTERGLOW_MODULE_METADATA));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QJsonObject module = QJsonDocument::fromJson(file.readAll()).object();
    EXPECT_EQ(module.value(QLatin1String("Name")), QJsonValue(QStringLiteral("Terminal")));
    // Links and saved places of the settings app use the ID.
    EXPECT_EQ(module.value(QLatin1String("Id")), QJsonValue(QStringLiteral("afterglow")));
}

// Each setting of the page data has its row, and the search finds it.
TEST_F(AfterglowPagesTest, EachFontSettingHasItsRow)
{
    open("font", "FontPage.qml");
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    EXPECT_FALSE(m_controller->isDirty());
    // The search opens the rows that few users need.
    EXPECT_FALSE(row("fontGamma")->property("modified").toBool());
    EXPECT_FALSE(row("fontWeight")->isVisible());
    ASSERT_TRUE(QMetaObject::invokeMethod(m_page, "revealAnchor", Q_ARG(QVariant, QStringLiteral("fontWeight"))));
    EXPECT_TRUE(QTest::qWaitFor([this] {
        return row("fontWeight")->isVisible();
    }));
}

// A number that is not on a step stays as it is, also after a change of a different row and Apply.
TEST_F(AfterglowPagesTest, TheFontPageShowsTheRealValues)
{
    openFont(R"({"Font": {"family": "No Such Font", "size": 10.75, "weight": 437, "width": 112.5, "italicSlant": -11.5,
        "cellHeight": 1.15, "cellWidth": 1.123, "sizeStep": 0.5, "features": ["ss01", "liga=1"],
        "fallbackFamilies": ["Two", "One"], "symbolMap": {"nonsense": 5, "U+E000": "Icons"}}})");
    const auto slider = [this](const char* anchor) {
        return control(row(anchor), "QQuickSlider");
    };
    EXPECT_EQ(readout(slider("fontSize")), QStringLiteral("10.75"));
    EXPECT_EQ(readout(slider("fontWeight")), QStringLiteral("437"));
    EXPECT_EQ(readout(slider("fontWidth")), QStringLiteral("112.5"));
    EXPECT_TRUE(readout(slider("fontItalicSlant")).startsWith(QStringLiteral("-11.5")));
    EXPECT_EQ(readout(slider("fontCellHeight")), QStringLiteral("115"));
    EXPECT_EQ(readout(slider("fontCellWidth")), QStringLiteral("112.3"));
    EXPECT_EQ(control(row("fontSizeStep"), "QQuickSpinBox")->property("displayText"), QVariant(QStringLiteral("0.5")));
    EXPECT_EQ(control(row("fontFamily"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("No Such Font (not installed)")));
    EXPECT_TRUE(control(object("ligatures"), "QQuickSwitch")->property("checked").toBool());
    EXPECT_FALSE(m_controller->isDirty());

    const QJsonObject before = saved("Font");
    click(named(row("fontHinting"), "Full"));
    EXPECT_EQ(value("fontHinting"), QVariant(QStringLiteral("full")));
    m_controller->apply();
    QJsonObject after = saved("Font");
    EXPECT_EQ(after.take(QLatin1String("hinting")), QJsonValue(QStringLiteral("full")));
    EXPECT_EQ(after, before);
}

// An action goes to the next step in its direction, and writes no error of a calculation.
TEST_F(AfterglowPagesTest, ASliderWritesItsSteps)
{
    openFont(R"({"Font": {"cellHeight": 1.123, "weight": 437, "size": 4}})");
    QQuickItem* const height = control(row("fontCellHeight"), "QQuickSlider");
    press(height, Qt::Key_Right);
    EXPECT_EQ(value("fontCellHeight"), QVariant(1.15));
    EXPECT_EQ(readout(height), QStringLiteral("115"));
    press(height, Qt::Key_Left);
    press(height, Qt::Key_Left);
    EXPECT_EQ(value("fontCellHeight"), QVariant(1.05));
    QQuickItem* const weight = control(row("fontWeight"), "QQuickSlider");
    press(weight, Qt::Key_Left);
    EXPECT_EQ(value("fontWeight"), QVariant(400));
    // The slider follows the value again after the user moved it.
    m_controller->discard();
    EXPECT_EQ(weight->property("value"), QVariant(437.0));
    EXPECT_EQ(readout(height), QStringLiteral("112.3"));

    // The lowest place is the size of the desktop, which is 0 in the file.
    QQuickItem* const size = control(row("fontSize"), "QQuickSlider");
    press(size, Qt::Key_Left);
    EXPECT_EQ(value("fontSize"), QVariant(0.0));
    EXPECT_EQ(readout(size), QStringLiteral("Follow desktop"));
    EXPECT_EQ(description(size), QStringLiteral("Follow desktop"));
    EXPECT_FALSE(row("fontSize")->property("modified").toBool());
    press(size, Qt::Key_Right);
    EXPECT_EQ(value("fontSize"), QVariant(4.0));
    EXPECT_EQ(description(size), QString());

    // A click on the track goes to a step too.
    click(control(row("fontGamma"), "QQuickSlider"));
    const double gamma = value("fontGamma").toDouble() * 20;
    EXPECT_NE(gamma, 20);
    EXPECT_NEAR(gamma, std::round(gamma), 1e-9);
}

// The word for the lowest place is wide, and the track stays in its place all the same.
TEST_F(AfterglowPagesTest, ADragMovesNoTrack)
{
    openFont();
    QQuickItem* const size = control(row("fontSize"), "QQuickSlider");
    const auto track = [size] {
        return size->mapToScene(QPointF()).x() + size->property("availableWidth").toDouble();
    };
    const double before = track();
    EXPECT_EQ(value("fontSize"), QVariant(0.0));
    drag(size, 0.5);
    EXPECT_NEAR(value("fontSize").toDouble(), 49, 3);
    EXPECT_EQ(track(), before);
    drag(size, 0);
    EXPECT_EQ(value("fontSize"), QVariant(0.0));
    EXPECT_EQ(track(), before);
}

TEST_F(AfterglowPagesTest, TheSizeStepIsAWholeNumberAfterAnAction)
{
    openFont(R"({"Font": {"sizeStep": 0.5}})");
    QQuickItem* const box = control(row("fontSizeStep"), "QQuickSpinBox");
    // A screen reader reads the count of the box.
    EXPECT_EQ(box->property("to"), QVariant(12));
    press(box, Qt::Key_Up);
    EXPECT_EQ(value("fontSizeStep"), QVariant(1.0));
    press(box, Qt::Key_Down);
    EXPECT_EQ(value("fontSizeStep"), QVariant(1.0));
    click(box);
    type("9");
    press(Qt::Key_Return);
    EXPECT_EQ(value("fontSizeStep"), QVariant(9.0));
    type("300");
    press(Qt::Key_Return);
    EXPECT_EQ(value("fontSizeStep"), QVariant(12.0));
    m_controller->discard();
    EXPECT_EQ(box->property("displayText"), QVariant(QStringLiteral("0.5")));
}

// The count of the box is 1 for each of these numbers.
TEST_F(AfterglowPagesTest, ANumberBoxShowsANewFraction)
{
    openFont(R"({"Font": {"sizeStep": 1.5}})");
    QQuickItem* const box = control(row("fontSizeStep"), "QQuickSpinBox");
    ASSERT_TRUE(QMetaObject::invokeMethod(row("fontSizeStep"), "reset"));
    EXPECT_EQ(box->property("displayText"), QVariant(QStringLiteral("1")));
    m_controller->discard();
    EXPECT_EQ(box->property("displayText"), QVariant(QStringLiteral("1.5")));
    click(box);
    type("1");
    press(Qt::Key_Return);
    EXPECT_EQ(value("fontSizeStep"), QVariant(1.0));
    m_controller->discard();
    EXPECT_EQ(box->property("displayText"), QVariant(QStringLiteral("1.5")));
    press(Qt::Key_Up);
    EXPECT_EQ(value("fontSizeStep"), QVariant(2.0));
    m_controller->discard();
    press(Qt::Key_Down);
    EXPECT_EQ(value("fontSizeStep"), QVariant(1.0));
    m_controller->discard();
    type("0");
    press(Qt::Key_Return);
    EXPECT_EQ(value("fontSizeStep"), QVariant(1.0));
}

TEST_F(AfterglowPagesTest, AFontListWritesTheFamily)
{
    openFont();
    QQuickItem* const list = control(row("fontFamily"), "QQuickComboBox");
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Follow desktop")));
    ASSERT_GT(list->property("count").toInt(), 1);
    press(list, Qt::Key_Down);
    const QString family = value("fontFamily").toString();
    EXPECT_FALSE(family.isEmpty());
    EXPECT_EQ(list->property("displayText"), QVariant(family));
    EXPECT_EQ(description(list), family);
    EXPECT_EQ(control(row("fontBoldFamily"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("Same as text")));
    ASSERT_TRUE(QMetaObject::invokeMethod(row("fontFamily"), "reset"));
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Follow desktop")));
    EXPECT_FALSE(m_controller->isDirty());
}

TEST_F(AfterglowPagesTest, AFractionGoesToTheNextWholeNumber)
{
    const auto afterAction = [this](const auto& act) {
        openFont(R"({"Font": {"sizeStep": 2.5}})");
        QQuickItem* const box = control(row("fontSizeStep"), "QQuickSpinBox");
        EXPECT_EQ(box->property("displayText"), QVariant(QStringLiteral("2.5")));
        box->forceActiveFocus(Qt::TabFocusReason);
        act();
        const double after = value("fontSizeStep").toDouble();
        m_window.reset();
        return after;
    };
    EXPECT_EQ(afterAction([this] {
                  press(Qt::Key_Return);
              }),
              2.5);
    EXPECT_EQ(afterAction([this] {
                  press(Qt::Key_Down);
              }),
              2);
    EXPECT_EQ(afterAction([this] {
                  press(Qt::Key_Up);
              }),
              3);
    for (const auto& [text, number] : {std::pair("1", 1.0), {"2", 2.0}}) {
        EXPECT_EQ(afterAction([this, text] {
                      type(text);
                      press(Qt::Key_Return);
                  }),
                  number);
    }
}

// Two foundries can have a font with one name. Fontconfig does not know the names that Qt gives them.
TEST_F(AfterglowPagesTest, AFontHasNoFoundryInItsName)
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQml
        import "qrc:/qt/qml/org/phosphor/afterglow/controlmodule/qml/Fonts.js" as Fonts
        QtObject {
            property var names: Fonts.withoutFoundries(["", "Nimbus [UKWN]", "Nimbus [URW ]", "Mono", "[x]"].map(name => ({
                "value": name, "text": name || "Same as text"
            }))).map(option => option.value + "=" + option.text)
        })",
                      QUrl());
    const std::unique_ptr<QObject> object(component.create());
    ASSERT_TRUE(object) << qPrintable(component.errorString());
    EXPECT_EQ(object->property("names").toStringList(),
              QStringList({QStringLiteral("=Same as text"), QStringLiteral("Nimbus=Nimbus"),
                           QStringLiteral("Mono=Mono"), QStringLiteral("[x]=[x]")}));
}

// A font that Afterglow cannot draw text with is in no list, but a font of the file keeps its place.
TEST_F(AfterglowPagesTest, TheListsHaveOnlyFontsThatCanShowSomething)
{
    const QString pixel = QStringLiteral("Test Pixels");
    const QString icons = QStringLiteral("Phosphor Test Icons");
    const QString text = QStringLiteral("Phosphor Test Sans");
    // Facet registers fonts of its own, and the terminal does not have them.
    const QString own = QStringLiteral("Phosphor Only Sans");
    QFile file(QStringLiteral(AFTERGLOW_TEST_FONTS "/PhosphorTestSans-Medium.ttf"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto utf16 = [](QByteArrayView word) {
        QByteArray wide;
        for (const char letter : word) {
            wide.append('\0').append(letter);
        }
        return wide;
    };
    const QByteArray data = file.readAll()
                                .replace("Phosphor Test", "Phosphor Only")
                                .replace(utf16("Phosphor Test"), utf16("Phosphor Only"));
    const int id = QFontDatabase::addApplicationFontFromData(data);
    const auto remove = qScopeGuard([id] {
        QFontDatabase::removeApplicationFont(id);
    });
    for (const QString& family : {pixel, icons, text, own}) {
        ASSERT_TRUE(QFontDatabase::hasFamily(family)) << qPrintable(family);
    }

    openFont(R"({"Font": {"boldFamily": "Test Pixels", "italicFamily": "Phosphor Test Icons",
        "fallbackFamilies": ["Test Pixels"]}})");
    const auto choices = [this](const char* anchor) {
        QStringList values;
        for (const QVariant& option : control(row(anchor), "QQuickComboBox")->property("options").toList()) {
            values.append(option.toMap().value(QStringLiteral("value")).toString());
        }
        return values;
    };
    EXPECT_TRUE(choices("fontFamily").contains(text));
    EXPECT_FALSE(choices("fontFamily").contains(pixel));
    EXPECT_FALSE(choices("fontFamily").contains(icons));
    EXPECT_FALSE(choices("fontFamily").contains(own));
    EXPECT_EQ(choices("fontFamily").first(), QString());
    EXPECT_TRUE(choices("fontBoldFamily").contains(pixel));
    EXPECT_FALSE(choices("fontBoldFamily").contains(icons));
    EXPECT_TRUE(choices("fontItalicFamily").contains(icons));
    EXPECT_EQ(control(row("fontBoldFamily"), "QQuickComboBox")->property("displayText"), QVariant(pixel));
    EXPECT_TRUE(named(object("fallback-0"), "Test Pixels"));

    // The other lists are for the characters that the font of the text does not have.
    for (const auto& [button, menu] :
         {std::pair("addFallbackFont", "fallbackMenu"), std::pair("addSymbolFont", "symbolMenu")}) {
        settle();
        click(object(button));
        QStringList offered;
        for (const QVariant& entry : object(menu)->property("items").toList()) {
            offered.append(entry.toMap().value(QStringLiteral("id")).toString());
        }
        EXPECT_TRUE(offered.contains(text)) << menu;
        EXPECT_TRUE(offered.contains(icons)) << menu;
        EXPECT_FALSE(offered.contains(pixel)) << menu;
        EXPECT_FALSE(offered.contains(own)) << menu;
        press(Qt::Key_Escape);
    }
    EXPECT_FALSE(m_controller->isDirty());
}

// A press in a different row closes the menu, and the button has the focus again after the user was in another window.
TEST_F(AfterglowPagesTest, AMenuClosesWithItsPage)
{
    openFont();
    QQuickItem* const menu = object("fallbackMenu");
    click(object("addFallbackFont"));
    ASSERT_TRUE(menu->property("shown").toBool());
    // The page gets higher for the menu, with an animation.
    ASSERT_TRUE(QTest::qWaitFor([this, menu] {
        return row("fontHinting")->mapToItem(menu, QPointF()).y() >= menu->height();
    }));
    settle();
    click(named(row("fontHinting"), "Full"));
    EXPECT_EQ(value("fontHinting"), QVariant(QStringLiteral("full")));
    EXPECT_FALSE(menu->property("shown").toBool());

    settle();
    ASSERT_TRUE(QTest::qWaitFor([menu] {
        return !menu->isVisible();
    }));
    settle();
    click(object("addFallbackFont"));
    ASSERT_TRUE(menu->property("shown").toBool());
    QWindow other;
    other.show();
    other.requestActivate();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&other));
    EXPECT_FALSE(menu->property("shown").toBool());
    m_window->requestActivate();
    ASSERT_TRUE(QTest::qWaitForWindowActive(m_window.get()));
    EXPECT_TRUE(object("addFallbackFont")->hasActiveFocus());
}

// The switch changes only the two features of ligatures.
TEST_F(AfterglowPagesTest, LigaturesKeepTheOtherFeatures)
{
    openFont(R"({"Font": {"features": ["ss01", "-calt", "cv01=2", "LIGA", "liga=0"]}})");
    QQuickItem* const ligatures = control(object("ligatures"), "QQuickSwitch");
    EXPECT_FALSE(ligatures->property("checked").toBool());
    EXPECT_TRUE(object("ligatures")->property("modified").toBool());
    click(ligatures);
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga ss01 cv01=2 LIGA"));
    click(ligatures);
    EXPECT_EQ(value("fontFeatures").toStringList(), words("-calt -liga ss01 cv01=2 LIGA"));
    ASSERT_TRUE(QMetaObject::invokeMethod(object("ligatures"), "reset"));
    EXPECT_TRUE(ligatures->property("checked").toBool());
    m_controller->discard();
    EXPECT_FALSE(ligatures->property("checked").toBool());
}

// HarfBuzz has calt and liga on until a code turns them off. So a chip for them is there when the font uses it. The
// switch is off when both are off. Only an edit writes.
TEST_F(AfterglowPagesTest, FontFeaturesShowWhatTheFontDoes)
{
    struct Case
    {
        const char* codes;
        const char* chips;
        bool isOn;
    };
    for (const auto& [codes, chips, isOn] : {Case{R"("calt", "liga")", "calt liga", true},
                                             {"", "calt liga", true},
                                             {R"("ss01", "liga=1", "cv01=2")", "calt ss01 liga=1 cv01=2", true},
                                             {R"("LIGA", "ss01")", "calt liga LIGA ss01", true},
                                             {R"("liga[3:5]=0", "ligature")", "calt liga liga[3:5]=0 ligature", true},
                                             {R"("-liga")", "calt", true},
                                             {R"("-calt")", "liga", true},
                                             {R"("liga=0")", "calt", true},
                                             {R"("liga", "-liga", "-calt", "calt")", "calt", true},
                                             {R"("-liga", "liga")", "calt liga", true},
                                             {R"("ss01", "-calt", "-liga")", "ss01", false},
                                             {R"("-calt", "liga=0")", "", false}}) {
        openFont(QByteArray(R"({"Font": {"features": [)") + codes + "]}}");
        EXPECT_EQ(featureChips(), words(chips)) << codes;
        EXPECT_EQ(object("fontFeatures")->isVisible(), *chips != 0) << codes;
        EXPECT_EQ(control(object("ligatures"), "QQuickSwitch")->property("checked").toBool(), isOn) << codes;
        const QJsonValue before = saved("Font").value(QLatin1String("features"));
        click(named(row("fontHinting"), "Full"));
        m_controller->apply();
        EXPECT_EQ(saved("Font").value(QLatin1String("features")), before) << codes;
        m_window.reset();
    }
}

TEST_F(AfterglowPagesTest, TheSwitchOfTheLigaturesKeepsTheOtherFontFeatures)
{
    openFont(R"({"Font": {"features": ["calt", "liga", "ss01"]}})");
    QQuickItem* const ligatures = control(object("ligatures"), "QQuickSwitch");
    QQuickItem* const features = object("fontFeatures");
    EXPECT_TRUE(features->property("modified").toBool());
    click(ligatures);
    EXPECT_TRUE(features->isVisible());
    EXPECT_EQ(featureChips(), words("ss01"));
    click(ligatures);
    EXPECT_EQ(featureChips(), words("calt liga ss01"));
    click(ligatures);
    // The last code goes, and the row with it. The keys go on at the switch.
    press(object("chipRemove_ss01"), Qt::Key_Space);
    EXPECT_EQ(value("fontFeatures").toStringList(), words("-calt -liga"));
    EXPECT_FALSE(features->isVisible());
    EXPECT_TRUE(ligatures->property("visualFocus").toBool());
    click(ligatures);
    EXPECT_TRUE(features->isVisible());
    EXPECT_FALSE(features->property("modified").toBool());
}

TEST_F(AfterglowPagesTest, AChipForLigaturesGoesAndComesBack)
{
    openFont();
    QQuickItem* const ligatures = control(object("ligatures"), "QQuickSwitch");
    QQuickItem* const features = object("fontFeatures");
    EXPECT_FALSE(features->property("modified").toBool());

    click(object("chipRemove_liga"));
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt -liga"));
    EXPECT_EQ(featureChips(), words("calt"));
    EXPECT_TRUE(ligatures->property("checked").toBool());
    EXPECT_TRUE(features->property("modified").toBool());
    addFeature("liga");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga"));
    EXPECT_FALSE(features->property("modified").toBool());

    click(object("chipRemove_calt"));
    EXPECT_EQ(value("fontFeatures").toStringList(), words("-calt liga"));
    EXPECT_TRUE(ligatures->property("checked").toBool());
    settle();
    addFeature("calt");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga"));
    EXPECT_FALSE(features->property("modified").toBool());
    click(object("chipRemove_calt"));
    settle();
    // Without both, the codes are the same as after the switch, and the row goes.
    press(object("chipRemove_liga"), Qt::Key_Space);
    EXPECT_EQ(value("fontFeatures").toStringList(), words("-calt -liga"));
    EXPECT_FALSE(ligatures->property("checked").toBool());
    EXPECT_FALSE(features->isVisible());
    EXPECT_TRUE(ligatures->property("visualFocus").toBool());
    click(ligatures);
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga"));
}

TEST_F(AfterglowPagesTest, AnAddedFontFeatureReplacesItsOpposite)
{
    openFont(R"({"Font": {"features": ["-liga"]}})");
    addFeature("stylistic");
    EXPECT_EQ(object("chipField")->property("errorText").toString(),
              QStringLiteral("Use a code such as ss01 or cv01=2"));
    EXPECT_FALSE(m_controller->isDirty());
    click(object("chipCancel"));
    settle();
    addFeature("cv01=2");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt -liga cv01=2"));
    addFeature("liga=1");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga=1 cv01=2"));
    addFeature("liga");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga cv01=2"));
    // An off code is the same as the removal of the chip.
    addFeature("liga=0");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt -liga cv01=2"));
    EXPECT_EQ(featureChips(), words("calt cv01=2"));
    addFeature("-liga");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt -liga cv01=2"));
    addFeature("-calt");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("-calt -liga cv01=2"));
    EXPECT_FALSE(control(object("ligatures"), "QQuickSwitch")->property("checked").toBool());
    addFeature("calt");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt -liga cv01=2"));
    EXPECT_TRUE(control(object("ligatures"), "QQuickSwitch")->property("checked").toBool());
}

// HarfBuzz takes the codes in their order. So a code for all of the text comes before one for a part of it.
TEST_F(AfterglowPagesTest, AFontFeatureForAPartOfTheTextKeepsItsEffect)
{
    openFont(R"({"Font": {"features": ["-liga", "liga[0:2]"]}})");
    addFeature("ss01");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt -liga liga[0:2] ss01"));
    addFeature("liga");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga liga[0:2] ss01"));
}

TEST_F(AfterglowPagesTest, AnOffCodeForTheLastChipHidesTheFontFeatures)
{
    openFont(R"({"Font": {"features": ["-liga"]}})");
    addFeature("calt=0");
    EXPECT_EQ(value("fontFeatures").toStringList(), words("-calt -liga"));
    EXPECT_FALSE(object("fontFeatures")->isVisible());
    EXPECT_TRUE(control(object("ligatures"), "QQuickSwitch")->property("visualFocus").toBool());
}

TEST_F(AfterglowPagesTest, AResetOfTheFontFeaturesKeepsTheSwitch)
{
    openFont(R"({"Font": {"features": ["ss01", "-liga"]}})");
    QQuickItem* const features = object("fontFeatures");
    ASSERT_TRUE(QMetaObject::invokeMethod(features, "reset"));
    EXPECT_EQ(value("fontFeatures").toStringList(), words("calt liga"));
    EXPECT_FALSE(features->property("modified").toBool());
    m_window.reset();

    openFont(R"({"Font": {"features": ["ss01", "-calt", "-liga"]}})");
    ASSERT_TRUE(QMetaObject::invokeMethod(object("fontFeatures"), "reset"));
    EXPECT_EQ(value("fontFeatures").toStringList(), words("-calt -liga"));
    EXPECT_FALSE(object("fontFeatures")->isVisible());
}

TEST_F(AfterglowPagesTest, FallbackFontsMoveAndGo)
{
    openFont(R"({"Font": {"fallbackFamilies": ["One", "Two", "One"]}})");
    const auto grip = [this](const char* name) {
        return findItem(object(name), [](const QQuickItem* item) {
            return item->property("iconName").toString() == QLatin1String("grip");
        });
    };
    const auto families = [this] {
        return value("fontFallbackFamilies").toStringList();
    };
    grip("fallback-0")->forceActiveFocus(Qt::TabFocusReason);
    press(Qt::Key_Down, Qt::AltModifier);
    EXPECT_EQ(families(), words("Two One One"));
    // The font that moved keeps the focus.
    EXPECT_TRUE(QTest::qWaitFor([&] {
        return grip("fallback-1")->hasActiveFocus();
    }));
    settle();
    click(named(object("fallback-2"), "Remove"));
    EXPECT_EQ(families(), words("Two One"));
    EXPECT_TRUE(QTest::qWaitFor([&] {
        return object("fallback-1") && named(object("fallback-1"), "Remove")->hasActiveFocus();
    }));

    settle();
    click(object("addFallbackFont"));
    ASSERT_TRUE(object("fallbackMenu")->property("shown").toBool());
    const QString first =
        object("fallbackMenu")->property("items").toList().first().toMap().value(QStringLiteral("id")).toString();
    press(Qt::Key_Return);
    EXPECT_EQ(families(), words("Two One") << first);
    EXPECT_TRUE(QTest::qWaitFor([this] {
        return object("addFallbackFont")->hasActiveFocus();
    }));
    // A font that the list has is not in the menu again.
    click(object("addFallbackFont"));
    for (const QVariant& entry : object("fallbackMenu")->property("items").toList()) {
        EXPECT_NE(entry.toMap().value(QStringLiteral("id")).toString(), first);
    }
}

// The file gets the characters only when they are correct, and an entry that Afterglow does not read stays.
TEST_F(AfterglowPagesTest, ASymbolFontGetsItsCharacters)
{
    openFont(R"({"Font": {"symbolMap": {"U+E000-U+E0FF": "Icons", "nonsense": 5}}})");
    const auto field = [this](const char* name) {
        return control(object(name), "QQuickTextField");
    };
    const QVariantMap before = value("fontSymbolMap").toMap();
    EXPECT_FALSE(object("symbols-2"));
    // The page says what is wrong with the entry of the file.
    EXPECT_FALSE(field("symbols-1")->property("errorText").toString().isEmpty());

    click(object("addSymbolFont"));
    const QString family =
        object("symbolMenu")->property("items").toList().first().toMap().value(QStringLiteral("id")).toString();
    press(Qt::Key_Return);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return object("symbols-2") && field("symbols-2")->hasActiveFocus();
    }));
    EXPECT_FALSE(m_controller->isDirty());
    type("U+F0");
    QVariantMap added = before;
    added.insert(QStringLiteral("U+F0"), family);
    EXPECT_EQ(value("fontSymbolMap").toMap(), added);
    // Characters that are not complete have no part of them in the setting.
    type("U+F0-");
    EXPECT_EQ(value("fontSymbolMap").toMap(), before);
    // The same characters in a different spelling have a font already. A new row then has none.
    type("e000-u+e0ff");
    EXPECT_EQ(value("fontSymbolMap").toMap(), before);
    EXPECT_FALSE(m_controller->isDirty());
    EXPECT_EQ(field("symbols-2")->property("errorText"), QVariant(QString()));
    object("addSymbolFont")->forceActiveFocus(Qt::TabFocusReason);
    EXPECT_EQ(field("symbols-2")->property("errorText"),
              QVariant(QStringLiteral("These characters have a font already")));
    // The message is below the field, and not over the next row.
    settle();
    EXPECT_GT(object("symbols-2")->height(), object("symbols-0")->height() + 20);

    // The other font gets new characters, and its row stays in its place.
    field("symbols-0")->forceActiveFocus(Qt::TabFocusReason);
    type("E100");
    EXPECT_EQ(value("fontSymbolMap").toMap().value(QStringLiteral("E100")), QVariant(QStringLiteral("Icons")));
    EXPECT_FALSE(value("fontSymbolMap").toMap().contains(QStringLiteral("U+E000-U+E0FF")));
    EXPECT_TRUE(field("symbols-0")->hasActiveFocus());
    // The characters from before the change stay when the new ones are wrong.
    type("E200-");
    EXPECT_EQ(value("fontSymbolMap").toMap(), before);
    type("E200");
    EXPECT_NE(value("fontSymbolMap").toMap(), before);

    m_controller->discard();
    EXPECT_EQ(value("fontSymbolMap").toMap(), before);
    EXPECT_FALSE(object("symbols-2"));
    settle();
    click(named(object("symbols-0"), "Remove"));
    EXPECT_EQ(value("fontSymbolMap").toMap(), QVariantMap({{QStringLiteral("nonsense"), 5}}));
}

// Each setting of the page has its row, and the search finds it.
TEST_F(AfterglowPagesTest, EachColorSettingHasItsRow)
{
    open("colors", "ColorsPage.qml");
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
        EXPECT_FALSE(row(qPrintable(anchor))->property("modified").toBool()) << qPrintable(anchor);
    }
    ASSERT_TRUE(QMetaObject::invokeMethod(m_page, "revealAnchor", Q_ARG(QVariant, QStringLiteral("colorsPalette"))));
    EXPECT_TRUE(QTest::qWaitFor([this] {
        return row("colorsPalette")->isVisible();
    }));
}

// A value that the page has no option for stays as it is, also after a change of a different row and Apply.
TEST_F(AfterglowPagesTest, TheColorsPageShowsTheRealValues)
{
    openColors(R"({"Colors": {"theme": "light:one-light,dark:/x/Night.conf", "minimumContrast": 4.7,
        "foreground": "rgb:12/34/56", "cursor": "#ABC", "palette": ["#000000", "no color", 5]},
        "Window": {"colorScheme": "system"}})");
    EXPECT_EQ(control(row("colorsTheme"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("light:one-light,dark:/x/Night.conf")));
    EXPECT_EQ(readout(control(row("colorsMinimumContrast"), "QQuickSlider")), QStringLiteral("4.7"));
    EXPECT_TRUE(named(row("windowColorScheme"), "system"));
    EXPECT_EQ(colorButton(row("colorsForeground"))->property("color").value<QColor>(), QColor(0x12, 0x34, 0x56));
    EXPECT_FALSE(colorButton(row("colorsForeground"))->property("automatic").toBool());
    EXPECT_EQ(colorButton(row("colorsCursor"))->property("_value"), QVariant(QStringLiteral("#AABBCC")));
    EXPECT_FALSE(m_controller->isDirty());

    const QJsonObject colors = saved("Colors");
    click(named(row("windowColorScheme"), "On"));
    EXPECT_EQ(value("windowColorScheme"), QVariant(QStringLiteral("dark")));
    EXPECT_FALSE(named(row("windowColorScheme"), "system"));
    m_controller->apply();
    EXPECT_EQ(saved("Colors"), colors);
    EXPECT_EQ(saved("Window").value(QLatin1String("colorScheme")), QJsonValue(QStringLiteral("dark")));
}

// The first row of a group has no line above it, and each other row has one, also in a component of its own.
TEST_F(AfterglowPagesTest, ALineSeparatesTheRows)
{
    const auto check = [this](const char* page, int groups) {
        QHash<const QQuickItem*, QList<QQuickItem*>> rows;
        QList<QQuickItem*> items{m_page};
        while (!items.isEmpty()) {
            QQuickItem* const item = items.takeLast();
            items += item->childItems();
            if (!item->property("lineAbove").isValid() || !item->isVisible()) {
                continue;
            }
            const QQuickItem* group = item->parentItem();
            while (group && !group->property("expanded").isValid()
                   && !QByteArray(group->metaObject()->className()).startsWith("SettingGroup")
                   && !QByteArray(group->metaObject()->superClass()->className()).startsWith("SettingGroup")) {
                group = group->parentItem();
            }
            rows[group].append(item);
        }
        EXPECT_EQ(rows.size(), groups) << page;
        for (QList<QQuickItem*>& group : rows) {
            std::ranges::sort(group, {}, [](const QQuickItem* item) {
                return item->mapToScene({}).y();
            });
            for (QQuickItem* const item : std::as_const(group)) {
                EXPECT_EQ(item->childItems().constFirst()->isVisible(), item != group.constFirst())
                    << page << ": " << qPrintable(item->property("text").toString());
            }
        }
    };
    openFont(R"({"Font": {"symbolMap": {"U+E000": "Icons", "U+F000": "Signs"}, "fallbackFamilies": ["One", "Two"]}})");
    check("Font", 4);
    // The lines follow the rows that go and move.
    click(named(object("symbols-0"), "Remove"));
    settle();
    EXPECT_FALSE(object("symbols-1"));
    check("Font with one symbol font", 4);
    findItem(object("fallback-0"), [](const QQuickItem* item) {
        return item->property("iconName").toString() == QLatin1String("grip");
    })->forceActiveFocus(Qt::TabFocusReason);
    press(Qt::Key_Down, Qt::AltModifier);
    EXPECT_EQ(value("fontFallbackFamilies").toStringList(),
              QStringList({QStringLiteral("Two"), QStringLiteral("One")}));
    settle();
    check("Font with a moved font", 4);
    m_window.reset();
    openColors();
    check("Colors", 2);
}

TEST_F(AfterglowPagesTest, AThemeHasItsNameInWords)
{
    openColors();
    QQuickItem* const list = control(row("colorsTheme"), "QQuickComboBox");
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Follow desktop")));
    const QVariantList options = list->property("options").toList();
    const auto textOf = [&options](const char* value) {
        const auto it = std::ranges::find_if(options, [value](const QVariant& option) {
            return option.toMap().value(QStringLiteral("value")) == QVariant(QLatin1String(value));
        });
        return it == options.end() ? QString() : it->toMap().value(QStringLiteral("text")).toString();
    };
    EXPECT_EQ(textOf("phosphor-dark"), QStringLiteral("Phosphor Dark"));
    EXPECT_EQ(textOf("nord"), QStringLiteral("Nord"));
    press(list, Qt::Key_Down);
    EXPECT_EQ(value("colorsTheme"), options.at(1).toMap().value(QStringLiteral("value")));
    EXPECT_FALSE(value("colorsTheme").toString().isEmpty());
    ASSERT_TRUE(QMetaObject::invokeMethod(row("colorsTheme"), "reset"));
    EXPECT_FALSE(m_controller->isDirty());
}

// An automatic color opens the picker with one press, and it stays automatic until the user changes the color.
TEST_F(AfterglowPagesTest, AnAutomaticColorBecomesAColorOfTheUser)
{
    openColors();
    QQuickItem* const button = colorButton(row("colorsForeground"));
    ASSERT_TRUE(button->property("automatic").toBool());
    click(button);
    ASSERT_TRUE(button->property("open").toBool());
    EXPECT_FALSE(m_controller->isDirty());
    press(Qt::Key_Escape);
    ASSERT_TRUE(QTest::qWaitFor([button] {
        return !button->property("open").toBool();
    }));
    EXPECT_TRUE(button->property("automatic").toBool());
    EXPECT_FALSE(m_controller->isDirty());

    // The button closes the picker too.
    const QColor automatic = button->property("color").value<QColor>();
    click(button);
    ASSERT_TRUE(button->property("open").toBool());
    click(button);
    QTest::qWait(50);
    EXPECT_FALSE(button->property("open").toBool());
    EXPECT_TRUE(button->property("automatic").toBool());
    EXPECT_FALSE(m_controller->isDirty());

    click(button);
    pick("123456");
    EXPECT_EQ(value("colorsForeground"), QVariant(QStringLiteral("#123456")));
    EXPECT_TRUE(button->property("open").toBool());
    EXPECT_FALSE(button->property("automatic").toBool());
    press(Qt::Key_Escape);
    EXPECT_FALSE(button->property("automatic").toBool());
    ASSERT_TRUE(QMetaObject::invokeMethod(row("colorsForeground"), "reset"));
    EXPECT_TRUE(QTest::qWaitFor([button] {
        return button->property("automatic").toBool();
    }));
    EXPECT_EQ(button->property("color").value<QColor>(), automatic);
    EXPECT_FALSE(m_controller->isDirty());
}

// The default color is a color of the user too, and Afterglow then does not take the one of the desktop.
TEST_F(AfterglowPagesTest, TheDefaultColorCounts)
{
    openColors();
    for (const auto& [anchor, key, color] : {std::tuple("colorsForeground", "foreground", "d8d8d8"),
                                             {"colorsSearchMatchText", "searchMatchText", "101010"}}) {
        QQuickItem* const button = colorButton(row(anchor));
        click(button);
        pick(color);
        press(Qt::Key_Escape);
        settle();
        EXPECT_FALSE(button->property("automatic").toBool()) << anchor;
        EXPECT_EQ(button->property("color").value<QColor>(), QColor(QLatin1Char('#') + QLatin1String(color)));
        m_controller->apply();
        const QString own = saved("Colors").value(QLatin1String(key)).toString();
        EXPECT_EQ(SettingRules::hexColor(own), QLatin1Char('#') + QLatin1String(color));

        ASSERT_TRUE(QMetaObject::invokeMethod(row(anchor), "reset"));
        m_controller->apply();
        EXPECT_FALSE(saved("Colors").contains(QLatin1String(key))) << anchor;
    }
}

// The same for a default color that the user wrote into the file. A reset removes it.
TEST_F(AfterglowPagesTest, ADefaultColorInTheFileShowsAndGoesWithAReset)
{
    openColors(R"({"Colors": {"foreground": "#d8d8d8", "cursor": ""}})");
    QQuickItem* const text = row("colorsForeground");
    EXPECT_FALSE(colorButton(text)->property("automatic").toBool());
    EXPECT_TRUE(text->property("modified").toBool());
    EXPECT_TRUE(colorButton(row("colorsCursor"))->property("automatic").toBool());
    EXPECT_FALSE(row("colorsCursor")->property("modified").toBool());
    EXPECT_FALSE(m_controller->isDirty());

    ASSERT_TRUE(QMetaObject::invokeMethod(text, "reset"));
    EXPECT_TRUE(m_controller->isDirty());
    EXPECT_TRUE(colorButton(text)->property("automatic").toBool());
    m_controller->discard();
    EXPECT_FALSE(colorButton(text)->property("automatic").toBool());
    m_controller->resetToDefaults();
    m_controller->apply();
    EXPECT_FALSE(m_controller->isDirty());
    EXPECT_TRUE(colorButton(text)->property("automatic").toBool());
    EXPECT_FALSE(saved("Colors").contains(QLatin1String("foreground")));
}

// The colors of a theme replace the custom ones, so nothing can change these until there is no theme.
TEST_F(AfterglowPagesTest, AThemeDisablesTheCustomColors)
{
    openColors(R"({"Colors": {"theme": "nord", "foreground": "#ABC", "palette": ["#000"]}})");
    const char* const note = "This theme has its own colors";
    const QJsonObject colors = saved("Colors");
    ASSERT_TRUE(named(row("customColors"), note));
    // Few themes have colors for the search, and Afterglow then uses the ones of the user.
    const QStringList usable{QStringLiteral("colorsTheme"),           QStringLiteral("windowColorScheme"),
                             QStringLiteral("colorsMinimumContrast"), QStringLiteral("colorsBoldIsBright"),
                             QStringLiteral("colorsSearchMatch"),     QStringLiteral("colorsSearchCurrentMatch"),
                             QStringLiteral("colorsSearchMatchText")};
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_EQ(row(qPrintable(anchor))->isEnabled(), usable.contains(anchor)) << qPrintable(anchor);
    }

    // No press gets through, on the color, its reset button or the palette, and the tab key passes the rows.
    QQuickItem* const text = row("colorsForeground");
    EXPECT_TRUE(text->property("modified").toBool());
    EXPECT_EQ(colorButton(text)->property("_value"), QVariant(QStringLiteral("#AABBCC")));
    click(colorButton(text));
    EXPECT_FALSE(colorButton(text)->property("open").toBool());
    click(named(text, "Reset Text"));
    click(object("changePalette"));
    EXPECT_FALSE(object("palette-0")->isVisible());
    const QAccessibleInterface* const spoken = QAccessible::queryAccessibleInterface(colorButton(text));
    ASSERT_TRUE(spoken);
    EXPECT_TRUE(spoken->state().disabled);
    control(row("colorsTheme"), "QQuickComboBox")->forceActiveFocus(Qt::TabFocusReason);
    QQuickItem* const custom = row("customColors");
    bool headerHadFocus = false;
    bool searchHadFocus = false;
    for (int i = 0; i < 20; ++i) {
        press(Qt::Key_Tab);
        const QQuickItem* const focus = m_window->activeFocusItem();
        EXPECT_FALSE(focus && (text->isAncestorOf(focus) || row("colorsPalette")->isAncestorOf(focus)));
        searchHadFocus |= focus && row("colorsSearchMatch")->isAncestorOf(focus);
        headerHadFocus |= focus && focus->parentItem() == custom;
    }
    EXPECT_TRUE(headerHadFocus);
    EXPECT_TRUE(searchHadFocus);

    // The group itself still closes and opens.
    click(named(custom, note));
    EXPECT_FALSE(custom->property("expanded").toBool());
    click(named(custom, note));
    EXPECT_TRUE(custom->property("expanded").toBool());
    waitForMotion();
    EXPECT_FALSE(m_controller->isDirty());

    // Another change and Apply keep the colors in the file.
    click(named(row("windowColorScheme"), "On"));
    m_controller->apply();
    EXPECT_EQ(saved("Colors"), colors);

    ASSERT_TRUE(QMetaObject::invokeMethod(row("colorsTheme"), "reset"));
    EXPECT_FALSE(named(row("customColors"), note));
    EXPECT_TRUE(text->isEnabled());
    click(named(text, "Reset Text"));
    EXPECT_FALSE(text->property("modified").toBool());
    EXPECT_TRUE(row("colorsPalette")->property("modified").toBool());

    // Afterglow reads a name of only spaces as no theme.
    m_settings->setValue(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("  "));
    EXPECT_TRUE(text->isEnabled());
    m_settings->setValue(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("nord"));
    EXPECT_FALSE(text->isEnabled());
    EXPECT_TRUE(named(custom, note));
}

// Afterglow uses the custom colors when it finds no file for the theme.
TEST_F(AfterglowPagesTest, OnlyAThemeThatExistsDisablesTheCustomColors)
{
    const QString own = m_dir.filePath(QStringLiteral("own.json"));
    QFile file(own);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(R"({"foreground": "#ffffff"})");
    file.close();
    openColors(R"({"Colors": {"theme": "no-such-theme", "foreground": "#ABC"}})");
    const char* const note = "This theme has its own colors";
    QQuickItem* const text = row("colorsForeground");
    EXPECT_TRUE(text->isEnabled());
    EXPECT_FALSE(named(row("customColors"), note));

    // Without a desktop that is light, the dark half counts.
    const std::pair<QString, bool> cases[] = {
        {QStringLiteral("nord"), true},
        {own + QStringLiteral(".gone"), false},
        {own, true},
        {QStringLiteral("light:nord,dark:no-such-theme"), false},
        {QStringLiteral("light:no-such-theme,dark:nord"), true},
        {QStringLiteral("dark:"), false},
        {QStringLiteral("Plasma"), true},
    };
    for (const auto& [theme, hasColors] : cases) {
        m_settings->setValue(QStringLiteral("Colors"), QStringLiteral("theme"), theme);
        EXPECT_EQ(text->isEnabled(), !hasColors) << qPrintable(theme);
        EXPECT_EQ(named(row("customColors"), note) != nullptr, hasColors) << qPrintable(theme);
    }

    // The user removes the file, and comes back to the settings app.
    m_settings->setValue(QStringLiteral("Colors"), QStringLiteral("theme"), own);
    EXPECT_FALSE(text->isEnabled());
    ASSERT_TRUE(QFile::remove(own));
    Q_EMIT qGuiApp->applicationStateChanged(Qt::ApplicationActive);
    EXPECT_TRUE(text->isEnabled());
}

// A change of one color of the palette leaves the other entries as they are, also those that are no color.
TEST_F(AfterglowPagesTest, APaletteColorChangesAlone)
{
    openColors(R"({"Colors": {"palette": ["#000", "no color"]}})");
    EXPECT_FALSE(object("palette-0")->isVisible());
    click(object("changePalette"));
    waitForMotion();
    ASSERT_TRUE(object("palette-15")->isVisible());
    EXPECT_EQ(object("palette-0")->property("color").value<QColor>(), QColor(Qt::black));
    EXPECT_EQ(object("palette-1")->property("color").value<QColor>(), QColor(0xcc, 0x55, 0x55));
    EXPECT_FALSE(m_controller->isDirty());

    click(object("palette-3"));
    EXPECT_TRUE(object("palette-3")->property("open").toBool());
    pick("010203");
    EXPECT_EQ(value("colorsPalette").toStringList(),
              QStringList({QStringLiteral("#000"), QStringLiteral("no color"), QStringLiteral("#55cc55"),
                           QStringLiteral("#010203")}));
    press(Qt::Key_Escape);
    m_controller->discard();
    EXPECT_EQ(object("palette-3")->property("color").value<QColor>(), QColor(0xcd, 0xcd, 0x55));

    // Color 8 with its default color, in a palette that is the default one before
    m_controller->resetToDefaults();
    settle();
    click(object("palette-8"));
    pick("555555");
    EXPECT_TRUE(row("colorsPalette")->property("modified").toBool());
    EXPECT_EQ(object("palette-8")->property("color").value<QColor>(), QColor(0x55, 0x55, 0x55));
}

TEST_F(AfterglowPagesTest, MinimumContrastIsOffAtItsLowestPlace)
{
    openColors(R"({"Colors": {"minimumContrast": 1.5, "boldIsBright": true}})");
    QQuickItem* const contrast = control(row("colorsMinimumContrast"), "QQuickSlider");
    press(contrast, Qt::Key_Left);
    EXPECT_EQ(value("colorsMinimumContrast"), QVariant(1.0));
    EXPECT_EQ(readout(contrast), QStringLiteral("Off"));
    QQuickItem* const bold = control(row("colorsBoldIsBright"), "QQuickSwitch");
    EXPECT_TRUE(bold->property("checked").toBool());
    click(bold);
    EXPECT_EQ(value("colorsBoldIsBright"), QVariant(false));
}

/// Installs fonts for this program: the two test fonts, and one whose characters are pictures of 8 by 8 pixels. The
/// fonts of the computer stay. Fontconfig reads this before the first font.
[[nodiscard]] bool installFonts(const QTemporaryDir& folder)
{
    QByteArray pixels =
        "STARTFONT 2.1\nFONT -test-Test Pixels-Medium-R-Normal--8-80-75-75-C-80-ISO10646-1\n"
        "SIZE 8 75 75\nFONTBOUNDINGBOX 8 8 0 0\nSTARTPROPERTIES 3\nFAMILY_NAME \"Test Pixels\"\n"
        "FONT_ASCENT 8\nFONT_DESCENT 0\nENDPROPERTIES\nCHARS 94\n";
    for (int code = '!'; code <= '~'; ++code) {
        const QByteArray number = QByteArray::number(code);
        pixels += "STARTCHAR c" + number + "\nENCODING " + number
            + "\nSWIDTH 960 0\nDWIDTH 8 0\nBBX 8 8 0 0\nBITMAP\nFF\n81\n81\n81\n81\n81\n81\nFF\nENDCHAR\n";
    }
    pixels += "ENDFONT\n";
    const QString config = qEnvironmentVariable("FONTCONFIG_FILE", QStringLiteral("/etc/fonts/fonts.conf"));
    // Many computers refuse fonts without outlines, so this one is accepted by name.
    const QString text = QStringLiteral(
                             "<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n"
                             "<fontconfig><include ignore_missing=\"yes\">%1</include><dir>%2</dir><dir>%3</dir>"
                             "<cachedir>%2/cache</cachedir><selectfont><acceptfont><pattern><patelt name=\"family\">"
                             "<string>Test Pixels</string></patelt></pattern></acceptfont></selectfont></fontconfig>\n")
                             .arg(config.toHtmlEscaped(), folder.path().toHtmlEscaped(),
                                  QStringLiteral(AFTERGLOW_TEST_FONTS).toHtmlEscaped());
    const auto write = [&folder](const char* name, const QByteArray& bytes) {
        QFile file(folder.filePath(QLatin1String(name)));
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    return write("pixels.bdf", pixels) && write("fonts.conf", text.toUtf8())
        && qputenv("FONTCONFIG_FILE", QFile::encodeName(folder.filePath(QStringLiteral("fonts.conf"))));
}

} // namespace
TEST_F(AfterglowPagesTest, EachWindowSettingHasItsRow)
{
    openWindow();
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    EXPECT_FALSE(row("windowBlur")->isEnabled());
    EXPECT_FALSE(row("windowRestoreScrollback")->isEnabled());
    EXPECT_FALSE(m_controller->isDirty());
}

// A value that the page has no step for stays as it is, also after a change of a different row and Apply.
TEST_F(AfterglowPagesTest, TheWindowPageShowsTheRealValues)
{
    openWindow(R"({"Window": {"backgroundOpacity": 0.873, "scrollbarHideDelay": 1234, "focusFrameWidth": 0,
        "tabBar": "never", "initialColumns": 137, "restoreAfterLogout": true, "restoreScrollback": 12345},
        "Colors": {"unfocusedDim": 0.255, "popupDim": 0, "focusFrame": "#ABC"}})");
    const auto slider = [this](const char* anchor) {
        return readout(control(row(anchor), "QQuickSlider"));
    };
    EXPECT_EQ(slider("windowBackgroundOpacity"), QStringLiteral("87.3"));
    EXPECT_TRUE(slider("windowScrollbarHideDelay").startsWith(QStringLiteral("1.234")));
    EXPECT_EQ(slider("windowFocusFrameWidth"), QStringLiteral("Off"));
    EXPECT_EQ(slider("colorsUnfocusedDim"), QStringLiteral("25.5"));
    EXPECT_EQ(slider("colorsPopupDim"), QStringLiteral("Off"));
    EXPECT_EQ(object("columns")->property("displayText"), QVariant(QStringLiteral("137")));
    EXPECT_EQ(control(row("windowRestoreScrollback"), "QQuickSpinBox")->property("value"), QVariant(12345));
    EXPECT_EQ(colorButton(row("colorsFocusFrame"))->property("_value"), QVariant(QStringLiteral("#AABBCC")));
    EXPECT_TRUE(row("windowBlur")->isEnabled());
    EXPECT_FALSE(m_controller->isDirty());

    QJsonObject window = saved("Window");
    const QJsonObject colors = saved("Colors");
    click(control(row("windowBlur"), "QQuickSwitch"));
    m_controller->apply();
    window.insert(QLatin1String("blur"), true);
    EXPECT_EQ(saved("Window"), window);
    EXPECT_EQ(saved("Colors"), colors);
}

// The lowest place is the automatic dimming, and the next one is no dimming.
TEST_F(AfterglowPagesTest, TheDimmingHasTwoWords)
{
    openWindow();
    QQuickItem* const slider = control(row("colorsUnfocusedDim"), "QQuickSlider");
    EXPECT_EQ(readout(slider), QStringLiteral("Automatic"));
    press(slider, Qt::Key_Right);
    EXPECT_EQ(value("colorsUnfocusedDim"), QVariant(0.0));
    EXPECT_EQ(readout(slider), QStringLiteral("Off"));
    press(slider, Qt::Key_Right);
    EXPECT_EQ(value("colorsUnfocusedDim"), QVariant(0.01));
    press(slider, Qt::Key_Left);
    press(slider, Qt::Key_Left);
    EXPECT_EQ(value("colorsUnfocusedDim"), QVariant(-1.0));
    EXPECT_FALSE(row("colorsUnfocusedDim")->property("modified").toBool());
}

TEST_F(AfterglowPagesTest, TheHideDelayIsInSeconds)
{
    openWindow();
    press(control(row("windowScrollbarHideDelay"), "QQuickSlider"), Qt::Key_Right);
    EXPECT_EQ(value("windowScrollbarHideDelay").toInt(), 1300);
}

TEST_F(AfterglowPagesTest, TheSizeOfAWindowHasTwoNumbersAndOneReset)
{
    openWindow();
    QQuickItem* const size = row("windowStartMode")->parentItem()->childItems().at(1);
    press(object("columns"), Qt::Key_Up);
    EXPECT_EQ(value("windowInitialColumns").toInt(), 101);
    click(object("rows"));
    type("40");
    press(Qt::Key_Return);
    EXPECT_EQ(value("windowInitialRows").toInt(), 40);
    EXPECT_TRUE(size->property("modified").toBool());
    click(named(size, "Reset Size"));
    EXPECT_EQ(value("windowInitialColumns").toInt(), 100);
    EXPECT_EQ(value("windowInitialRows").toInt(), 30);
    EXPECT_FALSE(size->property("modified").toBool());
}

TEST_F(AfterglowPagesTest, ALargeNumberGoesToTheNextStep)
{
    openWindow(R"({"Window": {"restoreAfterLogout": true, "restoreScrollback": 12345}})");
    QQuickItem* const box = control(row("windowRestoreScrollback"), "QQuickSpinBox");
    press(box, Qt::Key_Up);
    EXPECT_EQ(value("windowRestoreScrollback").toInt(), 13000);
    press(box, Qt::Key_Down);
    press(box, Qt::Key_Down);
    EXPECT_EQ(value("windowRestoreScrollback").toInt(), 11000);
    m_controller->discard();
    press(box, Qt::Key_Down);
    EXPECT_EQ(value("windowRestoreScrollback").toInt(), 12000);
    // The locale puts a separator into a large number, and the user can type it too.
    click(box);
    type("1,000,000");
    press(Qt::Key_Return);
    EXPECT_EQ(value("windowRestoreScrollback").toInt(), 1000000);
    type("2000000");
    press(Qt::Key_Return);
    EXPECT_EQ(value("windowRestoreScrollback").toInt(), 1000000);
}

// A text that changes nothing leaves no trace for the next step. Without Return, a step starts at the number of the
// file.
TEST_F(AfterglowPagesTest, AStepAfterATypedNumberGoesToTheNextStep)
{
    openWindow(R"({"Window": {"restoreAfterLogout": true, "restoreScrollback": 12345}})");
    QQuickItem* const box = control(row("windowRestoreScrollback"), "QQuickSpinBox");
    for (const char* const text : {"12345", "1.5", "1,5"}) {
        click(box);
        type(text);
        press(Qt::Key_Return);
        EXPECT_FALSE(m_controller->isDirty()) << text;
        press(Qt::Key_Up);
        EXPECT_EQ(value("windowRestoreScrollback").toInt(), 13000) << text;
        m_controller->discard();
    }
    type("20000");
    press(Qt::Key_Up);
    EXPECT_EQ(value("windowRestoreScrollback").toInt(), 13000);

    QQuickItem* const columns = object("columns");
    for (const int step : {99, 98}) {
        press(columns, Qt::Key_Down);
        EXPECT_EQ(value("windowInitialColumns").toInt(), step);
    }
    click(columns);
    type("99");
    press(Qt::Key_Return);
    press(Qt::Key_Up);
    EXPECT_EQ(value("windowInitialColumns").toInt(), 100);
}

// These locales separate digits with a narrow space and a curved apostrophe, which a keyboard does not have.
TEST_F(AfterglowPagesTest, ANumberHasThePlainSeparatorsOfAKeyboard)
{
    openWindow(R"({"Window": {"restoreAfterLogout": true}})");
    QQuickItem* const box = control(row("windowRestoreScrollback"), "QQuickSpinBox");
    for (const auto& [locale, text] :
         {std::pair("fr_FR", "20 000"), std::pair("de_CH", "20'000"), std::pair("ar_EG", "20000")}) {
        ASSERT_TRUE(box->setProperty("locale", QLocale(QLatin1String(locale))));
        click(box);
        EXPECT_TRUE(box->property("contentItem").value<QQuickItem*>()->property("acceptableInput").toBool()) << locale;
        type(text);
        press(Qt::Key_Return);
        EXPECT_EQ(value("windowRestoreScrollback").toInt(), 20000) << locale;
        // One more digit goes to the end of the text that the box itself wrote.
        m_controller->discard();
        press(Qt::Key_End);
        press(Qt::Key_Backspace);
        press(Qt::Key_5);
        press(Qt::Key_Return);
        EXPECT_EQ(value("windowRestoreScrollback").toInt(), 10005) << locale;
        m_controller->discard();
    }
}

// The dialog of the desktop gives the folder. Here a test ends it.
TEST_F(AfterglowPagesTest, TheStartingFolderComesFromADialog)
{
    const QString gone = m_dir.filePath(QStringLiteral("gone"));
    const QString made = m_dir.filePath(QString::fromUtf8("100 % ä#?"));
    ASSERT_TRUE(QDir().mkpath(made));
    openWindow(R"({"Window": {"workingDirectory": ")" + gone.toUtf8() + R"("}})");
    QQuickItem* const list = control(row("windowWorkingDirectory"), "QQuickComboBox");
    EXPECT_EQ(list->property("displayText"), QVariant(gone));

    const auto dialog = [this, list](const char* result, const QUrl& folder) {
        EXPECT_TRUE(QMetaObject::invokeMethod(list, "picked", Q_ARG(QVariant, QVariant::fromValue(nullptr))));
        QObject* const opened = m_page->findChild<QObject*>(QStringLiteral("folderDialog"));
        ASSERT_TRUE(opened);
        EXPECT_TRUE(opened->property("visible").toBool());
        opened->setProperty("selectedFolder", folder);
        EXPECT_TRUE(QMetaObject::invokeMethod(opened, result));
        EXPECT_FALSE(opened->property("visible").toBool());
    };
    dialog("reject", QUrl::fromLocalFile(made));
    EXPECT_FALSE(m_controller->isDirty());
    EXPECT_EQ(list->property("displayText"), QVariant(gone));

    dialog("accept", QUrl::fromLocalFile(made));
    EXPECT_EQ(value("windowWorkingDirectory"), QVariant(made));
    EXPECT_EQ(list->property("displayText"), QVariant(made));

    ASSERT_TRUE(QMetaObject::invokeMethod(list, "picked", Q_ARG(QVariant, QStringLiteral("home"))));
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Home")));
    ASSERT_TRUE(QMetaObject::invokeMethod(row("windowWorkingDirectory"), "reset"));
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Same as current pane")));

    EXPECT_EQ(m_controller->folderUrl(made), QUrl::fromLocalFile(made));
    EXPECT_EQ(m_controller->folderUrl(QStringLiteral("~/")), QUrl::fromLocalFile(QDir::homePath()));
    EXPECT_EQ(m_controller->folderUrl(gone), QUrl::fromLocalFile(QDir::homePath()));
    EXPECT_EQ(m_controller->localPath(QUrl(QStringLiteral("smb://host/share"))), QString());
}

// A key on a closed list picks an option at once. Here it must not open the dialog or replace the path of the user.
TEST_F(AfterglowPagesTest, AKeyOpensTheListOfTheStartingFolder)
{
    openWindow(R"({"Window": {"workingDirectory": "/srv/work"}})");
    QQuickItem* const list = control(row("windowWorkingDirectory"), "QQuickComboBox");
    auto* const popup = list->property("popup").value<QObject*>();
    ASSERT_TRUE(popup);
    for (const Qt::Key key : {Qt::Key_Down, Qt::Key_Up, Qt::Key_Home, Qt::Key_End, Qt::Key_S}) {
        press(list, key);
        EXPECT_TRUE(popup->property("visible").toBool()) << key;
        EXPECT_FALSE(m_controller->isDirty()) << key;
        ASSERT_TRUE(QMetaObject::invokeMethod(popup, "close"));
        ASSERT_TRUE(QTest::qWaitFor([popup] {
            return !popup->property("visible").toBool();
        }));
    }
    EXPECT_FALSE(m_page->findChild<QObject*>(QStringLiteral("folderDialog")));
    // The open list has no highlighted entry, so Return picks none.
    press(list, Qt::Key_Down);
    press(Qt::Key_Return);
    EXPECT_FALSE(m_controller->isDirty());
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("/srv/work")));
}

// "Cursor" alone does not tell what the row or its reset button is about.
TEST_F(AfterglowPagesTest, AScreenReaderHearsTheGroupOfARow)
{
    openBehavior(R"({"Terminal": {"cursorBlinkInterval": 700}})");
    const auto name = [](QQuickItem* item) {
        QAccessibleInterface* const accessible = QAccessible::queryAccessibleInterface(item);
        return accessible ? accessible->text(QAccessible::Name) : QString();
    };
    QQuickItem* const speed = row("terminalCursorBlinkInterval");
    EXPECT_EQ(name(speed), QStringLiteral("Blink speed, Cursor"));
    EXPECT_EQ(name(named(speed, "Reset Cursor")), QStringLiteral("Reset Blink speed, Cursor"));
    EXPECT_EQ(name(row("terminalCursorShape")), QStringLiteral("Cursor shape"));
}

TEST_F(AfterglowPagesTest, ALongPathLeavesTheNameOfTheRowInView)
{
    openWindow(QByteArray(R"({"Window": {"workingDirectory": "/)") + QByteArray(200, 'w') + R"("}})");
    QQuickItem* const folder = row("windowWorkingDirectory");
    QQuickItem* const list = control(folder, "QQuickComboBox");
    EXPECT_LE(list->width(), folder->width() * 0.6);
    QQuickItem* const reset = named(folder, "Reset Starting folder");
    ASSERT_TRUE(reset);
    EXPECT_GT(reset->mapToItem(folder, QPointF()).x(), 0);
}

// A theme always gives the divider and the popup border. The frame of the active pane is the one of the user.
TEST_F(AfterglowPagesTest, AThemeDisablesTheColorsThatItGives)
{
    openWindow(R"({"Colors": {"theme": "nord", "divider": "#ABC", "focusFrame": "#DEF"}})");
    const char* const note = "This theme has its own colors";
    for (const char* const anchor : {"colorsDivider", "colorsPopupBorder"}) {
        EXPECT_FALSE(row(anchor)->isEnabled()) << anchor;
        EXPECT_TRUE(named(row(anchor), note)) << anchor;
    }
    EXPECT_TRUE(row("colorsFocusFrame")->isEnabled());
    EXPECT_FALSE(named(row("colorsFocusFrame"), note));
    EXPECT_EQ(colorButton(row("colorsDivider"))->property("_value"), QVariant(QStringLiteral("#AABBCC")));
    click(colorButton(row("colorsDivider")));
    EXPECT_FALSE(colorButton(row("colorsDivider"))->property("open").toBool());
    click(named(row("colorsDivider"), "Reset Pane divider"));
    EXPECT_FALSE(m_controller->isDirty());

    m_settings->setValue(QStringLiteral("Colors"), QStringLiteral("theme"), QStringLiteral("no-such-theme"));
    EXPECT_TRUE(row("colorsDivider")->isEnabled());
    EXPECT_FALSE(named(row("colorsDivider"), note));
    EXPECT_TRUE(row("colorsPopupBorder")->isEnabled());
}

TEST_F(AfterglowPagesTest, TheProfilesAreTheFilesBesideTheConfigFile)
{
    const Afterglow::Test::Saved home("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    const QDir profiles(PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME))
                        + QStringLiteral("/profiles"));
    ASSERT_TRUE(profiles.path().startsWith(m_dir.path()));
    ASSERT_TRUE(profiles.mkpath(QStringLiteral(".")));
    for (const char* const name : {"work.json", "demo.json", "no name.json", "notes.txt"}) {
        ASSERT_TRUE(QFile(profiles.filePath(QLatin1String(name))).open(QIODevice::WriteOnly));
    }
    openWindow(R"({"Window": {"profile": "gone"}})");
    QQuickItem* const list = control(row("windowProfile"), "QQuickComboBox");
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("gone")));
    QStringList texts;
    for (const QVariant& option : list->property("options").toList()) {
        texts << option.toMap().value(QStringLiteral("text")).toString();
    }
    EXPECT_EQ(texts, QStringList({QStringLiteral("None"), QStringLiteral("demo"), QStringLiteral("work")}));

    ASSERT_TRUE(QMetaObject::invokeMethod(list, "picked", Q_ARG(QVariant, QStringLiteral("work"))));
    EXPECT_EQ(value("windowProfile"), QVariant(QStringLiteral("work")));
    ASSERT_TRUE(QMetaObject::invokeMethod(row("windowProfile"), "reset"));
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("None")));

    // The user makes a profile, and comes back to the settings app.
    ASSERT_TRUE(QFile(profiles.filePath(QStringLiteral("new.json"))).open(QIODevice::WriteOnly));
    Q_EMIT qGuiApp->applicationStateChanged(Qt::ApplicationActive);
    EXPECT_EQ(list->property("options").toList().size(), 4);
}

/// Takes the folders that a page opens, in place of the file manager.
class FolderOpener : public QObject
{
    Q_OBJECT

public:
    FolderOpener()
    {
        QDesktopServices::setUrlHandler(QStringLiteral("file"), this, "open");
    }
    ~FolderOpener() override
    {
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    }
    QList<QUrl> opened;

public Q_SLOTS:
    void open(const QUrl& url)
    {
        opened << url;
    }
};

TEST_F(AfterglowPagesTest, TheFolderOfTheProfilesOpens)
{
    const Afterglow::Test::Saved home("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    const QString folder =
        PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME)) + QStringLiteral("/profiles");
    ASSERT_TRUE(folder.startsWith(m_dir.path()));
    FolderOpener opener;
    openWindow();
    QQuickItem* const message = object("profilesMessage");
    ASSERT_TRUE(message);
    // The page makes the folder, because the user wants to put the first file in it.
    click(object("editProfiles"));
    EXPECT_TRUE(QFileInfo(folder).isDir());
    EXPECT_EQ(opener.opened, QList<QUrl>{QUrl::fromLocalFile(folder)});
    EXPECT_FALSE(message->isVisible());
    EXPECT_FALSE(m_controller->isDirty());

    // Something that is no folder is in the way.
    ASSERT_TRUE(QDir(folder).removeRecursively());
    ASSERT_TRUE(QFile(folder).open(QIODevice::WriteOnly));
    click(object("editProfiles"));
    EXPECT_EQ(opener.opened.size(), 1);
    EXPECT_TRUE(message->isVisible());
    ASSERT_TRUE(QFile::remove(folder));
    click(object("editProfiles"));
    EXPECT_FALSE(message->isVisible());
}

TEST_F(AfterglowPagesTest, EachMouseSettingHasItsRow)
{
    openMouse();
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    EXPECT_FALSE(m_controller->isDirty());
}

TEST_F(AfterglowPagesTest, TheMousePageShowsTheRealValues)
{
    openMouse(R"({"Mouse": {"rightClick": "extend", "middleClick": "none", "touchScrollMultiplier": -1.234,
        "momentumScroll": 0.955, "commandOutputClick": "select"}, "Terminal": {"scrollLines": 7,
        "wordSeparators": " ,;"}, "Links": {"modifier": "super"}, "Hints": {"alphabet": "ABC"}})");
    const auto slider = [this](const char* anchor) {
        return readout(control(row(anchor), "QQuickSlider"));
    };
    const auto text = [this](const char* anchor) {
        return control(row(anchor), "QQuickTextField")->property("text").toString();
    };
    EXPECT_TRUE(slider("mouseTouchScrollMultiplier").startsWith(QStringLiteral("-123.4")));
    EXPECT_EQ(slider("mouseMomentumScroll"), QStringLiteral("95.5"));
    EXPECT_TRUE(slider("terminalScrollLines").startsWith(QStringLiteral("7")));
    EXPECT_EQ(text("terminalWordSeparators"), QStringLiteral(" ,;"));
    EXPECT_EQ(text("hintsAlphabet"), QStringLiteral("ABC"));
    EXPECT_EQ(control(row("linksModifier"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("Meta")));
    EXPECT_FALSE(m_controller->isDirty());

    const QJsonObject before = saved("Mouse");
    click(named(row("mouseRightClick"), "Copy or paste"));
    m_controller->apply();
    QJsonObject after = saved("Mouse");
    EXPECT_EQ(after.value(QLatin1String("rightClick")), QJsonValue(QStringLiteral("copy-or-paste")));
    after.insert(QLatin1String("rightClick"), QStringLiteral("extend"));
    EXPECT_EQ(after, before);
    EXPECT_EQ(saved("Hints").value(QLatin1String("alphabet")), QJsonValue(QStringLiteral("ABC")));
}

TEST_F(AfterglowPagesTest, TheUserHoldsTheKeysForTheCommandOutput)
{
    openMouse(R"({"Mouse": {"commandOutputModifier": " Alt+SHIFT", "dragSelection": false}})");
    QQuickItem* const keys = row("mouseCommandOutputModifier");
    ASSERT_TRUE(keys);
    QQuickItem* const list = findItem(keys, [](const QQuickItem* item) {
        return item->property("capturing").isValid();
    });
    ASSERT_TRUE(list);
    const auto chip = [list] {
        return control(list, "QQuickAbstractButton");
    };
    const auto shown = [&chip] {
        return QQmlProperty::read(chip(), QStringLiteral("Accessible.name"), qmlContext(chip())).toString();
    };
    // Not QTest::keyPress(), which also presses the modifiers of the event.
    const auto send = [this](QEvent::Type type, Qt::Key key, Qt::KeyboardModifiers held) {
        QKeyEvent event(type, key, held);
        QCoreApplication::sendEvent(m_window.get(), &event);
    };
    const auto down = [&send](Qt::Key key, Qt::KeyboardModifiers held = {}) {
        send(QEvent::KeyPress, key, held);
    };
    const auto up = [&send](Qt::Key key, Qt::KeyboardModifiers held) {
        send(QEvent::KeyRelease, key, held);
    };
    const auto isCapturing = [list] {
        return list->property("capturing").toInt() == 0;
    };
    EXPECT_EQ(shown(), QStringLiteral("Shift + Alt"));
    // One combination: nothing to add or to remove.
    EXPECT_FALSE(named(keys, "Add a trigger"));
    EXPECT_FALSE(m_controller->isDirty());

    // Another setting leaves the text in the file as it is.
    click(control(row("mouseDragSelection"), "QQuickSwitch"));
    m_controller->apply();
    EXPECT_EQ(saved("Mouse").value(QLatin1String("commandOutputModifier")), QJsonValue(QStringLiteral(" Alt+SHIFT")));

    // Escape and another place change nothing. A held Escape stays in the row.
    click(chip());
    EXPECT_TRUE(isCapturing());
    press(Qt::Key_Escape);
    EXPECT_FALSE(isCapturing());
    EXPECT_TRUE(chip()->hasActiveFocus());
    QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier, QString(), true);
    QCoreApplication::sendEvent(m_window.get(), &repeat);
    EXPECT_TRUE(repeat.isAccepted());
    click(chip());
    row("mouseDragSelection")->forceActiveFocus();
    EXPECT_FALSE(isCapturing());
    EXPECT_FALSE(m_controller->isDirty());

    // A key that is no modifier spoils the combination, and the capture goes on.
    press(chip(), Qt::Key_Space);
    EXPECT_TRUE(isCapturing());
    down(Qt::Key_Control);
    down(Qt::Key_K, Qt::ControlModifier);
    up(Qt::Key_K, Qt::ControlModifier);
    up(Qt::Key_Control, Qt::ControlModifier);
    EXPECT_TRUE(isCapturing());
    EXPECT_FALSE(m_controller->isDirty());

    // The release of such a key takes nothing, also with a modifier that came after it.
    down(Qt::Key_K);
    down(Qt::Key_Shift);
    up(Qt::Key_K, Qt::ShiftModifier);
    EXPECT_TRUE(isCapturing());
    EXPECT_FALSE(m_controller->isDirty());

    // Another window stops the capture. Back in this one, the keys have the focus.
    QWindow other;
    other.show();
    other.requestActivate();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&other));
    EXPECT_FALSE(isCapturing());
    m_window->requestActivate();
    ASSERT_TRUE(QTest::qWaitForWindowActive(m_window.get()));
    EXPECT_TRUE(chip()->hasActiveFocus());
    EXPECT_FALSE(m_controller->isDirty());
    press(Qt::Key_Space);
    EXPECT_TRUE(isCapturing());

    // The first release takes all keys. The keyboard state of an event is the one before it, as on Wayland.
    down(Qt::Key_Meta);
    down(Qt::Key_Control, Qt::MetaModifier);
    EXPECT_FALSE(m_controller->isDirty());
    up(Qt::Key_Meta, Qt::MetaModifier | Qt::ControlModifier);
    EXPECT_FALSE(isCapturing());
    up(Qt::Key_Control, Qt::ControlModifier);
    EXPECT_EQ(value("mouseCommandOutputModifier"), QVariant(QStringLiteral("ctrl+super")));
    EXPECT_EQ(shown(), QStringLiteral("Ctrl + Meta"));
    EXPECT_TRUE(chip()->hasActiveFocus());
    // The user came with the keyboard, so the ring shows.
    EXPECT_TRUE(chip()->property("visualFocus").toBool());
    m_controller->apply();
    EXPECT_EQ(saved("Mouse").value(QLatin1String("commandOutputModifier")), QJsonValue(QStringLiteral("ctrl+super")));

    // The common layouts give Alt after Shift the key Meta.
    press(Qt::Key_Space);
    down(Qt::Key_Shift);
    down(Qt::Key_Meta, Qt::ShiftModifier);
    up(Qt::Key_Meta, Qt::ShiftModifier | Qt::AltModifier);
    EXPECT_EQ(value("mouseCommandOutputModifier"), QVariant(QStringLiteral("shift+alt")));

    m_controller->resetAnchors({QStringLiteral("mouseCommandOutputModifier")});
    EXPECT_EQ(shown(), QStringLiteral("Ctrl + Shift"));
}

TEST_F(AfterglowPagesTest, ThePointerHasItsRowOnlyNextToPlasmaZones)
{
    openMouse();
    QQuickItem* const pointer = row("terminalHideMouseWhileTyping");
    ASSERT_TRUE(pointer);
    const bool standard = value("terminalHideMouseWhileTyping").toBool();
    // The rows are in the order of the storybook.
    const auto top = [this](const char* anchor) {
        return row(anchor)->mapToScene({}).y();
    };
    EXPECT_GT(top("terminalHideMouseWhileTyping"), top("mouseDragSelection"));
    EXPECT_LT(top("terminalHideMouseWhileTyping"), top("mouseCommandOutputClick"));
    click(control(pointer, "QQuickSwitch"));
    EXPECT_EQ(value("terminalHideMouseWhileTyping"), QVariant(!standard));
    m_controller->apply();
    EXPECT_EQ(saved("Terminal").value(QLatin1String("hideMouseWhileTyping")), QJsonValue(!standard));
}

TEST_F(AfterglowPagesTest, ASettingWithoutARowStaysAfterAReset)
{
    m_modules = {QStringLiteral("afterglow"), QStringLiteral("phosphor")};
    openMouse(R"({"Terminal": {"hideMouseWhileTyping": true, "scrollLines": 7},
        "Links": {"openWith": "browser", "detectPaths": false}, "Hints": {"patterns": [{"pattern": "x+"}]}})");
    EXPECT_FALSE(row("terminalHideMouseWhileTyping"));
    m_controller->resetToDefaults();
    m_controller->apply();
    EXPECT_FALSE(saved("Terminal").contains(QLatin1String("scrollLines")));
    EXPECT_EQ(saved("Terminal").value(QLatin1String("hideMouseWhileTyping")), QJsonValue(true));
    EXPECT_EQ(saved("Links"), QJsonObject());
    EXPECT_EQ(saved("Hints"), QJsonObject());
}

TEST_F(AfterglowPagesTest, TheLinksOpenInAProgramOrWithACommandOfTheUser)
{
    openMouse(R"({"Links": {"openWith": "firefox --new-tab", "detectPaths": false,
        "openFilesWith": ["my edit", "-l", "a \"b\"", "", "{file}"], "searchUrl": ""}})");
    const auto option = [this](const char* anchor) {
        return control(row(anchor), "QQuickComboBox");
    };
    const auto field = [this](const char* anchor) {
        return findItem(row(anchor), [](const QQuickItem* item) {
            return item->objectName() == QLatin1String("ownValueField");
        });
    };
    const auto text = [&field](const char* anchor) {
        return field(anchor)->property("text").toString();
    };
    for (const char* const anchor : {"linksOpenWith", "linksOpenFilesWith", "linksSearchUrl"}) {
        EXPECT_TRUE(field(anchor)->isVisible()) << anchor;
    }
    EXPECT_EQ(text("linksOpenWith"), QStringLiteral("firefox --new-tab"));
    EXPECT_EQ(text("linksOpenFilesWith"), QStringLiteral(R"("my edit" -l "a """b"""" "" {file})"));
    EXPECT_EQ(text("linksSearchUrl"), QString());
    EXPECT_FALSE(m_controller->isDirty());

    QJsonObject expected = saved("Links");
    const auto apply = [&] {
        m_controller->apply();
        EXPECT_EQ(saved("Links"), expected) << QJsonDocument(saved("Links")).toJson().constData();
    };
    click(control(row("linksDetectPaths"), "QQuickSwitch"));
    expected.remove(QLatin1String("detectPaths"));
    apply();

    // The entries of the list, with their values.
    const auto pick = [&option](const char* anchor, int index) {
        ASSERT_TRUE(QMetaObject::invokeMethod(option(anchor), "activated", Q_ARG(int, index)));
    };
    pick("linksOpenWith", 1);
    expected.insert(QLatin1String("openWith"), QStringLiteral("firefox"));
    pick("linksOpenFilesWith", 1);
    expected.insert(QLatin1String("openFilesWith"),
                    QJsonArray{QStringLiteral("kate"), QStringLiteral("--line"), QStringLiteral("{line}"),
                               QStringLiteral("{file}")});
    pick("linksSearchUrl", 1);
    expected.insert(QLatin1String("searchUrl"), QStringLiteral("https://www.startpage.com/do/search?query=%s"));
    apply();
    EXPECT_EQ(option("linksOpenFilesWith")->property("displayText"), QVariant(QStringLiteral("Kate")));
    EXPECT_FALSE(field("linksOpenFilesWith")->isVisible());

    // A command for files needs the place of the path. The setting stays until it is there.
    const auto reason = [&field](const char* anchor) {
        return field(anchor)->property("errorText").toString();
    };
    pick("linksOpenFilesWith", 2);
    type("code");
    EXPECT_EQ(reason("linksOpenFilesWith"), QStringLiteral("Add {file} for the path of the file"));
    apply();
    type("code -g \"{file}:{line}\"");
    EXPECT_EQ(reason("linksOpenFilesWith"), QString());
    expected.insert(QLatin1String("openFilesWith"),
                    QJsonArray{QStringLiteral("code"), QStringLiteral("-g"), QStringLiteral("{file}:{line}")});
    apply();
    type(("{file}" + QByteArray(" x").repeated(32)).constData());
    EXPECT_EQ(reason("linksOpenFilesWith"), QStringLiteral("Enter a program with 31 arguments or fewer"));
    // Each correct text goes into the setting while the user types, so it has the last one.
    QJsonArray longest{QStringLiteral("{file}")};
    while (longest.size() < 32) {
        longest.append(QStringLiteral("x"));
    }
    expected.insert(QLatin1String("openFilesWith"), longest);
    pick("linksOpenWith", 2);
    for (const char* const nothing : {" ", "\"", "\"\""}) {
        type(nothing);
        EXPECT_EQ(reason("linksOpenWith"), QStringLiteral("Enter a command")) << nothing;
    }
    pick("linksSearchUrl", 2);
    type(" ");
    EXPECT_EQ(reason("linksSearchUrl"), QStringLiteral("Use an address with %s for the text"));
    type("example.org/%s");
    EXPECT_EQ(reason("linksSearchUrl"), QStringLiteral("Use an address with %s for the text"));
    apply();
    type("https://example.org/%s");
    expected.insert(QLatin1String("searchUrl"), QStringLiteral("https://example.org/%s"));
    apply();

    // Follow desktop is the default, so the file has no value then.
    pick("linksOpenWith", 0);
    pick("linksOpenFilesWith", 0);
    pick("linksSearchUrl", 0);
    m_controller->apply();
    EXPECT_EQ(saved("Links"), QJsonObject());
}

TEST_F(AfterglowPagesTest, ACommandIsTheSameInItsListAndInItsText)
{
    openMouse();
    auto& mouse = dynamic_cast<MousePageController&>(*m_controller);
    const QStringList words{QString(),
                            QStringLiteral(" "),
                            QStringLiteral("a"),
                            QStringLiteral("\""),
                            QStringLiteral("\"\" a"),
                            QStringLiteral("a\"\"\"b \"")};
    for (const QString& first : words) {
        for (const QString& second : words) {
            const QStringList command{first, second};
            EXPECT_EQ(mouse.commandWords(mouse.commandText(command)), command)
                << qPrintable(mouse.commandText(command));
        }
    }
    EXPECT_EQ(mouse.commandWords(QStringLiteral("  emacsclient  -a \"\"\t{file} ")),
              (QStringList{QStringLiteral("emacsclient"), QStringLiteral("-a"), QString(), QStringLiteral("{file}")}));
    EXPECT_EQ(mouse.commandWords(QStringLiteral(" ")), QStringList());
}

TEST_F(AfterglowPagesTest, TheLinkTypesAreAList)
{
    openMouse();
    const auto top = [](QQuickItem* item) {
        return item->mapToScene(QPointF(0, item->height() / 2)).y();
    };
    EXPECT_EQ(top(object("chipAdd")), top(object("chipRemove_http")));
    m_window.reset();

    openMouse(R"({"Links": {"schemes": ["HTTPS:", 7, "gemini"]}})");
    QQuickItem* const list = row("linksSchemes");
    EXPECT_TRUE(named(list, "HTTPS:"));
    EXPECT_TRUE(named(list, "gemini"));
    EXPECT_FALSE(m_controller->isDirty());
    click(object("chipAdd"));
    type("no type");
    press(Qt::Key_Return);
    EXPECT_EQ(object("chipField")->property("errorText"), QVariant(QStringLiteral("Use a type such as https")));
    type("https");
    press(Qt::Key_Return);
    EXPECT_EQ(object("chipField")->property("errorText"), QVariant(QStringLiteral("https is in the list")));
    type("ssh");
    press(Qt::Key_Return);
    click(object("chipRemove_gemini"));
    m_controller->apply();
    EXPECT_EQ(saved("Links").value(QLatin1String("schemes")),
              QJsonValue(QJsonArray{QStringLiteral("HTTPS:"), 7, QStringLiteral("ssh")}));
}

// The user types a new set of letters. It has fewer than two letters for a moment.
TEST_F(AfterglowPagesTest, AWrongTextStaysInItsFieldWithTheReason)
{
    openMouse();
    QQuickItem* const field = control(row("hintsAlphabet"), "QQuickTextField");
    const QVariant standard = value("hintsAlphabet");
    const QString reason = QStringLiteral("Use two or more letters, each one time");
    EXPECT_EQ(field->property("errorText"), QVariant(QString()));
    click(field);
    type("a");
    EXPECT_EQ(field->property("text"), QVariant(QStringLiteral("a")));
    EXPECT_EQ(field->property("errorText"), QVariant(reason));
    EXPECT_EQ(value("hintsAlphabet"), standard);
    EXPECT_FALSE(m_controller->isDirty());
    press(Qt::Key_B);
    EXPECT_EQ(field->property("errorText"), QVariant(QString()));
    EXPECT_EQ(value("hintsAlphabet"), QVariant(QStringLiteral("ab")));
    press(Qt::Key_B);
    EXPECT_EQ(field->property("errorText"), QVariant(reason));
    EXPECT_EQ(value("hintsAlphabet"), QVariant(QStringLiteral("ab")));
    m_controller->discard();
    EXPECT_EQ(field->property("text"), standard);
    EXPECT_EQ(field->property("errorText"), QVariant(QString()));

    // A wrong text over the default, which no reset button can take back.
    for (const Qt::Key key : {Qt::Key_Escape, Qt::Key_Tab}) {
        click(field);
        type("a");
        EXPECT_EQ(field->property("errorText"), QVariant(reason));
        press(key);
        EXPECT_EQ(field->property("text"), standard);
        EXPECT_EQ(field->property("errorText"), QVariant(QString()));
        EXPECT_FALSE(m_controller->isDirty());
    }

    // Only spaces end a word when the text is empty.
    QQuickItem* const separators = control(row("terminalWordSeparators"), "QQuickTextField");
    click(separators);
    type("");
    press(Qt::Key_Delete);
    EXPECT_EQ(value("terminalWordSeparators"), QVariant(QString()));
    ASSERT_TRUE(QMetaObject::invokeMethod(row("terminalWordSeparators"), "reset"));
    EXPECT_EQ(separators->property("text"), value("terminalWordSeparators"));
    EXPECT_FALSE(separators->property("text").toString().isEmpty());
}

TEST_F(AfterglowPagesTest, EachBehaviorSettingHasItsRow)
{
    openBehavior();
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    EXPECT_FALSE(m_controller->isDirty());
}

TEST_F(AfterglowPagesTest, TheBehaviorPageShowsTheRealValues)
{
    openBehavior(R"({"Terminal": {"shell": "/opt/my shell", "scrollback": 12345, "sshTerminfo": "fallback",
        "term": "afterglow", "pager": "", "cursorShape": "bar", "cursorBlinkInterval": 533, "bidi": "rtl",
        "copyOnSelect": "off", "silenceSeconds": 7, "bell": "both", "bellSound": "default",
        "bellSoundInterval": 251}, "Colors": {"visualBell": "tomato", "visualBellIntensity": 0.185}})");
    const auto slider = [this](const char* anchor) {
        return readout(control(row(anchor), "QQuickSlider"));
    };
    const auto text = [this](const char* anchor) {
        return control(row(anchor), "QQuickTextField")->property("text").toString();
    };
    const auto number = [this](const char* anchor) {
        return control(row(anchor), "QQuickSpinBox")->property("value").toInt();
    };
    EXPECT_EQ(number("terminalScrollback"), 12345);
    EXPECT_EQ(number("terminalSilenceSeconds"), 7);
    EXPECT_EQ(text("terminalTerm"), QStringLiteral("afterglow"));
    EXPECT_EQ(text("terminalPager"), QString());
    EXPECT_EQ(text("terminalBellSound"), QStringLiteral("default"));
    EXPECT_EQ(slider("terminalCursorBlinkInterval"), QStringLiteral("533"));
    EXPECT_EQ(slider("terminalBellSoundInterval"), QStringLiteral("251"));
    EXPECT_EQ(slider("colorsVisualBellIntensity"), QStringLiteral("18.5"));
    EXPECT_EQ(control(row("terminalBell"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("Mark and flash")));
    EXPECT_EQ(colorButton(row("colorsVisualBell"))->property("color").value<QColor>(), QColor(0xff, 0x63, 0x47));
    EXPECT_FALSE(m_controller->isDirty());

    QJsonObject expected = saved("Terminal");
    const QJsonObject colors = saved("Colors");
    click(named(row("terminalCursorShape"), "Underline"));
    m_controller->apply();
    expected.insert(QLatin1String("cursorShape"), QStringLiteral("underline"));
    EXPECT_EQ(saved("Terminal"), expected);
    EXPECT_EQ(saved("Colors"), colors);
}

TEST_F(AfterglowPagesTest, TheProgramIsOneOfTheListOrAnotherOne)
{
    openBehavior(R"({"Terminal": {"shell": "/opt/my shell", "pager": "bat"}})");
    QQuickItem* const program = row("terminalShell");
    ASSERT_TRUE(program);
    QQuickItem* const list = control(program, "QQuickComboBox");
    QQuickItem* const field = findItem(program, [](const QQuickItem* item) {
        return item->objectName() == QLatin1String("ownValueField");
    });
    ASSERT_TRUE(list && field);
    EXPECT_EQ(list->property("model").toStringList(),
              (QStringList{QStringLiteral("Account default"), QStringLiteral("bash"), QStringLiteral("fish"),
                           QStringLiteral("zsh"), QStringLiteral("Other program…")}));
    // The value of the file shows as it is, and only a change in this row writes it.
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Other program…")));
    EXPECT_EQ(field->property("text"), QVariant(QStringLiteral("/opt/my shell")));
    EXPECT_FALSE(m_controller->isDirty());
    const auto written = [this] {
        m_controller->apply();
        return saved("Terminal").value(QLatin1String("shell"));
    };
    click(named(row("terminalCursorShape"), "Underline"));
    EXPECT_EQ(written(), QJsonValue(QStringLiteral("/opt/my shell")));

    const auto pick = [list](int index) {
        return QMetaObject::invokeMethod(list, "activated", Q_ARG(int, index));
    };
    ASSERT_TRUE(pick(2));
    EXPECT_EQ(written(), QJsonValue(QStringLiteral("fish")));
    EXPECT_FALSE(field->isVisible());

    // Afterglow runs the text as the name of a program, so options cannot be in it.
    ASSERT_TRUE(pick(4));
    for (const char* const wrong : {" ", "bash -l", "/bin/bash -l", "my shell", "-l"}) {
        type("nu");
        type(wrong);
        EXPECT_EQ(field->property("errorText"), QVariant(QStringLiteral("Enter a name or a path without options")))
            << wrong;
    }
    // The terminal does not know "~", and a relative path would start at the folder of each pane.
    for (const char* const wrong : {"~/bin/nu", "bin/nu", "./nu"}) {
        type(wrong);
        EXPECT_EQ(field->property("errorText"), QVariant(QStringLiteral("Enter a path that starts with /"))) << wrong;
    }
    for (const char* const right : {"nu", "/usr/bin/nu", "/opt/my shell"}) {
        type(right);
        EXPECT_EQ(field->property("errorText"), QVariant(QString())) << right;
        EXPECT_EQ(written(), QJsonValue(QString::fromLatin1(right)));
    }

    // The account default is the default, so the file has no value then.
    ASSERT_TRUE(pick(0));
    EXPECT_EQ(written(), QJsonValue(QJsonValue::Undefined));
    ASSERT_TRUE(pick(3));
    m_controller->resetToDefaults();
    m_controller->apply();
    EXPECT_EQ(saved("Terminal"), QJsonObject());
}

// The file can turn off parts of the shell integration. The rest of it is on then.
TEST_F(AfterglowPagesTest, TheShellIntegrationIsOffOnlyWithTheWordDisabled)
{
    const auto isOn = [this] {
        return control(row("terminalShellIntegration"), "QQuickSwitch")->property("checked").toBool();
    };
    for (const auto& [words, on] : {std::pair{"", true},
                                    {"enabled", true},
                                    {"No-Title\\tno-sudo", true},
                                    {" DISABLED ", false},
                                    {"no-cwd disabled", false}}) {
        openBehavior(QByteArray(R"({"Terminal": {"shellIntegration": ")") + words + R"("}})");
        EXPECT_EQ(isOn(), on) << words;
        EXPECT_FALSE(m_controller->isDirty());
        m_window.reset();
    }

    openBehavior(R"({"Terminal": {"shellIntegration": "no-title no-sudo", "pager": "bat"}})");
    click(control(row("terminalScrollOnOutput"), "QQuickSwitch"));
    m_controller->apply();
    EXPECT_EQ(saved("Terminal").value(QLatin1String("shellIntegration")),
              QJsonValue(QStringLiteral("no-title no-sudo")));
    QQuickItem* const integration = control(row("terminalShellIntegration"), "QQuickSwitch");
    click(integration);
    EXPECT_EQ(value("terminalShellIntegration"), QVariant(QStringLiteral("disabled")));
    EXPECT_FALSE(isOn());
    m_controller->discard();
    EXPECT_EQ(value("terminalShellIntegration"), QVariant(QStringLiteral("no-title no-sudo")));
    EXPECT_TRUE(isOn());
    click(integration);
    click(integration);
    EXPECT_EQ(value("terminalShellIntegration"), QVariant(QStringLiteral("enabled")));
}

TEST_F(AfterglowPagesTest, TheBellSoundIsATextOrComesFromADialog)
{
    openBehavior();
    QQuickItem* const field = control(row("terminalBellSound"), "QQuickTextField");
    EXPECT_EQ(field->property("placeholderText"), QVariant(QStringLiteral("No sound")));
    click(field);
    type("~/ding.oga");
    EXPECT_EQ(value("terminalBellSound"), QVariant(QStringLiteral("~/ding.oga")));
    type("ding.oga");
    EXPECT_EQ(field->property("errorText"), QVariant(QStringLiteral("Use a path that starts with / or ~/")));
    EXPECT_EQ(value("terminalBellSound"), QVariant(QStringLiteral("~/ding.oga")));
    type("default");
    EXPECT_EQ(field->property("errorText"), QVariant(QString()));
    EXPECT_EQ(value("terminalBellSound"), QVariant(QStringLiteral("default")));

    const QString sound = m_dir.filePath(QStringLiteral("my bell.oga"));
    QFile file(sound);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.close();
    click(named(row("terminalBellSound"), "Browse"));
    QObject* const dialog = m_page->findChild<QObject*>(QStringLiteral("fileDialog"));
    ASSERT_TRUE(dialog);
    EXPECT_TRUE(dialog->property("visible").toBool());
    // The dialog of Qt takes only a file that it shows, so the test gives the answer of the desktop itself.
    dialog->setProperty("selectedFile", QUrl::fromLocalFile(sound));
    EXPECT_TRUE(QMetaObject::invokeMethod(dialog, "accepted"));
    EXPECT_TRUE(QMetaObject::invokeMethod(dialog, "close"));
    EXPECT_EQ(value("terminalBellSound").toString(), sound);

    // The next dialog starts in the folder of the sound.
    click(named(row("terminalBellSound"), "Browse"));
    EXPECT_EQ(dialog->property("currentFolder").toUrl().toString(), QUrl::fromLocalFile(m_dir.path()).toString());
    EXPECT_TRUE(QMetaObject::invokeMethod(dialog, "reject"));
}

TEST_F(AfterglowPagesTest, TheEnvironmentHasARowForEachVariable)
{
    const QByteArray wrong = R"("COUNT": 1.5, "LIST": ["a", null, {"b": true}], "NOTHING": null)";
    openBehavior(R"({"Terminal": {"env": {"EDITOR": "nano -w", )" + wrong + R"(}, "pager": "bat"}})");
    EXPECT_TRUE(named(m_page, "EDITOR = nano -w"));
    EXPECT_FALSE(m_controller->isDirty());

    click(object("pairAdd"));
    const auto add = [this](const char* name, const char* text) {
        object("pairName")->forceActiveFocus(Qt::TabFocusReason);
        type(name);
        object("pairValue")->forceActiveFocus(Qt::TabFocusReason);
        type(text);
        press(Qt::Key_Return);
    };
    const auto reason = [this] {
        return object("pairName")->property("errorText").toString();
    };
    const QVariant before = value("terminalEnv");
    add("A=B", "x");
    EXPECT_EQ(reason(), QStringLiteral("Use a name without ="));
    // The terminal type has a row of its own, and Afterglow sets the others.
    for (const char* const name : {"TERM", "AFTERGLOW_SOCKET", "AFTERGLOW_MINE"}) {
        add(name, "x");
        EXPECT_EQ(reason(), QStringLiteral("Afterglow sets this variable")) << name;
    }
    EXPECT_EQ(value("terminalEnv"), before);
    add("AFTERGLOW_SHELL_INTEGRATION", "0");
    EXPECT_TRUE(named(m_page, "AFTERGLOW_SHELL_INTEGRATION = 0"));
    click(object("pairRemove_EDITOR"));
    m_controller->apply();
    const QJsonObject expected =
        QJsonDocument::fromJson("{" + wrong + R"(, "AFTERGLOW_SHELL_INTEGRATION": "0"})").object();
    EXPECT_EQ(saved("Terminal"),
              (QJsonObject{{QStringLiteral("env"), expected}, {QStringLiteral("pager"), QStringLiteral("bat")}}));
}

TEST_F(AfterglowPagesTest, EachPermissionHasItsRow)
{
    openPermissions();
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    EXPECT_FALSE(m_controller->isDirty());
}

TEST_F(AfterglowPagesTest, ThePermissionsShowTheRealValues)
{
    openPermissions(R"({"Terminal": {"clipboardRead": "deny", "uploads": "deny", "graphicsFileTransfer": "deny",
        "downloadDirectory": "~/in"}, "Media": {"enabled": false}, "Scripts": {"allowReadText": false}})");
    const auto isOn = [this](const char* anchor) {
        return control(row(anchor), "QQuickSwitch")->property("checked").toBool();
    };
    EXPECT_FALSE(isOn("terminalGraphicsFileTransfer"));
    EXPECT_FALSE(isOn("mediaEnabled"));
    EXPECT_TRUE(isOn("mediaSshForward"));
    EXPECT_FALSE(isOn("scriptsAllowReadText"));
    EXPECT_FALSE(m_controller->isDirty());

    // Two words, with the switch of a yes and a no.
    click(control(row("terminalGraphicsFileTransfer"), "QQuickSwitch"));
    EXPECT_EQ(value("terminalGraphicsFileTransfer"), QVariant(QStringLiteral("allow")));
    click(control(row("terminalGraphicsFileTransfer"), "QQuickSwitch"));
    EXPECT_EQ(value("terminalGraphicsFileTransfer"), QVariant(QStringLiteral("deny")));
    EXPECT_FALSE(m_controller->isDirty());

    const QJsonObject before = saved("Terminal");
    click(named(row("terminalDownloads"), "Allow"));
    m_controller->apply();
    QJsonObject after = saved("Terminal");
    EXPECT_EQ(after.take(QLatin1String("downloads")), QJsonValue(QStringLiteral("allow")));
    EXPECT_EQ(after, before);
}

TEST_F(AfterglowPagesTest, ASwitchBesideAHeadingTurnsTheSectionOff)
{
    openPermissions();
    QQuickItem* const heading = control(row("scriptsEnabled"), "QQuickSwitch");
    EXPECT_TRUE(row("scriptsAllowReadText")->isEnabled());
    click(heading);
    EXPECT_EQ(value("scriptsEnabled"), QVariant(false));
    EXPECT_FALSE(row("scriptsAllowReadText")->isEnabled());
    EXPECT_TRUE(row("controlAllowReadText")->isEnabled());
    EXPECT_EQ(value("scriptsAllowReadText"), QVariant(true));
    m_controller->discard();
    EXPECT_TRUE(heading->property("checked").toBool());
    EXPECT_TRUE(row("scriptsAllowReadText")->isEnabled());
}

TEST_F(AfterglowPagesTest, TheDownloadFolderIsATextOrComesFromADialog)
{
    openPermissions();
    QQuickItem* const field = control(row("terminalDownloadDirectory"), "QQuickTextField");
    click(field);
    type("~/in");
    EXPECT_EQ(value("terminalDownloadDirectory"), QVariant(QStringLiteral("~/in")));

    // A path that is not absolute writes nothing, and the field does not keep it.
    type("in");
    EXPECT_EQ(field->property("errorText"), QVariant(QStringLiteral("Use a path that starts with / or ~/")));
    EXPECT_EQ(value("terminalDownloadDirectory"), QVariant(QStringLiteral("~/in")));

    click(named(row("terminalDownloadDirectory"), "Browse"));
    EXPECT_EQ(field->property("text"), QVariant(QStringLiteral("~/in")));
    QObject* const dialog = m_page->findChild<QObject*>(QStringLiteral("folderDialog"));
    ASSERT_TRUE(dialog);
    dialog->setProperty("selectedFolder", QUrl::fromLocalFile(m_dir.path()));
    EXPECT_TRUE(QMetaObject::invokeMethod(dialog, "accept"));
    EXPECT_EQ(value("terminalDownloadDirectory"), QVariant(m_dir.path()));
    EXPECT_EQ(field->property("text"), QVariant(m_dir.path()));
}

TEST_F(AfterglowPagesTest, TheSessionsPageShowsTheRealValues)
{
    open("sessions", "SessionsPage.qml",
         R"({"Mux": {"onClose": "detach", "agentLabel": " bot ", "agentColor": "tomato"}})");
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    QQuickItem* const label = control(row("muxAgentLabel"), "QQuickTextField");
    QQuickItem* const color = colorButton(row("muxAgentColor"));
    EXPECT_EQ(label->property("text"), QVariant(QStringLiteral(" bot ")));
    EXPECT_EQ(color->property("color").value<QColor>(), QColor(0xff, 0x63, 0x47));
    EXPECT_FALSE(m_controller->isDirty());

    const QJsonObject before = saved("Mux");
    click(named(row("muxOnClose"), "End session"));
    m_controller->apply();
    QJsonObject after = before;
    after.remove(QLatin1String("onClose"));
    EXPECT_EQ(saved("Mux"), after);

    // No text shows no badge, so an empty text is a value of the user.
    click(label);
    press(Qt::Key_A, Qt::ControlModifier);
    press(Qt::Key_Delete);
    EXPECT_EQ(value("muxAgentLabel"), QVariant(QString()));
    m_controller->apply();
    EXPECT_EQ(saved("Mux").value(QLatin1String("agentLabel")), QJsonValue(QString()));

    ASSERT_TRUE(QMetaObject::invokeMethod(row("muxAgentColor"), "reset"));
    EXPECT_TRUE(color->property("automatic").toBool());
}

TEST_F(AfterglowPagesTest, ADialogChangesThePatternsOfTheLinkHints)
{
    // The second entry has a part that the dialog does not know, and an entry without an action copies.
    openMouse(R"({"Hints": {"patterns": [{"pattern": "a+"},
        {"pattern": "\\b[0-9a-f]{7,40}\\b", "action": "command", "command": ["git", "show", "a b", ""], "note": 1}]}})");
    const QVariant original = value("hintsPatterns");
    QQuickItem* const edit = named(row("hintsPatterns"), "Edit");
    ASSERT_TRUE(edit);
    click(edit);
    ASSERT_TRUE(shown("pattern1"));
    EXPECT_FALSE(shown("pattern2"));
    EXPECT_EQ(shown("patternCommand1")->property("text"), QVariant(QStringLiteral("git show \"a b\" \"\"")));
    EXPECT_FALSE(shown("patternCommand0"));
    // "Save" without a change writes nothing.
    click(shown("accept"));
    EXPECT_FALSE(shown("accept"));
    EXPECT_FALSE(m_controller->isDirty());
    EXPECT_EQ(value("hintsPatterns"), original);

    // A new line has the keyboard. It is not finished, so "Save" waits.
    click(edit);
    click(shown("addEntry"));
    EXPECT_TRUE(shown("pattern2")->hasActiveFocus());
    EXPECT_FALSE(shown("accept")->isEnabled());
    // No parent cuts the focus ring, which stands 4 px off the field.
    const QRectF ring = shown("pattern2")->mapRectToScene(shown("pattern2")->boundingRect()).adjusted(-4, -4, 4, 4);
    for (const QQuickItem* i = shown("pattern2")->parentItem(); i; i = i->parentItem()) {
        EXPECT_TRUE(!i->clip() || i->mapRectToScene(i->clipRect()).contains(ring)) << i->metaObject()->className();
    }
    type("(b");
    EXPECT_TRUE(shown("pattern2")->hasActiveFocus());
    // PCRE2 gives the text, so it can differ between versions.
    EXPECT_FALSE(shown("pattern2")->property("errorText").toString().isEmpty());
    EXPECT_FALSE(shown("accept")->isEnabled());
    type("(b)+");
    EXPECT_EQ(shown("pattern2")->property("errorText"), QVariant(QString()));
    EXPECT_TRUE(shown("accept")->isEnabled());
    ASSERT_TRUE(
        QMetaObject::invokeMethod(shown("patternAction2"), "picked", Q_ARG(QVariant, QStringLiteral("command"))));
    EXPECT_FALSE(shown("accept")->isEnabled());
    fill("patternCommand2", "xdg-open {match}");
    fill("pattern0", "c");
    click(shown("accept"));
    ASSERT_TRUE(m_controller->isDirty());
    m_controller->apply();
    const QByteArray patterns = R"([{"pattern": "c"},
        {"pattern": "\\b[0-9a-f]{7,40}\\b", "action": "command", "command": ["git", "show", "a b", ""], "note": 1},
        {"pattern": "(b)+", "action": "command", "command": ["xdg-open", "{match}"]}])";
    const QJsonArray expected = QJsonDocument::fromJson(patterns).array();
    ASSERT_EQ(expected.size(), 3);
    EXPECT_EQ(saved("Hints").value(QLatin1String("patterns")).toArray(), expected);

    // "Cancel" and Escape leave the list.
    click(edit);
    click(shown("removeEntry0"));
    click(shown("removeEntry0"));
    click(shown("removeEntry0"));
    ASSERT_TRUE(shown("addFirstEntry"));
    click(shown("reject"));
    EXPECT_FALSE(m_controller->isDirty());
    click(edit);
    click(shown("removeEntry1"));
    EXPECT_EQ(shown("pattern1")->property("text"), QVariant(QStringLiteral("(b)+")));
    press(Qt::Key_Escape);
    EXPECT_FALSE(shown("accept"));
    EXPECT_FALSE(m_controller->isDirty());
}

TEST_F(AfterglowPagesTest, AWrongPatternInTheFileMustBeCorrectedBeforeTheListChanges)
{
    QByteArray many = R"({"pattern": "x", "action": "jump"}, "text")";
    for (int i = 0; i < 15; ++i) {
        many += R"(, {"pattern": "y"})";
    }
    openMouse(R"({"Hints": {"patterns": [)" + many + "]}}");
    click(named(row("hintsPatterns"), "Edit"));
    m_window->resize(800, 600);
    settle();
    EXPECT_EQ(shown("pattern0")->property("errorText"), QVariant(QStringLiteral("Select an action")));
    EXPECT_EQ(shown("pattern1")->property("text"), QVariant(QStringLiteral("text")));
    // The box with the reason lies over the dialog. So only a line in view has one, and a mistake still counts.
    EXPECT_EQ(shown("pattern16")->property("errorText"), QVariant(QString()));
    shown("pattern16")->forceActiveFocus(Qt::TabFocusReason);
    settle();
    EXPECT_EQ(shown("pattern16")->property("errorText"), QVariant(QStringLiteral("Use 16 patterns or fewer")));
    EXPECT_EQ(shown("pattern0")->property("errorText"), QVariant(QString()));
    // The line with the keyboard also stays in view when the window gets lower.
    m_window->resize(800, 480);
    settle();
    EXPECT_EQ(shown("pattern16")->property("errorText"), QVariant(QStringLiteral("Use 16 patterns or fewer")));
    EXPECT_FALSE(shown("addEntry")->isEnabled());
    EXPECT_FALSE(shown("accept")->isEnabled());
    ASSERT_TRUE(QMetaObject::invokeMethod(shown("patternAction0"), "picked", Q_ARG(QVariant, QStringLiteral("open"))));
    ASSERT_TRUE(QMetaObject::invokeMethod(shown("removeEntry16"), "clicked"));
    EXPECT_TRUE(shown("accept")->isEnabled());
    press(Qt::Key_Escape);
    EXPECT_FALSE(m_controller->isDirty());
}

TEST_F(AfterglowPagesTest, TheFieldForARuleFitsInANarrowWindow)
{
    openPermissions();
    click(shown("notificationRuleAdd"));
    EXPECT_EQ(shown("notificationRuleField")->width(), 320);
    m_window->resize(420, 720);
    m_page->setSize(m_window->size());
    settle();
    QQuickItem* const last = row("notificationsFilters");
    const double left = shown("notificationRuleField")->mapToItem(last, QPointF()).x();
    QQuickItem* const label = control(last, "QQuickText");
    ASSERT_TRUE(label);
    ASSERT_EQ(label->property("text"), last->property("text"));
    EXPECT_LE(last->width(), 420);
    EXPECT_GT(label->width(), 60);
    EXPECT_LE(label->x() + label->width(), left);
}

TEST_F(AfterglowPagesTest, TheRulesOfBlockedNotificationsAreRows)
{
    // The second entry is no rule, and the terminal leaves it out. It stays until the user removes it.
    openPermissions(R"({"Notifications": {"filters": ["title:\"Build finished\" and app:make", 3, "app:vim"]}})");
    ASSERT_TRUE(row("notificationsFilters"));
    ASSERT_TRUE(shown("notificationRule0"));
    EXPECT_EQ(shown("notificationRule0")->property("text"),
              QVariant(QStringLiteral("title:\"Build finished\" and app:make")));
    EXPECT_EQ(shown("notificationRule1")->property("text"), QVariant(QStringLiteral("3")));
    EXPECT_FALSE(shown("notificationRule3"));

    EXPECT_FALSE(shown("notificationRuleField"));
    click(shown("notificationRuleAdd"));
    QQuickItem* const field = shown("notificationRuleField");
    ASSERT_TRUE(field);
    EXPECT_TRUE(field->hasActiveFocus());
    type("text:finished");
    press(Qt::Key_Return);
    EXPECT_EQ(field->property("errorText"),
              QVariant(QStringLiteral("\"text\" is not a field. Use title, body, app or type")));
    EXPECT_TRUE(field->hasActiveFocus());
    type("(app:x");
    EXPECT_EQ(field->property("errorText"), QVariant(QString()));
    click(shown("notificationRuleAdd"));
    EXPECT_EQ(field->property("errorText"), QVariant(QStringLiteral("A parenthesis is not closed")));
    type("app:vim");
    press(Qt::Key_Return);
    EXPECT_EQ(field->property("errorText"), QVariant(QStringLiteral("The rule is in the list")));
    EXPECT_FALSE(m_controller->isDirty());
    press(Qt::Key_Escape);
    EXPECT_FALSE(shown("notificationRuleField"));
    EXPECT_TRUE(shown("notificationRuleAdd")->hasActiveFocus());
    EXPECT_FALSE(m_controller->isDirty());

    click(shown("notificationRuleAdd"));
    type("body:done");
    press(Qt::Key_Return);
    EXPECT_FALSE(shown("notificationRuleField"));
    ASSERT_TRUE(shown("notificationRule3"));
    click(shown("notificationRuleRemove0"));
    EXPECT_EQ(shown("notificationRule0")->property("text"), QVariant(QStringLiteral("3")));
    // The keyboard does not leave the list with the row.
    EXPECT_TRUE(shown("notificationRuleAdd")->hasActiveFocus());
    m_controller->apply();
    const QJsonArray expected{3, QStringLiteral("app:vim"), QStringLiteral("body:done")};
    EXPECT_EQ(saved("Notifications").value(QLatin1String("filters")).toArray(), expected);

    QQuickItem* const all = control(row("notificationsEnabled"), "QQuickSwitch");
    ASSERT_TRUE(all);
    click(all);
    EXPECT_FALSE(row("notificationsFilters")->isEnabled());
    m_controller->apply();
    EXPECT_EQ(saved("Notifications").value(QLatin1String("enabled")), QJsonValue(false));
}

TEST_F(AfterglowPagesTest, ADialogKeepsTheEntriesThatTheUserDoesNotChange)
{
    // The terminal takes none of the first five. A list of the letters of the command would run the program "x".
    const QByteArray wrong = R"({"pattern": "x", "action": "command", "command": "xdg-open {match}"}, "text", 5,
        {"pattern": 5}, {"pattern": "k", "action": "command", "command": ["kill", 9]})";
    openMouse(R"({"Hints": {"patterns": [)" + wrong + R"(, {"pattern": "y"}]}})");
    QQuickItem* const edit = named(row("hintsPatterns"), "Edit");
    click(edit);
    EXPECT_EQ(shown("patternCommand0")->property("text"), QVariant(QStringLiteral("xdg-open {match}")));
    fill("pattern5", "z");
    click(shown("accept"));
    m_controller->apply();
    const auto expect = [this](const QByteArray& entries) {
        EXPECT_EQ(saved("Hints").value(QLatin1String("patterns")).toArray(),
                  QJsonDocument::fromJson("[" + entries + "]").array());
    };
    expect(wrong + R"(, {"pattern": "z"})");
    // An entry that the user changes gets the types that the terminal takes.
    click(edit);
    fill("pattern0", "w");
    fill("patternCommand4", "kill -9");
    click(shown("accept"));
    m_controller->apply();
    expect(R"({"pattern": "w", "action": "command", "command": ["xdg-open", "{match}"]}, "text", 5, {"pattern": 5},
        {"pattern": "k", "action": "command", "command": ["kill", "-9"]}, {"pattern": "z"})");
}

TEST_F(AfterglowPagesTest, AnEntryWithAnotherActionIsOneThatTheTerminalTakes)
{
    // The terminal does not look at the command of an entry that copies.
    openMouse(R"({"Hints": {"patterns": [{"pattern": "x", "action": "copy", "command": "xdg-open {match}"},
        {"pattern": 5, "note": 1}]}})");
    click(named(row("hintsPatterns"), "Edit"));
    const auto pick = [this](const char* list, const char* action) {
        return QMetaObject::invokeMethod(shown(list), "picked", Q_ARG(QVariant, QString::fromLatin1(action)));
    };
    ASSERT_TRUE(pick("patternAction0", "command"));
    ASSERT_TRUE(pick("patternAction1", "open"));
    click(shown("accept"));
    m_controller->apply();
    const QByteArray expected = R"([{"pattern": "x", "action": "command", "command": ["xdg-open", "{match}"]},
        {"pattern": "5", "action": "open", "note": 1}])";
    EXPECT_EQ(saved("Hints").value(QLatin1String("patterns")).toArray(), QJsonDocument::fromJson(expected).array());
}

TEST_F(AfterglowPagesTest, TheKeyboardStaysInTheListWhenALineGoes)
{
    openMouse(R"({"Hints": {"patterns": [{"pattern": "a"}, {"pattern": "b"}, {"pattern": "c"}]}})");
    click(named(row("hintsPatterns"), "Edit"));
    press(shown("removeEntry1"), Qt::Key_Space);
    EXPECT_EQ(shown("pattern1")->property("text"), QVariant(QStringLiteral("c")));
    EXPECT_TRUE(shown("removeEntry1")->hasActiveFocus());
    press(Qt::Key_Space);
    EXPECT_TRUE(shown("removeEntry0")->hasActiveFocus());
    press(Qt::Key_Space);
    ASSERT_TRUE(shown("addFirstEntry"));
    EXPECT_TRUE(shown("addFirstEntry")->hasActiveFocus());
}

TEST_F(AfterglowPagesTest, ADialogWithoutAChangeLeavesAWrongValue)
{
    openMouse(R"({"Hints": {"patterns": 5}})");
    click(named(row("hintsPatterns"), "Edit"));
    click(shown("accept"));
    EXPECT_FALSE(m_controller->isDirty());
    m_window.reset();
    open("effects", "EffectsPage.qml", R"({"Shaders": {"pane": ["bloom"], "params": 5}})");
    click(named(row("shadersParams"), "Edit"));
    click(shown("accept"));
    EXPECT_FALSE(m_controller->isDirty());
}

TEST_F(AfterglowPagesTest, ADialogChangesThePackageSources)
{
    openPermissions();
    QQuickItem* const edit = named(row("scriptsPackageIndexes"), "Edit");
    ASSERT_TRUE(edit);
    click(edit);
    EXPECT_EQ(shown("sourceName0")->property("text"), QVariant(QStringLiteral("official")));
    click(shown("addEntry"));
    EXPECT_TRUE(shown("sourceName1")->hasActiveFocus());
    type("Own");
    EXPECT_EQ(shown("sourceName1")->property("errorText"), QVariant(QStringLiteral("Use 1 to 32 of a-z, 0-9 and -")));
    fill("sourceName1", "official");
    EXPECT_EQ(shown("sourceName1")->property("errorText"), QVariant(QStringLiteral("official is in the list")));
    // One reason for each line, because the second box would lie on the first one.
    fill("sourceAddress1", "http://example.org/index.json");
    EXPECT_EQ(shown("sourceAddress1")->property("errorText"), QVariant(QString()));
    fill("sourceAddress1", "");
    fill("sourceName1", "own");
    EXPECT_EQ(shown("sourceName1")->property("errorText"), QVariant(QString()));
    EXPECT_FALSE(shown("accept")->isEnabled());
    fill("sourceAddress1", "http://example.org/index.json");
    EXPECT_EQ(shown("sourceAddress1")->property("errorText"),
              QVariant(QStringLiteral("Use an address that starts with https: or file:")));
    fill("sourceAddress1", "https://example.org/index.json");
    click(shown("removeEntry0"));
    EXPECT_EQ(shown("sourceName0")->property("text"), QVariant(QStringLiteral("own")));
    click(shown("accept"));
    m_controller->apply();
    const QJsonObject source{{QStringLiteral("name"), QStringLiteral("own")},
                             {QStringLiteral("url"), QStringLiteral("https://example.org/index.json")}};
    EXPECT_EQ(saved("Scripts").value(QLatin1String("packageIndexes")).toArray(), QJsonArray{source});
}

TEST_F(AfterglowPagesTest, TheQuickTerminalOpensOnTheCurrentScreenOrOnANamedOne)
{
    open("quick-terminal", "QuickTerminalPage.qml");
    QQuickItem* const list = control(row("quickTerminalScreen"), "QQuickComboBox");
    ASSERT_TRUE(list);
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Primary screen")));
    // A screen without a name is no option.
    m_page->setProperty("screenNames", QStringList{QString(), QStringLiteral("DP-1")});
    QStringList values;
    for (const QVariant& option : list->property("options").toList()) {
        values << option.toMap().value(QStringLiteral("value")).toString();
    }
    EXPECT_EQ(values, QStringList({QString(), QStringLiteral("current"), QStringLiteral("DP-1")}));
    ASSERT_TRUE(QMetaObject::invokeMethod(list, "picked", Q_ARG(QVariant, QStringLiteral("current"))));
    EXPECT_EQ(list->property("displayText"), QVariant(QStringLiteral("Current screen")));
    m_controller->apply();
    EXPECT_EQ(saved("QuickTerminal"), (QJsonObject{{QStringLiteral("screen"), QStringLiteral("current")}}));
}

TEST_F(AfterglowPagesTest, TheQuickTerminalPageShowsTheRealValues)
{
    open("quick-terminal", "QuickTerminalPage.qml",
         R"({"QuickTerminal": {"height": 0.455, "profile": "gone", "position": "bottom", "screen": "DP-9",
                               "shortcut": "Meta+F9", "curve": "0.1,0.2,0.3,0.4", "duration": 333}})");
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    EXPECT_EQ(readout(control(row("quickTerminalHeight"), "QQuickSlider")), QStringLiteral("45.5"));
    // A screen that is not connected now.
    EXPECT_EQ(control(row("quickTerminalScreen"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("DP-9")));
    EXPECT_EQ(control(row("quickTerminalProfile"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("gone")));
    EXPECT_FALSE(m_controller->isDirty());

    QJsonObject expected = saved("QuickTerminal");
    click(control(row("quickTerminalAnimate"), "QQuickSwitch"));
    m_controller->apply();
    expected.insert(QLatin1String("animate"), false);
    EXPECT_EQ(saved("QuickTerminal"), expected);

    press(control(row("quickTerminalDuration"), "QQuickSlider"), Qt::Key_Right);
    click(named(row("quickTerminalCurve"), "Customize\u2026"));
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return shown("curveDialogCard") != nullptr;
    }));
    EXPECT_TRUE(named(shown("curveDialogCard"), "Curve for the quick terminal"));
    // The first preset is the linear curve. The steps of the duration start at 16.
    ASSERT_TRUE(QMetaObject::invokeMethod(shown("easingPresets"), "picked", Q_ARG(int, 0)));
    click(shown("accept"));
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return !shown("curveDialogCard");
    }));
    m_controller->apply();
    expected.insert(QLatin1String("curve"), QStringLiteral("0.00,0.00,1.00,1.00"));
    expected.insert(QLatin1String("duration"), 336);
    EXPECT_EQ(saved("QuickTerminal"), expected);

    // This one has no row yet.
    m_controller->resetToDefaults();
    m_controller->apply();
    EXPECT_EQ(saved("QuickTerminal"), (QJsonObject{{QStringLiteral("shortcut"), QStringLiteral("Meta+F9")}}));
}

// The dialog starts with the curve of its row and writes only to that row. A spring has no duration.
TEST_F(AfterglowPagesTest, ADialogChangesTheCurveOfAMotion)
{
    const Afterglow::Test::Saved configHome("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    open("effects", "EffectsPage.qml",
         R"({"Animation": {"cursorCurve": "0.1,0.2,0.3,0.4", "cursorDuration": 333, "tabCurve": "spring:8,1"}})");
    expand({"cursorMotion", "tabMotion", "bellMotion", "overlayMotion"}, "animationOverlayCurve");
    const auto name = [this](const char* anchor) {
        QQuickItem* const text = findItem(row(anchor), [](const QQuickItem* item) {
            return item->objectName() == QLatin1String("curveName");
        });
        return text->property("text").toString();
    };
    EXPECT_EQ(name("animationCursorCurve"), QStringLiteral("Custom"));
    EXPECT_EQ(name("animationTabCurve"), QStringLiteral("Smooth"));
    EXPECT_TRUE(row("animationCursorDuration")->isVisible());
    EXPECT_EQ(readout(control(row("animationCursorDuration"), "QQuickSlider")), QStringLiteral("333"));
    EXPECT_TRUE(row("animationOverlayDuration")->isVisible());
    EXPECT_FALSE(row("animationTabDuration")->isVisible());
    EXPECT_FALSE(row("animationBellDuration")->isVisible());

    const auto customize = [this](const char* anchor) {
        click(named(row(anchor), "Customize\u2026"));
        ASSERT_TRUE(QTest::qWaitFor([&] {
            return shown("curveDialogCard") != nullptr;
        }));
        settle();
    };
    const auto isClosed = [this] {
        return QTest::qWaitFor([&] {
            return !shown("curveDialogCard");
        });
    };
    // "Apply" without a change writes nothing, and the page has the row for the duration.
    customize("animationCursorCurve");
    EXPECT_TRUE(named(shown("curveDialogCard"), "Curve for the cursor"));
    EXPECT_FALSE(shown("curveDuration"));
    click(shown("accept"));
    EXPECT_TRUE(isClosed());
    EXPECT_FALSE(m_controller->isDirty());

    customize("animationTabCurve");
    EXPECT_TRUE(named(shown("curveDialogCard"), "Curve for tabs"));
    ASSERT_TRUE(QMetaObject::invokeMethod(shown("springPresets"), "picked", Q_ARG(int, 2)));
    click(shown("accept"));
    EXPECT_TRUE(isClosed());
    EXPECT_EQ(name("animationTabCurve"), QStringLiteral("Bouncy"));
    m_controller->apply();
    EXPECT_EQ(saved("Animation"),
              (QJsonObject{{QStringLiteral("cursorCurve"), QStringLiteral("0.1,0.2,0.3,0.4")},
                           {QStringLiteral("cursorDuration"), 333},
                           {QStringLiteral("tabCurve"), QStringLiteral("spring:10,0.5")}}));

    // The reset gives the spring of the default, and the row of the duration goes.
    ASSERT_TRUE(QMetaObject::invokeMethod(row("animationCursorCurve"), "reset"));
    EXPECT_FALSE(row("animationCursorDuration")->isVisible());
    EXPECT_EQ(value("animationCursorDuration"), QVariant(333));
}

TEST_F(AfterglowPagesTest, TheEffectsPageShowsTheRealValues)
{
    // Not the packs of the developer.
    const Afterglow::Test::Saved configHome("XDG_CONFIG_HOME", m_dir.path().toUtf8());
    const Afterglow::Test::Saved dataHome("XDG_DATA_HOME", m_dir.filePath(QStringLiteral("data")).toUtf8());
    const Afterglow::Test::Saved dataDirs("XDG_DATA_DIRS", m_dir.filePath(QStringLiteral("none")).toUtf8());
    open("effects", "EffectsPage.qml",
         R"({"Shaders": {"pane": ["bloom", "gone.pack"], "cursor": ["cursor-trail"], "overview": "own",
                         "params": {"bloom": {"radius": 9}}},
             "Animation": {"cursorCurve": "0.1,0.2,0.3,0.4", "scrollCurve": "0.1,0.2,0.3,0.5", "splitCurve": "0.1,0.2,0.3,0.6", "tabCurve": "0.1,0.2,0.3,0.7",
                           "overviewCurve": "0.1,0.2,0.3,0.8", "overlayCurve": "0.1,0.2,0.3,0.9", "bellCurve": "0.1,0.2,0.4,0.4", "overlayDuration": 333,
                           "paneEffectDuration": 421},
             "Audio": {"enabled": false}})");
    const QVariantMap anchors = m_page->property("_searchAnchors").toMap();
    for (const QString& anchor : m_controller->anchors()) {
        EXPECT_TRUE(anchors.contains(anchor)) << qPrintable(anchor);
    }
    const auto shown = [this](const char* anchor) {
        return control(row(anchor), "QQuickComboBox")->property("displayText").toString();
    };
    EXPECT_EQ(shown("shadersPane"), QStringLiteral("Bloom, gone.pack"));
    EXPECT_EQ(shown("shadersCursor"), QStringLiteral("Cursor trail"));
    EXPECT_EQ(shown("shadersText"), QStringLiteral("None"));
    EXPECT_EQ(shown("shadersOverview"), QStringLiteral("own"));
    EXPECT_EQ(shown("shadersTabTransition"), QStringLiteral("Phosphor tabs"));
    EXPECT_FALSE(m_controller->isDirty());

    // A change of another row leaves each value as it is, and a list becomes one effect only with a pick.
    QJsonObject shaders = saved("Shaders");
    const QJsonObject animation = saved("Animation");
    const auto pick = [this](const char* anchor, const char* effect) {
        ASSERT_TRUE(QMetaObject::invokeMethod(control(row(anchor), "QQuickComboBox"), "picked",
                                              Q_ARG(QVariant, QString::fromLatin1(effect))));
    };
    pick("shadersText", "bloom");
    pick("shadersTabTransition", "");
    m_controller->apply();
    shaders.insert(QLatin1String("text"), QJsonArray{QStringLiteral("bloom")});
    shaders.insert(QLatin1String("tabTransition"), QString());
    EXPECT_EQ(saved("Shaders"), shaders);
    EXPECT_EQ(saved("Animation"), animation);
    EXPECT_EQ(shown("shadersTabTransition"), QStringLiteral("None"));
    pick("shadersPane", "bloom");
    pick("shadersCursor", "");
    m_controller->apply();
    shaders.insert(QLatin1String("pane"), QJsonArray{QStringLiteral("bloom")});
    shaders.remove(QLatin1String("cursor"));
    EXPECT_EQ(saved("Shaders"), shaders);

    // A setting without a row stays after a reset.
    m_controller->resetToDefaults();
    m_controller->apply();
    EXPECT_EQ(saved("Shaders"), QJsonObject());
    EXPECT_EQ(saved("Animation"), QJsonObject());
    EXPECT_EQ(saved("Audio"), (QJsonObject{{QStringLiteral("enabled"), false}}));
}

// The terminal and the module look in the same folders. The packs of the user win, and in a build tree the packs of
// the checkout win over the installed ones.
TEST_F(AfterglowPagesTest, TheFoldersOfThePacksAreInTheirOrder)
{
    const Afterglow::Test::Saved home("XDG_DATA_HOME", m_dir.path().toUtf8());
    const QString installed = m_dir.filePath(PhosphorPaths::commonDataSubdir(QStringLiteral("shaders/terminal")));
    ASSERT_TRUE(QDir().mkpath(installed));
    const QString config = m_dir.filePath(QStringLiteral("config"));
    const QStringList dirs = Packs::searchDirs(config);
    ASSERT_GE(dirs.size(), 3);
    EXPECT_EQ(dirs.last(), config + QStringLiteral("/shaders"));
    const QString checkout = dirs.at(dirs.size() - 2);
    EXPECT_TRUE(checkout.endsWith(QStringLiteral("/data/shaders"))) << qPrintable(checkout);
    EXPECT_TRUE(QFileInfo::exists(checkout + QStringLiteral("/bloom/metadata.json")));
    EXPECT_EQ(dirs.at(dirs.size() - 3), installed);
}

// Each list has only the packs that name its place. A pack of the user replaces a bundled one with the same ID.
TEST_F(AfterglowPagesTest, EachListHasTheEffectsOfItsPlace)
{
    // Not the packs of the developer.
    const Afterglow::Test::Saved configHome("XDG_CONFIG_HOME", m_dir.path().toUtf8() + '/');
    const Afterglow::Test::Saved dataHome("XDG_DATA_HOME", m_dir.filePath(QStringLiteral("data")).toUtf8());
    const Afterglow::Test::Saved dataDirs("XDG_DATA_DIRS", m_dir.filePath(QStringLiteral("none")).toUtf8());
    const QDir packs(PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME))
                     + QStringLiteral("/shaders"));
    ASSERT_TRUE(packs.path().startsWith(m_dir.path()));
    const auto add = [&packs](const char* name, const char* metadata) {
        ASSERT_TRUE(packs.mkpath(QLatin1String(name)));
        QFile file(packs.filePath(QLatin1String(name) + QStringLiteral("/metadata.json")));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_GT(file.write(metadata), 0);
        QFile shader(packs.filePath(QLatin1String(name) + QStringLiteral("/effect.frag")));
        ASSERT_TRUE(shader.open(QIODevice::WriteOnly));
    };
    add("bloom", R"({"id": "bloom", "fragmentShader": "effect.frag", "name": "My Bloom", "places": ["text"]})");
    add("no-place", R"({"id": "no-place", "fragmentShader": "effect.frag", "name": "No Place"})");
    add("wrong", R"({"id": "wrong", "fragmentShader": "effect.frag", "name": "Wrong", "places": ["text", "door"]})");
    // The terminal does not see the bundled pack with this ID.
    add("my-trail",
        R"({"id": "cursor-trail", "fragmentShader": "effect.frag", "name": "My Trail", "places": ["pane", "cursor"]})");
    // This one has an ID of its own, and the folder of a bundled pack.
    add("plain-panes",
        R"({"id": "my-panes", "fragmentShader": "effect.frag", "name": "My Panes", "places": ["paneEffects"]})");
    // The terminal skips these six, and still draws the bundled one with the same folder or ID.
    add("overlay-fade", R"({"id": "overlay-fade", )");
    add("phosphor-tabs", R"({"name": "No ID", "fragmentShader": "effect.frag", "places": ["tabTransition"]})");
    add("phosphor-depths", R"({"id": "phosphor-depths", "name": "Mine", "places": ["window"],
                               "fragmentShader": "gone.frag"})");
    add("plain-tabs", R"({"id": "plain-tabs", "name": "No Shader", "places": ["tabTransition"]})");
    add("shared", R"({"id": "shared", "fragmentShader": "effect.frag", "name": "Shared", "places": ["cursor"]})");
    const QByteArray large =
        R"({"id": "phosphor-panes", "fragmentShader": "effect.frag", "name": "Large", "places": ["paneEffects"], "description": ")"
        + QByteArray(1024 * 1024, 'x') + R"("})";
    add("phosphor-panes", large.constData());
    // The second pack with a name shows its folder.
    add("one", R"({"id": "one", "fragmentShader": "effect.frag", "name": "Same", "places": ["cursor"], "parameters":
        [{"id": "shift", "name": "Shift", "type": "int", "default": 0, "min": -9, "max": 9}]})");
    add("two", R"({"id": "two", "fragmentShader": "effect.frag", "name": "Same", "places": ["cursor"], "parameters":
        [{"id": "shift", "name": "Shift", "type": "int", "default": 0, "min": -9, "max": 9}]})");
    open("effects", "EffectsPage.qml", R"({"Shaders": {"pane": ["no-place"]}})");
    const auto texts = [this](const char* anchor) {
        QStringList texts;
        for (const QVariant& option : control(row(anchor), "QQuickComboBox")->property("options").toList()) {
            texts << option.toMap().value(QStringLiteral("text")).toString();
        }
        return texts.join(QLatin1Char('|'));
    };
    EXPECT_EQ(texts("shadersText"), QStringLiteral("None|My Bloom"));
    EXPECT_EQ(texts("shadersPane"), QStringLiteral("None|My Trail"));
    EXPECT_EQ(texts("shadersPaneEffects"), QStringLiteral("None|My Panes|Phosphor panes"));
    EXPECT_EQ(texts("shadersCursor"), QStringLiteral("None|My Trail|Same|two"));
    EXPECT_EQ(texts("shadersTabTransition"), QStringLiteral("None|Phosphor tabs|Plain tabs"));
    EXPECT_EQ(texts("shadersWindow"), QStringLiteral("None|Phosphor depths"));
    EXPECT_EQ(texts("shadersOverlayTransition"), QStringLiteral("None|Overlay fade"));
    EXPECT_EQ(control(row("shadersPane"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("No Place")));
    // The dialog has the same names as the lists. A pack can have whole numbers below 0.
    m_settings->setValue(QStringLiteral("Shaders"), QStringLiteral("cursor"), words("one two"));
    click(named(row("shadersParams"), "Edit"));
    EXPECT_EQ(shown("effect_one")->property("text"), QVariant(QStringLiteral("Same")));
    EXPECT_EQ(shown("effect_two")->property("text"), QVariant(QStringLiteral("two")));
    QQuickItem* const shift = control(shown("one.shift"), "QQuickSpinBox");
    ASSERT_TRUE(shift);
    shift->property("contentItem").value<QQuickItem*>()->forceActiveFocus(Qt::TabFocusReason);
    type("-5");
    press(Qt::Key_Return);
    EXPECT_EQ(shift->property("displayText"), QVariant(QStringLiteral("-5")));
    press(Qt::Key_Escape);
    m_settings->discard({{QStringLiteral("Shaders"), QStringLiteral("cursor")}});

    // The user adds a pack, and comes back to the settings app.
    add("rain", R"({"id": "rain", "fragmentShader": "effect.frag", "name": "Rain", "places": ["background"]})");
    Q_EMIT qGuiApp->applicationStateChanged(Qt::ApplicationActive);
    EXPECT_EQ(texts("shadersBackground"), QStringLiteral("None|Rain"));

    // The registry warns about each pack that it skips. A warning of the page itself stays.
    warnings().removeIf([this](const QString& text) {
        return text.contains(m_dir.path()) || text.startsWith(QLatin1String("  (root): Required property"));
    });
}

TEST_F(AfterglowPagesTest, ADialogChangesTheParametersOfTheEffects)
{
    // The pack has no parameter "old", and it takes no text for a number. The terminal uses the default then.
    const QByteArray params = R"({"bloom": {"old": 1, "radius": "x", "strength": 0.333}, "gone": {"a": 1}})";
    open("effects", "EffectsPage.qml",
         R"({"Shaders": {"pane": ["bloom", "missing"], "window": ["bloom"], "params": )" + params + "}}");
    const QVariant original = value("shadersParams");
    ASSERT_TRUE(row("shadersParams"));
    QQuickItem* const edit = named(row("shadersParams"), "Edit");
    ASSERT_TRUE(edit);
    click(edit);
    // One part for each effect with parameters, in the order of the page. "Overlay fade" has none.
    ASSERT_TRUE(shown("effect_bloom"));
    EXPECT_TRUE(named(shown("effect_bloom"), "Panes, Window"));
    EXPECT_TRUE(named(shown("effect_phosphor-tabs"), "Tab transition"));
    EXPECT_TRUE(named(shown("effect_phosphor-panes"), "Pane transition"));
    EXPECT_TRUE(shown("effect_phosphor-overview"));
    EXPECT_FALSE(shown("effect_overlay-fade"));
    EXPECT_FALSE(shown("effect_missing"));
    const auto slider = [this](const char* name) {
        return control(shown(name), "QQuickSlider");
    };
    ASSERT_TRUE(shown("bloom.radius"));
    EXPECT_EQ(readout(slider("bloom.radius")), QStringLiteral("6.0"));
    EXPECT_EQ(readout(slider("bloom.strength")), QStringLiteral("0.333"));
    EXPECT_EQ(slider("bloom.strength")->property("to"), QVariant(2.0));
    // "Save" without a change writes nothing.
    click(shown("accept"));
    EXPECT_FALSE(shown("effect_bloom"));
    EXPECT_FALSE(m_controller->isDirty());
    EXPECT_EQ(value("shadersParams"), original);

    click(edit);
    press(slider("bloom.strength"), Qt::Key_Right);
    EXPECT_EQ(readout(slider("bloom.strength")), QStringLiteral("0.34"));
    EXPECT_FALSE(m_controller->isDirty());
    press(Qt::Key_Escape);
    EXPECT_FALSE(shown("effect_bloom"));
    EXPECT_FALSE(m_controller->isDirty());

    click(edit);
    EXPECT_EQ(readout(slider("bloom.strength")), QStringLiteral("0.333"));
    press(slider("bloom.strength"), Qt::Key_Right);
    shown("effect_bloom")->setProperty("expanded", false);
    shown("effect_phosphor-tabs")->setProperty("expanded", true);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return shown("phosphor-tabs.style") && !shown("bloom.radius");
    }));
    QTest::qWait(300);
    // The names of the pack, not its numbers.
    QQuickItem* const style = control(shown("phosphor-tabs.style"), "QQuickComboBox");
    ASSERT_TRUE(style);
    EXPECT_EQ(style->property("displayText"), QVariant(QStringLiteral("Slide")));
    press(style, Qt::Key_Down);
    EXPECT_EQ(style->property("displayText"), QVariant(QStringLiteral("Fade")));
    press(control(shown("phosphor-tabs.followTheme"), "QQuickSwitch"), Qt::Key_Space);
    QQuickItem* const color = colorButton(shown("phosphor-tabs.stop0"));
    EXPECT_EQ(color->property("color").value<QColor>(), QColor(0x22, 0xd3, 0xee));
    color->setProperty("color", QColor(0x34, 0xd3, 0x99));
    ASSERT_TRUE(QMetaObject::invokeMethod(color, "edited"));
    // Back to the default is no value of the user.
    press(control(shown("phosphor-tabs.followTheme"), "QQuickSwitch"), Qt::Key_Space);
    click(shown("accept"));
    m_controller->apply();
    const QByteArray json = R"({"bloom": {"old": 1, "radius": "x", "strength": 0.34}, "gone": {"a": 1},
        "phosphor-tabs": {"style": 1, "stop0": "#34d399"}})";
    EXPECT_EQ(saved("Shaders").value(QLatin1String("params")).toObject(), QJsonDocument::fromJson(json).object());

    // The reset of an effect takes its values out of the file. What the pack does not have stays.
    click(edit);
    click(shown("reset_bloom"));
    EXPECT_FALSE(shown("reset_bloom"));
    // The button is gone, so the keyboard goes on at the next control.
    ASSERT_TRUE(m_window->activeFocusItem());
    EXPECT_TRUE(m_window->activeFocusItem()->isVisible());
    EXPECT_NE(m_window->activeFocusItem()->objectName(), QStringLiteral("reset_bloom"));
    EXPECT_EQ(readout(slider("bloom.strength")), QStringLiteral("0.35"));
    click(shown("accept"));
    m_controller->apply();
    EXPECT_EQ(saved("Shaders").value(QLatin1String("params")).toObject().value(QLatin1String("bloom")).toObject(),
              (QJsonObject{{QStringLiteral("old"), 1}}));
}

TEST_F(AfterglowPagesTest, TheNamesOfTheValuesCountFromZeroWithoutALowerLimit)
{
    const Afterglow::Test::Saved configHome("XDG_CONFIG_HOME", m_dir.path().toUtf8() + '/');
    const QDir pack(PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME))
                    + QStringLiteral("/shaders/rain"));
    ASSERT_TRUE(pack.path().startsWith(m_dir.path()));
    ASSERT_TRUE(pack.mkpath(QStringLiteral(".")));
    QFile metadata(pack.filePath(QStringLiteral("metadata.json")));
    ASSERT_TRUE(metadata.open(QIODevice::WriteOnly));
    const QByteArray longName = QByteArray("A very long name of a value ").repeated(8).trimmed();
    metadata.write(
        R"({"id": "rain", "name": "Rain", "fragmentShader": "effect.frag", "places": ["pane"], "parameters": [
        {"id": "style", "name": "Style", "type": "int", "default": 0, "max": 1, "options": ["Slide", ")"
        + longName + R"("]}]})");
    metadata.close();
    QFile shader(pack.filePath(QStringLiteral("effect.frag")));
    ASSERT_TRUE(shader.open(QIODevice::WriteOnly));
    shader.close();

    open("effects", "EffectsPage.qml", R"({"Shaders": {"pane": ["rain"], "params": {"rain": {"style": -1}}}})");
    click(named(row("shadersParams"), "Edit"));
    ASSERT_TRUE(shown("rain.style"));
    QQuickItem* const style = control(shown("rain.style"), "QQuickComboBox");
    ASSERT_TRUE(style);
    // The value of the file has no name.
    EXPECT_EQ(style->property("displayText"), QVariant(QStringLiteral("-1")));
    ASSERT_TRUE(QMetaObject::invokeMethod(style, "picked", Q_ARG(QVariant, 1)));
    EXPECT_EQ(style->property("displayText"), QVariant(QString::fromLatin1(longName)));
    settle();
    // A long name leaves space for the name of the parameter.
    EXPECT_LE(style->width(), shown("rain.style")->width() * 0.6);
    EXPECT_LE(style->parentItem()->width(), shown("rain.style")->width() * 0.6);
    click(shown("accept"));
    m_controller->apply();
    EXPECT_EQ(saved("Shaders").value(QLatin1String("params")).toObject().value(QLatin1String("rain")).toObject(),
              (QJsonObject{{QStringLiteral("style"), 1}}));
    // The registry warns about the short metadata of the pack.
    warnings().removeIf([this](const QString& text) {
        return text.contains(m_dir.path()) || text.startsWith(QLatin1String("  (root): Required property"));
    });
}

TEST_F(AfterglowPagesTest, TheResetOfAClosedEffectKeepsTheKeyboardAtTheEffect)
{
    open("effects", "EffectsPage.qml", R"({"Shaders": {"pane": ["bloom"], "tabTransition": "", "paneEffects": "",
        "overview": "", "params": {"bloom": {"strength": 0.5}}}})");
    click(named(row("shadersParams"), "Edit"));
    QQuickItem* const effect = shown("effect_bloom");
    ASSERT_TRUE(effect);
    effect->setProperty("expanded", false);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return !shown("bloom.strength");
    }));
    press(shown("reset_bloom"), Qt::Key_Space);
    EXPECT_FALSE(shown("reset_bloom"));
    // The next control is "Cancel", and Return would lose the changes.
    QQuickItem* const focused = m_window->activeFocusItem();
    ASSERT_TRUE(focused);
    EXPECT_TRUE(focused->isVisible());
    EXPECT_TRUE(focused == effect || effect->isAncestorOf(focused));
}

TEST_F(AfterglowPagesTest, EffectsWithoutParametersHaveAnEmptyDialog)
{
    open(
        "effects", "EffectsPage.qml",
        R"({"Shaders": {"tabTransition": "", "paneEffects": "", "overview": "", "params": {"bloom": {"radius": 7}}}})");
    ASSERT_TRUE(row("shadersParams"));
    click(named(row("shadersParams"), "Edit"));
    EXPECT_TRUE(named(m_window->contentItem(), "The effects in use have no parameters"));
    EXPECT_FALSE(shown("reject"));
    click(named(m_window->contentItem(), "Close"));
    EXPECT_FALSE(named(m_window->contentItem(), "The effects in use have no parameters"));
    EXPECT_FALSE(m_controller->isDirty());
}

/// Folders of its own for the script packages of the user, below @p dir
class PackageFolders
{
public:
    explicit PackageFolders(const QTemporaryDir& dir)
        : m_configHome("XDG_CONFIG_HOME", dir.path().toUtf8())
        , m_dataHome("XDG_DATA_HOME", dir.filePath(QStringLiteral("data")).toUtf8())
        , m_dataDirs("XDG_DATA_DIRS", dir.filePath(QStringLiteral("none")).toUtf8())
        , scripts(PhosphorPaths::appConfigDirFor(App) + QStringLiteral("/scripts/"))
        , library(dir.filePath(QStringLiteral("data/")) + PhosphorPaths::appDataSubdirFor(App)
                  + QStringLiteral("/packages/"))
    {
        EXPECT_TRUE(scripts.startsWith(dir.path()));
    }
    /// A package with the effect @p effect. @p permissions are the members of its JSON object.
    void add(const QString& directory, const char* id, const char* effect, const char* permissions = nullptr,
             const char* name = nullptr) const
    {
        const QString package = directory + QLatin1String(id);
        const QString more =
            (permissions ? QStringLiteral(R"(, "permissions": {%1})").arg(QLatin1String(permissions)) : QString())
            + (name ? QStringLiteral(R"(, "name": "%1")").arg(QLatin1String(name)) : QString());
        put(package + QStringLiteral("/package.json"),
            QStringLiteral(R"({"id": "%1", "version": "1.0.0", "api_version": 1, "entry": "main",
                "modules": {"main": "init.luau"}, "shaders": {"path": "shaders"}%2})")
                .arg(QLatin1String(id), more));
        put(package + QStringLiteral("/init.luau"), QStringLiteral("return {}"));
        put(package + QStringLiteral("/shaders/wall/metadata.json"),
            QStringLiteral(
                R"({"id": "%1.wall", "name": "%2", "fragmentShader": "effect.frag", "places": ["overview"]})")
                .arg(QLatin1String(id), QLatin1String(effect)));
        put(package + QStringLiteral("/shaders/wall/effect.frag"), QStringLiteral("// an effect"));
    }

private:
    static void put(const QString& path, const QString& text)
    {
        ASSERT_TRUE(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(text.toUtf8()), text.toUtf8().size());
    }

    inline static const QString App = QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME);
    const Afterglow::Test::Saved m_configHome;
    const Afterglow::Test::Saved m_dataHome;
    const Afterglow::Test::Saved m_dataDirs;

public:
    const QString scripts;
    const QString library;
};

TEST_F(AfterglowPagesTest, APackageThatAsksForPermissionsTurnsOnAfterAQuestion)
{
    const PackageFolders packages(m_dir);
    const char* const reads = R"("terminal.read": "Finds <b>agents</b>")";
    packages.add(packages.library, "fleet", "Fleet wall", reads, "Agent Fleet");
    packages.add(packages.library, "plain", "Plain wall");
    packages.add(packages.scripts, "mine", "My wall");
    openPermissions(R"({"Scripts": {"packages": {"fleet": {"note": 1}, "gone": {"enabled": true}}}})");
    const auto toggle = [this](const char* name) {
        QQuickItem* const line = shown(name);
        return line ? control(line, "QQuickSwitch") : nullptr;
    };
    const auto entries = [this] {
        return saved("Scripts").value(QLatin1String("packages")).toObject();
    };
    const auto object = [](const char* json) {
        return QJsonDocument::fromJson(json).object();
    };
    ASSERT_TRUE(toggle("package_fleet"));
    EXPECT_EQ(shown("package_fleet")->property("text"), QVariant(QStringLiteral("Agent Fleet")));
    // A package of a scripts directory is on by itself.
    EXPECT_TRUE(toggle("package_mine")->property("checked").toBool());
    EXPECT_FALSE(toggle("package_plain")->property("checked").toBool());
    EXPECT_FALSE(toggle("package_fleet")->property("checked").toBool());
    EXPECT_FALSE(shown("package_gone"));

    // The question has the safe answer on Return, on Escape and on "Cancel", and the switch stays off.
    for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Escape}) {
        click(toggle("package_fleet"));
        ASSERT_TRUE(shown("packagePermissions"));
        ASSERT_TRUE(named(m_window->contentItem(), "Turn on Agent Fleet?"));
        press(key);
        EXPECT_FALSE(shown("packagePermissions"));
        EXPECT_FALSE(toggle("package_fleet")->property("checked").toBool());
        EXPECT_FALSE(m_controller->isDirty());
    }
    click(toggle("package_fleet"));
    QQuickItem* const root = m_window->contentItem();
    EXPECT_TRUE(named(root, "The package asks for these permissions."));
    EXPECT_TRUE(named(root, "Reads the text of panes and the commands that you run"));
    // A text of the package is no markup.
    ASSERT_TRUE(named(root, "Finds <b>agents</b>"));
    EXPECT_EQ(named(root, "Finds <b>agents</b>")->property("textFormat").toInt(), int(Qt::PlainText));
    EXPECT_FALSE(named(root, "New"));
    click(shown("accept"));
    EXPECT_TRUE(toggle("package_fleet")->property("checked").toBool());
    m_controller->apply();
    EXPECT_EQ(entries(), object(R"({"fleet": {"note": 1, "enabled": true, "permissions": ["terminal.read"]},
        "gone": {"enabled": true}})"));

    // No permissions, no question. Off needs none, too.
    click(toggle("package_plain"));
    EXPECT_FALSE(shown("packagePermissions"));
    click(toggle("package_mine"));
    click(toggle("package_fleet"));
    EXPECT_FALSE(shown("packagePermissions"));
    m_controller->apply();
    EXPECT_EQ(entries(), object(R"({"fleet": {"note": 1, "enabled": false, "permissions": ["terminal.read"]},
        "gone": {"enabled": true}, "mine": {"enabled": false}, "plain": {"enabled": true}})"));
    warnings().removeIf([this](const QString& text) {
        return text.contains(m_dir.path());
    });
}

TEST_F(AfterglowPagesTest, AnUpdateOfAPackageAsksAgain)
{
    const PackageFolders packages(m_dir);
    packages.add(packages.library, "status", "Status wall",
                 R"("process": "Runs git", "open_url": "Opens a commit", "terminal.read": "Finds commits")");
    openPermissions(R"({"Scripts": {"packages": {"status": {"enabled": true, "permissions": ["process"]}}}})");
    // The terminal does not load the package before the user approves the rest.
    QQuickItem* const toggle = control(shown("package_status"), "QQuickSwitch");
    ASSERT_TRUE(toggle);
    EXPECT_FALSE(toggle->property("checked").toBool());
    const QJsonObject before = saved("Scripts");
    click(toggle);
    ASSERT_TRUE(shown("packagePermissions"));
    click(shown("reject"));
    EXPECT_FALSE(shown("packagePermissions"));
    EXPECT_FALSE(toggle->property("checked").toBool());
    EXPECT_FALSE(m_controller->isDirty());
    m_controller->apply();
    EXPECT_EQ(saved("Scripts"), before);
    click(toggle);
    QQuickItem* const root = m_window->contentItem();
    EXPECT_TRUE(named(root, "The new version asks for 2 more permissions."));
    {
        const PluralForms forms("PackageQuestion");
        m_engine->retranslate();
        EXPECT_TRUE(named(root, "few: The new version asks for 2 more permissions."));
    }
    EXPECT_TRUE(named(root, "This package can run any program as you."));
    EXPECT_TRUE(named(root, "This package can send what you type and see to another place."));
    for (const auto& [name, isNew] :
         {std::pair{"permission_process", false}, {"permission_open_url", true}, {"permission_terminal.read", true}}) {
        ASSERT_TRUE(shown(name)) << name;
        EXPECT_EQ(bool(named(shown(name), "New")), isNew) << name;
    }

    // The package gets one more while the question is open. The user approves only what the question shows.
    packages.add(
        packages.library, "status", "Status wall",
        R"("process": "Runs git", "open_url": "Opens a commit", "terminal.read": "Finds commits", "mux": "x")");
    click(shown("accept"));
    m_controller->apply();
    EXPECT_EQ(saved("Scripts").value(QLatin1String("packages")).toObject(),
              QJsonDocument::fromJson(R"({"status": {"enabled": true,
                  "permissions": ["terminal.read", "process", "open_url"]}})")
                  .object());
    EXPECT_FALSE(toggle->property("checked").toBool());
    warnings().removeIf([this](const QString& text) {
        return text.contains(m_dir.path());
    });
}

TEST_F(AfterglowPagesTest, AnUpdateWithOnlyOtherPermissionsMarksEachOfThem)
{
    const PackageFolders packages(m_dir);
    packages.add(packages.library, "status", "Status wall", R"("open_url": "Opens a commit", "mux": "Runs git")");
    openPermissions(R"({"Scripts": {"packages": {"status": {"enabled": true, "permissions": ["process"]}}}})");
    click(control(shown("package_status"), "QQuickSwitch"));
    EXPECT_TRUE(named(m_window->contentItem(), "The new version asks for 2 more permissions."));
    // A screen reader reads all of the question before the answer.
    QQuickItem* const card = findItem(m_window->contentItem(), [](const QQuickItem* item) {
        return item->isVisible() && item->property("title").toString().startsWith(QLatin1String("Turn on"));
    });
    ASSERT_TRUE(card);
    EXPECT_TRUE(description(card).contains(QLatin1String("clipboard, new. Opens a commit")))
        << qPrintable(description(card));
    // A reason without a period does not run into the next permission.
    EXPECT_EQ(description(card).count(QLatin1Char('\n')), 1) << qPrintable(description(card));
    ASSERT_TRUE(shown("permission_open_url"));
    EXPECT_TRUE(named(shown("permission_open_url"), "New"));
    warnings().removeIf([this](const QString& text) {
        return text.contains(m_dir.path());
    });
}

TEST_F(AfterglowPagesTest, TheDialogFindsAnEffectAsTheTerminalDoes)
{
    // The terminal takes a pack of a package only as "tool.wall". So "BLOOM" is the pack of Afterglow, also with a
    // package that gives its pack the same name.
    const PackageFolders packages(m_dir);
    packages.add(packages.library, "aaa", "Bloom");
    const QList<Packs::Pack> packs = Packs::available(Packs::searchDirs(m_dir.path()));
    const auto depths = std::ranges::find(packs, QStringLiteral("phosphor-depths"), &Packs::Pack::ref);
    ASSERT_NE(depths, packs.cend());
    ASSERT_FALSE(depths->id.isEmpty());
    ASSERT_NE(depths->id, depths->ref);
    open("effects", "EffectsPage.qml",
         R"({"Scripts": {"packages": {"aaa": {"enabled": true}}}, "Shaders": {"pane": ["BLOOM"], "text": [" bloom "],
            "background": [")"
             + depths->id.toUtf8() + R"("], "params": {"BLOOM": {"strength": 0.5}, "bloom": {"strength": 0.7}}}})");
    click(named(row("shadersParams"), "Edit"));
    ASSERT_TRUE(shown("BLOOM.strength"));
    EXPECT_EQ(readout(control(shown("BLOOM.strength"), "QQuickSlider")), QStringLiteral("0.50"));
    EXPECT_TRUE(shown("effect_bloom"));
    EXPECT_TRUE(shown(QByteArray("effect_" + depths->id.toUtf8()).constData()));
    warnings().removeIf([this](const QString& text) {
        return text.contains(m_dir.path());
    });
}

TEST_F(AfterglowPagesTest, ASliderOfAnEffectKeepsTheLimitOfItsPack)
{
    open("effects", "EffectsPage.qml", R"({"Shaders": {"tabTransition": "", "paneEffects": ""}})");
    click(named(row("shadersParams"), "Edit"));
    ASSERT_TRUE(shown("phosphor-overview.margin"));
    QQuickItem* const slider = control(shown("phosphor-overview.margin"), "QQuickSlider");
    EXPECT_EQ(slider->property("to"), QVariant(0.3));
    press(slider, Qt::Key_Right);
    EXPECT_EQ(readout(slider), QStringLiteral("0.071"));
    EXPECT_EQ(slider->property("to"), QVariant(0.3));
}

// In one folder, the terminal gives a name that several packs have to the one with the last UUID.
TEST_F(AfterglowPagesTest, ANameOfSeveralPacksMeansTheSameAsInTheTerminal)
{
    const QDir packs(m_dir.filePath(QStringLiteral("shaders")));
    for (int i = 0; i < 6; ++i) {
        const QString folder = QStringLiteral("pack-%1").arg(i);
        ASSERT_TRUE(packs.mkpath(folder));
        QFile file(packs.filePath(folder + QStringLiteral("/metadata.json")));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_GT(file.write(R"({"id": ")" + folder.toUtf8()
                             + R"(", "fragmentShader": "effect.frag", "name": "Same", "places": ["cursor"]})"),
                  0);
        QFile shader(packs.filePath(folder + QStringLiteral("/effect.frag")));
        ASSERT_TRUE(shader.open(QIODevice::WriteOnly));
    }
    const QList<Packs::Pack> list = Packs::available({packs.path()});
    ASSERT_EQ(list.size(), 6);
    const std::optional<qsizetype> found = Packs::namesOf(list).find(QStringLiteral("same"));
    ASSERT_TRUE(found);
    EXPECT_EQ(list.at(*found).id, std::ranges::max(list, {}, &Packs::Pack::id).id);
}

// A script package that is on brings its effects, by the same rules as in the terminal: one of a scripts directory is
// on by itself, and one of the library needs its switch and the approval of its permissions. The page turns none on.
TEST_F(AfterglowPagesTest, ThePackagesThatAreOnBringTheirEffects)
{
    const PackageFolders packages(m_dir);
    packages.add(packages.scripts, "mine", "My wall");
    packages.add(packages.library, "plain", "Plain wall");
    packages.add(packages.library, "reader", "Reader wall", R"("terminal.read": "Reads the text")");
    open("effects", "EffectsPage.qml", R"({"Shaders": {"overview": "plain.wall"}})");
    const auto effects = [this] {
        QStringList refs;
        for (const QVariant& option : control(row("shadersOverview"), "QQuickComboBox")->property("options").toList()) {
            const QVariantMap entry = option.toMap();
            if (const QString ref = entry.value(QStringLiteral("value")).toString(); ref.contains(QLatin1Char('.'))) {
                refs << ref + QLatin1Char('=') + entry.value(QStringLiteral("text")).toString();
            }
        }
        return refs.join(QLatin1Char('|'));
    };
    EXPECT_EQ(effects(), QStringLiteral("mine.wall=My wall"));
    EXPECT_FALSE(m_controller->isDirty());
    // The value of a package that is off stays, and the row shows it.
    EXPECT_EQ(control(row("shadersOverview"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("plain.wall")));

    const auto setPackages = [this](const char* json) {
        m_settings->setValue(QStringLiteral("Scripts"), QStringLiteral("packages"),
                             QJsonDocument::fromJson(json).object().toVariantMap());
    };
    setPackages(R"({"plain": {"enabled": true}, "reader": {"enabled": true}, "mine": {"enabled": false}})");
    EXPECT_EQ(effects(), QStringLiteral("plain.wall=Plain wall"));
    EXPECT_EQ(control(row("shadersOverview"), "QQuickComboBox")->property("displayText"),
              QVariant(QStringLiteral("Plain wall")));
    setPackages(R"({"reader": {"enabled": true, "permissions": ["terminal.read"]}})");
    EXPECT_EQ(effects(), QStringLiteral("mine.wall=My wall|reader.wall=Reader wall"));

    // No package loads while the scripts are off.
    m_settings->setValue(QStringLiteral("Scripts"), QStringLiteral("enabled"), false);
    EXPECT_EQ(effects(), QString());

    // The registry warns about the bundled packs that this folder does not have.
    warnings().removeIf([this](const QString& text) {
        return text.contains(m_dir.path());
    });
}

} // namespace Afterglow::ControlModule

int main(int argc, char** argv)
{
    const QTemporaryDir fonts;
    if (!fonts.isValid() || !Afterglow::ControlModule::installFonts(fonts)) {
        std::fputs("The fonts of the test are not installed\n", stderr);
        return 1;
    }
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QSG_RHI_BACKEND", "software");
    QQuickStyle::setStyle(QStringLiteral("Phosphor.Style"));
    // No test opens a dialog of the desktop.
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QGuiApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    ::testing::UnitTest::GetInstance()->listeners().Append(new Afterglow::ControlModule::EndTestOnFailure);
    return RUN_ALL_TESTS();
}

#include "test_afterglow_pages.moc"
