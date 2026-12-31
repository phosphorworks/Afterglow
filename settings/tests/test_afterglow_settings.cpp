// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The settings of the control module: its schema, its pages as data, the changes of the user, and config.json. The
// reader and the schema of Afterglow itself give the expected results.

#include "afterglowpages.h"
#include "afterglowsettings.h"
#include "configschema.h"

#include "config/SettingRules.h"
#include "config/Settings.h"

#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorConfig/Schema.h>
#include <PhosphorControl/Notice.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QQmlPropertyMap>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>

#include <unistd.h>

namespace Afterglow::ControlModule {
namespace {

using PhosphorControl::ConfigKey;

const QString kFont = QStringLiteral("Font");
const QString kWeight = QStringLiteral("weight");
const QString kTerminal = QStringLiteral("Terminal");
const QString kScrollback = QStringLiteral("scrollback");
const QString kColors = QStringLiteral("Colors");
const QString kScripts = QStringLiteral("Scripts");
const QString kEnabled = QStringLiteral("enabled");

/// The settings that no page shows, by the reason. A person decides about each new setting.
const QMap<QString, QStringList>& settingsWithoutRow()
{
    static const QMap<QString, QStringList> Keys{
        {QStringLiteral("a limit that protects the program"),
         {QStringLiteral("Control.eventInterval"),
          QStringLiteral("Graphics.quota"),
          QStringLiteral("Mcp.maxWaitTimeout"),
          QStringLiteral("Mcp.outputLimit"),
          QStringLiteral("Mcp.screenshotMaxSize"),
          QStringLiteral("Mcp.tailLines"),
          QStringLiteral("Mcp.waitTimeout"),
          QStringLiteral("Mux.eventQueue"),
          QStringLiteral("Mux.historyWait"),
          QStringLiteral("Mux.keptNotifications"),
          QStringLiteral("Mux.signInTimeout"),
          QStringLiteral("Mux.startTimeout"),
          QStringLiteral("Mux.windowHistory"),
          QStringLiteral("Notifications.rateLimit"),
          QStringLiteral("Notifications.rateWindow"),
          QStringLiteral("Notifications.statusInterval"),
          QStringLiteral("Scripts.commandOutputLimit"),
          QStringLiteral("Scripts.commandRunLimit"),
          QStringLiteral("Scripts.commandStdinLimit"),
          QStringLiteral("Scripts.commandTimeout"),
          QStringLiteral("Scripts.cpuBudget"),
          QStringLiteral("Scripts.graphCacheEntries"),
          QStringLiteral("Scripts.graphCompileTime"),
          QStringLiteral("Scripts.graphGpuBudget"),
          QStringLiteral("Scripts.graphGpuFrameLimit"),
          QStringLiteral("Scripts.graphLoopLimit"),
          QStringLiteral("Shaders.graphMemory"),
          QStringLiteral("Terminal.dragAnswerWait"),
          QStringLiteral("Terminal.dragTreeLifetime"),
          QStringLiteral("Terminal.fileTransferDeltaLimit"),
          QStringLiteral("Terminal.pagerOutputLimit"),
          QStringLiteral("Terminal.paneMemoryMax"),
          QStringLiteral("Terminal.paneScopes"),
          QStringLiteral("Terminal.pasteReadTimeout"),
          QStringLiteral("Terminal.sshControlPersist"),
          QStringLiteral("Terminal.uploadLimit")}},
        {QStringLiteral("a time or a step of a key or a mouse action"),
         {QStringLiteral("Keybinds.sequenceTimeout"), QStringLiteral("Keybinds.tableTimeout"),
          QStringLiteral("Mouse.autoScrollInterval"), QStringLiteral("Mouse.touchSelectHold"),
          QStringLiteral("Window.resizeStepCells")}},
        {QStringLiteral("a value for experts, which stays in the file"),
         {QStringLiteral("Keybinds.remapModifiers"), QStringLiteral("Keybinds.tables"),
          QStringLiteral("Links.remoteClients"), QStringLiteral("Mux.remoteCommand"),
          QStringLiteral("Mux.updateEnvironment")}},
        {QStringLiteral("a row of the shared page of the shaders, which is not here yet"),
         {QStringLiteral("Audio.extraSmoothing"), QStringLiteral("Audio.framerate"),
          QStringLiteral("Audio.higherCutoff"), QStringLiteral("Audio.inputSource"),
          QStringLiteral("Audio.lowerCutoff"), QStringLiteral("Audio.smoothing")}},
        {QStringLiteral("the default curve is a spring, which has no duration, and the page has only the curve"),
         {QStringLiteral("Animation.bellDuration"), QStringLiteral("Animation.cursorDuration"),
          QStringLiteral("Animation.overviewDuration"), QStringLiteral("Animation.scrollDuration"),
          QStringLiteral("Animation.splitDuration"), QStringLiteral("Animation.tabDuration")}},
        {QStringLiteral("the page has a row for the titles of the panes, and not for the headers"),
         {QStringLiteral("Window.paneHeaderHeight"), QStringLiteral("Window.paneHeaders")}},
        {QStringLiteral("for agents, not for the user"), {QStringLiteral("Mcp.endSessionOnExit")}},
        {QStringLiteral("a switch for a faulty driver"), {QStringLiteral("Shaders.compute")}},
        {QStringLiteral("a secret"), {QStringLiteral("Terminal.fileTransferPassword")}},
        {QStringLiteral("the page privacy has a controller of its own"),
         {QStringLiteral("Privacy.enabled"), QStringLiteral("Privacy.maskChar"), QStringLiteral("Privacy.mode"),
          QStringLiteral("Privacy.patterns"), QStringLiteral("Privacy.presets"), QStringLiteral("Privacy.redactChrome"),
          QStringLiteral("Privacy.redactTitles")}},
    };
    return Keys;
}

[[nodiscard]] QString nameOf(const ConfigKey& key)
{
    return key.first + QLatin1Char('.') + key.second;
}

/// A value that @p key can hold and that is not its default
[[nodiscard]] QVariant otherValue(const QString& group, const PhosphorConfig::KeyDef& def)
{
    switch (def.expectedType) {
    case QMetaType::Bool:
        return !def.defaultValue.toBool();
    case QMetaType::Int:
    case QMetaType::Double: {
        const auto range = def.range();
        return def.defaultValue == range->maximum ? range->minimum : range->maximum;
    }
    case QMetaType::QVariantList:
        return QVariantList{QStringLiteral("#123456")};
    case QMetaType::QVariantMap:
        return QVariantMap{{QStringLiteral("SAMPLE"), QStringLiteral("text")}};
    default:
        break;
    }
    if (!def.choices.isEmpty()) {
        const QVariant first = def.choices.constFirst().value;
        return first == def.defaultValue ? def.choices.constLast().value : first;
    }
    if (SettingRules::isColorKey(group, def))
        return QStringLiteral("#123456");
    if (SettingRules::isCurveKey(group, def.key))
        return QStringLiteral("spring:33,1");
    static const QHash<QString, QString> Texts{
        {QStringLiteral("Hints.alphabet"), QStringLiteral("qwer")},
        {QStringLiteral("Links.searchUrl"), QStringLiteral("https://example.org/?q=%s")},
        {QStringLiteral("Mouse.commandOutputModifier"), QStringLiteral("alt")},
        {QStringLiteral("QuickTerminal.shortcut"), QStringLiteral("Meta+F12")},
        {QStringLiteral("Terminal.bellSound"), QStringLiteral("~/bell.oga")},
        {QStringLiteral("Terminal.downloadDirectory"), QStringLiteral("~/files")},
        {QStringLiteral("Window.workingDirectory"), QStringLiteral("home")},
    };
    return Texts.value(group + QLatin1Char('.') + def.key, QStringLiteral("sample"));
}

class AfterglowSettingsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_dir.isValid());
        const auto schema = readConfigSchema(builtInConfigSchemaPath());
        ASSERT_TRUE(schema) << schema.error().toStdString();
        m_schema = *schema;
    }

    [[nodiscard]] QString path() const
    {
        return m_dir.filePath(QStringLiteral("afterglow/config.json"));
    }
    void write(const QByteArray& text) const
    {
        ASSERT_TRUE(QDir(m_dir.path()).mkpath(QStringLiteral("afterglow")));
        QFile file(path());
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(text), text.size());
    }
    [[nodiscard]] QByteArray bytes() const
    {
        QFile file(path());
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    [[nodiscard]] QJsonValue inFile(const QString& group, const QString& key) const
    {
        return QJsonDocument::fromJson(bytes()).object().value(group).toObject().value(key);
    }

    /// Opens the settings as a new process does.
    AfterglowSettings& open()
    {
        m_settings.reset();
        m_file = std::make_unique<PhosphorConfig::JsonBackend>(path());
        m_settings = std::make_unique<AfterglowSettings>(*m_file, m_schema);
        return *m_settings;
    }
    [[nodiscard]] static bool waitFor(const std::function<bool()>& isDone)
    {
        const QDeadlineTimer deadline(10000);
        while (!isDone() && !deadline.hasExpired())
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents | QEventLoop::AllEvents, 20);
        return isDone();
    }

    QTemporaryDir m_dir;
    PhosphorConfig::Schema m_schema;
    std::unique_ptr<PhosphorConfig::JsonBackend> m_file;
    std::unique_ptr<AfterglowSettings> m_settings;
};

// A page offers each value that Afterglow takes, and no other one.
TEST_F(AfterglowSettingsTest, TheSchemaIsTheOneOfAfterglow)
{
    const PhosphorConfig::Schema expected = SettingsStore::schema();
    EXPECT_EQ(m_schema.version, expected.version);
    EXPECT_EQ(m_schema.versionKey, expected.versionKey);
    ASSERT_EQ(m_schema.groups.keys(), expected.groups.keys());
    int numbers = 0;
    for (auto group = expected.groups.cbegin(); group != expected.groups.cend(); ++group) {
        ASSERT_EQ(m_schema.groups.value(group.key()).size(), group.value().size());
        for (const PhosphorConfig::KeyDef& theirs : group.value()) {
            const std::string name = nameOf({group.key(), theirs.key}).toStdString();
            const PhosphorConfig::KeyDef* const ours = m_schema.findKey(group.key(), theirs.key);
            ASSERT_NE(ours, nullptr) << name;
            EXPECT_EQ(ours->expectedType, theirs.expectedType) << name;
            EXPECT_EQ(ours->defaultValue.typeId(), int(theirs.expectedType)) << name;
            EXPECT_EQ(QJsonValue::fromVariant(ours->defaultValue), QJsonValue::fromVariant(theirs.defaultValue))
                << name;
            QVariantList ourChoices;
            for (const auto& choice : ours->choices)
                ourChoices.append(choice.value);
            QVariantList theirChoices;
            for (const auto& choice : theirs.choices)
                theirChoices.append(choice.value);
            EXPECT_EQ(ourChoices, theirChoices) << name;
            if (theirs.expectedType != QMetaType::Int && theirs.expectedType != QMetaType::Double)
                continue;
            ++numbers;
            const SettingRules::NumberRange range = SettingRules::rangeOf(theirs);
            ASSERT_TRUE(ours->range()) << name;
            EXPECT_EQ(ours->range()->minimum, range.minimum) << name;
            EXPECT_EQ(ours->range()->maximum, range.maximum) << name;
            const double low = range.special.value_or(range.minimum.toDouble());
            for (const double value : {low - 1, low, range.minimum.toDouble(), range.maximum.toDouble(),
                                       range.maximum.toDouble() + 1, theirs.defaultValue.toDouble()}) {
                EXPECT_EQ(valueFor(group.key(), *ours, value), theirs.validator(value)) << name << " " << value;
            }
        }
    }
    EXPECT_GT(numbers, 80);
}

TEST_F(AfterglowSettingsTest, AFaultySchemaGivesTheReason)
{
    EXPECT_FALSE(readConfigSchema(path()));
    write("{");
    EXPECT_TRUE(readConfigSchema(path()).error().contains(QLatin1String("no settings")));
    const auto reasonFor = [](const QJsonObject& entry) {
        const QJsonObject font{{kWeight, entry}};
        return configSchema({{QStringLiteral("groups"), QJsonObject{{kFont, font}}}}).error_or(QString());
    };
    EXPECT_TRUE(reasonFor({{QStringLiteral("type"), QStringLiteral("date")}}).startsWith(QLatin1String("Font.weight")));
    EXPECT_TRUE(reasonFor({{QStringLiteral("type"), QStringLiteral("integer")}, {QStringLiteral("default"), 1}})
                    .contains(QLatin1String("range")));
}

TEST_F(AfterglowSettingsTest, EachSettingIsOnOnePageOrHasAReason)
{
    QStringList names;
    QSet<QString> anchors;
    for (const PageData& page : afterglowPages()) {
        EXPECT_FALSE(page.entries.isEmpty()) << page.id.toStdString();
        for (const auto& entry : page.entries) {
            names.append(nameOf({entry.group, entry.key}));
            EXPECT_FALSE(anchors.contains(entry.anchor)) << entry.anchor.toStdString();
            anchors.insert(entry.anchor);
        }
    }
    EXPECT_TRUE(anchors.contains(QStringLiteral("quickTerminalHeight")));
    for (const QStringList& withoutRow : settingsWithoutRow())
        names.append(withoutRow);
    QStringList expected;
    for (const ConfigKey& key : open().keys())
        expected.append(nameOf(key));
    names.sort();
    expected.sort();
    for (const QString& name : std::as_const(expected))
        EXPECT_EQ(names.count(name), 1) << name.toStdString() << " needs a row on a page, or a reason for none";
    for (const QString& name : std::as_const(names))
        EXPECT_TRUE(expected.contains(name)) << name.toStdString() << " is no setting";
}

TEST_F(AfterglowSettingsTest, AfterglowReadsEachValueThatAPageWrites)
{
    AfterglowSettings& settings = open();
    for (const PageData& data : afterglowPages()) {
        AfterglowPageController page(data.id, settings, data.entries);
        ASSERT_EQ(page.anchors().size(), data.entries.size());
        for (const auto& entry : data.entries) {
            const std::string name = nameOf({entry.group, entry.key}).toStdString();
            const PhosphorConfig::KeyDef& def = *settings.keyDef(entry.group, entry.key);
            EXPECT_EQ(page.values()->value(entry.anchor), def.defaultValue) << name;
            const QVariant value = otherValue(entry.group, def);
            settings.setValue(entry.group, entry.key, value);
            EXPECT_EQ(page.values()->value(entry.anchor), value) << name;
            EXPECT_TRUE(page.isModified(entry.anchor)) << name;
        }
        EXPECT_EQ(page.customized(), page.anchors());
        EXPECT_TRUE(page.isDirty());
        QSignalSpy applied(&page, &PhosphorControl::PageController::applyResult);
        page.apply();
        ASSERT_EQ(applied.size(), 1);
        EXPECT_TRUE(applied.at(0).at(0).toBool()) << applied.at(0).at(1).toString().toStdString();
        EXPECT_FALSE(page.isDirty());
        {
            const SettingsStore afterglow(path());
            for (const auto& entry : data.entries) {
                EXPECT_EQ(afterglow.persisted(entry.group, entry.key),
                          otherValue(entry.group, *settings.keyDef(entry.group, entry.key)))
                    << nameOf({entry.group, entry.key}).toStdString();
            }
        }
        page.resetToDefaults();
        page.apply();
        QStringList kept;
        for (const auto& entry : data.entries) {
            const ConfigKey key{entry.group, entry.key};
            if (isKeptOnReset(key))
                kept.append(entry.anchor);
            EXPECT_EQ(inFile(entry.group, entry.key).isUndefined(), !isKeptOnReset(key)) << nameOf(key).toStdString();
        }
        EXPECT_EQ(page.customized(), kept);
    }
}

TEST_F(AfterglowSettingsTest, AValueThatAfterglowRefusesChangesNothing)
{
    AfterglowSettings& settings = open();
    QSignalSpy changed(&settings, &PhosphorControl::ConfigValueSource::valueChanged);
    const struct
    {
        const char* group;
        const char* key;
        QVariant value;
    } wrong[] = {
        {"Colors", "background", QStringLiteral("teal-ish")},
        {"Animation", "tabCurve", QStringLiteral("spring")},
        {"QuickTerminal", "curve", QString()},
        {"QuickTerminal", "shortcut", QStringLiteral("Meta+Nothing")},
        {"QuickTerminal", "profile", QStringLiteral("../work")},
        {"Hints", "alphabet", QStringLiteral("aa")},
        {"Links", "searchUrl", QStringLiteral("example.org")},
        {"Mouse", "commandOutputModifier", QStringLiteral("hyper")},
        {"Terminal", "downloadDirectory", QStringLiteral("files")},
        {"Terminal", "bell", QStringLiteral("loud")},
        {"Font", "weight", QStringLiteral("bold")},
        {"Font", "size", std::numeric_limits<double>::quiet_NaN()},
        {"Font", "features", QVariantMap()},
        {"Font", "color", 1},
        {"Control", "enabled", QStringLiteral("off")},
        {"Control", "allowReadText", QStringLiteral("off")},
    };
    for (const auto& [group, key, value] : wrong) {
        const QVariant before = settings.value(QLatin1String(group), QLatin1String(key));
        settings.setValue(QLatin1String(group), QLatin1String(key), value);
        EXPECT_EQ(settings.value(QLatin1String(group), QLatin1String(key)), before) << group << "." << key;
        EXPECT_FALSE(settings.isModified(QLatin1String(group), QLatin1String(key))) << group << "." << key;
    }
    EXPECT_TRUE(changed.isEmpty());

    settings.setValue(kFont, kWeight, 5000000000.0);
    EXPECT_EQ(settings.value(kFont, kWeight), 900);
    settings.setValue(kFont, kWeight, 400);
    EXPECT_FALSE(settings.isModified(kFont, kWeight));
}

TEST_F(AfterglowSettingsTest, ASaveKeepsTheRestOfTheFile)
{
    write(R"({"Font": {"weight": 500, "size": 12}, "Terminal": {"scrollback": 10000}, "Later": {"a": [1]}})");
    AfterglowSettings& settings = open();
    EXPECT_EQ(settings.value(kFont, kWeight), 500);
    settings.setValue(kFont, kWeight, 600);
    // Another program changes the file, and the watcher did not see it yet.
    write(R"({"Font": {"weight": 500, "size": 14}, "Terminal": {"scrollback": 10000}, "Later": {"a": [2]}})");
    ASSERT_TRUE(settings.save());
    const QJsonObject root = QJsonDocument::fromJson(bytes()).object();
    EXPECT_EQ(root.value(kFont).toObject(), (QJsonObject{{kWeight, 600}, {QStringLiteral("size"), 14}}));
    EXPECT_EQ(root.value(kTerminal).toObject(), (QJsonObject{{kScrollback, 10000}}));
    EXPECT_EQ(root.value(QLatin1String("Later")).toObject(), (QJsonObject{{QStringLiteral("a"), QJsonArray{2}}}));
    EXPECT_EQ(settings.value(kFont, QStringLiteral("size")), 14.0);
}

// A page offers steps and choices, and the file can hold any value that Afterglow takes. Only a change of that row
// changes it.
TEST_F(AfterglowSettingsTest, AValueWithoutAStepOrAChoiceOnAPageStays)
{
    const QByteArray text = R"({
        "Animation": {"cursorCurve": "0.11,0.22,0.33,0.44", "overlayDuration": 183, "tabDuration": 333},
        "Colors": {"minimumContrast": 4.7, "theme": "my-own-theme"},
        "Font": {"cellHeight": 1.03, "size": 12.3, "symbolMap": {"U+E000-U+F8FF": "Sample Symbols"}},
        "Hints": {"patterns": [{"action": "open", "pattern": "ab+"}]},
        "Links": {"openFilesWith": ["sample", "--line", "{line}", "{file}"], "openWith": "sample --flag"},
        "QuickTerminal": {"screen": "Not-Here-1"},
        "Scripts": {"config": {"gone": {"a": [1, 2.5]}}, "packages": {"gone": {"enabled": true}}},
        "Terminal": {"bellSoundInterval": 251, "shell": "/opt/sample/shell"},
        "Window": {"paneHeaderHeight": 31, "scrollbarHideDelay": 1251}
    })";
    write(text);
    AfterglowSettings& settings = open();
    EXPECT_TRUE(settings.notice()->text().isEmpty()) << settings.notice()->detail().toStdString();
    QJsonObject expected = QJsonDocument::fromJson(text).object();
    for (auto group = expected.constBegin(); group != expected.constEnd(); ++group) {
        const QJsonObject values = group.value().toObject();
        for (auto value = values.constBegin(); value != values.constEnd(); ++value) {
            EXPECT_EQ(QJsonValue::fromVariant(settings.value(group.key(), value.key())), value.value())
                << nameOf({group.key(), value.key()}).toStdString();
        }
    }

    // Another row of each group changes.
    const struct
    {
        const char* group;
        const char* key;
    } others[] = {{"Animation", "scroll"},      {"Colors", "boldIsBright"}, {"Font", "weight"},
                  {"Hints", "alphabet"},        {"Links", "detectUrls"},    {"QuickTerminal", "animate"},
                  {"Scripts", "allowReadText"}, {"Terminal", "scrollback"}, {"Window", "balancePadding"}};
    EXPECT_EQ(std::ssize(others), expected.size());
    for (const auto& other : others) {
        const QString group = QString::fromLatin1(other.group);
        const QString key = QString::fromLatin1(other.key);
        const QVariant value = otherValue(group, *settings.keyDef(group, key));
        settings.setValue(group, key, value);
        QJsonObject values = expected.value(group).toObject();
        values.insert(key, QJsonValue::fromVariant(value));
        expected.insert(group, values);
    }
    ASSERT_TRUE(settings.save());
    QJsonObject saved = QJsonDocument::fromJson(bytes()).object();
    for (const QString& name : saved.keys()) {
        if (!saved.value(name).isObject())
            saved.remove(name);
    }
    EXPECT_EQ(saved, expected);
}

// An approval that the user gave is no default value.
TEST_F(AfterglowSettingsTest, AResetOfThePermissionsKeepsThePackages)
{
    const QJsonObject packages{{QStringLiteral("sample"),
                                QJsonObject{{QStringLiteral("enabled"), true},
                                            {QStringLiteral("permissions"), QJsonArray{QStringLiteral("read_text")}}}}};
    const QJsonObject config{{QStringLiteral("sample"), QJsonObject{{QStringLiteral("a"), QJsonArray{1, 2.5}}}}};
    const QJsonArray indexes{QJsonObject{{QStringLiteral("name"), QStringLiteral("own")},
                                         {QStringLiteral("url"), QStringLiteral("https://example.org/index.json")}}};
    const QJsonObject kept{{QStringLiteral("config"), config},
                           {QStringLiteral("packageIndexes"), indexes},
                           {QStringLiteral("packages"), packages}};
    QJsonObject scripts = kept;
    scripts.insert(QStringLiteral("allowReadText"), false);
    write(QJsonDocument(QJsonObject{{kScripts, scripts}}).toJson());
    AfterglowSettings& settings = open();
    EXPECT_TRUE(settings.notice()->text().isEmpty()) << settings.notice()->detail().toStdString();
    const PageData& data = *std::ranges::find(afterglowPages(), QStringLiteral("permissions"), &PageData::id);
    AfterglowPageController page(data.id, settings, data.entries);
    page.resetToDefaults();
    page.resetSection(QStringLiteral("scripts"));
    EXPECT_TRUE(page.isDirty());
    page.apply();
    EXPECT_FALSE(page.isDirty());
    const QJsonObject saved = QJsonDocument::fromJson(bytes()).object().value(kScripts).toObject();
    EXPECT_EQ(QJsonDocument(saved).toJson(), QJsonDocument(kept).toJson());
}

TEST_F(AfterglowSettingsTest, NoChangeWritesNothing)
{
    AfterglowSettings& settings = open();
    EXPECT_TRUE(settings.save());
    EXPECT_FALSE(QFile::exists(path()));
}

// The file can come to hold a password, and a save keeps its permissions.
TEST_F(AfterglowSettingsTest, ANewFileIsPrivate)
{
    AfterglowSettings& settings = open();
    settings.setValue(kFont, kWeight, 600);
    ASSERT_TRUE(settings.save());
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 600);
    EXPECT_FALSE(QFile::permissions(path()) & (QFileDevice::ReadGroup | QFileDevice::ReadOther));
}

// A settings app applies all pages together, so one save has the changes of each page.
TEST_F(AfterglowSettingsTest, OneSaveWritesEachPageAndADiscardOnlyItsOwn)
{
    AfterglowSettings& settings = open();
    const auto pageOf = [&settings](const char* id) {
        const PageData& data = *std::ranges::find(afterglowPages(), QString::fromLatin1(id), &PageData::id);
        return std::make_unique<AfterglowPageController>(data.id, settings, data.entries);
    };
    const auto font = pageOf("font");
    const auto behavior = pageOf("behavior");
    settings.setValue(kFont, kWeight, 600);
    settings.setValue(kTerminal, kScrollback, 5);
    font->discard();
    EXPECT_FALSE(font->isDirty());
    EXPECT_EQ(font->values()->value(QStringLiteral("fontWeight")), 400);
    EXPECT_TRUE(behavior->isDirty());

    settings.setValue(kFont, kWeight, 700);
    font->apply();
    EXPECT_FALSE(font->isDirty());
    EXPECT_FALSE(behavior->isDirty());
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 700);
    EXPECT_EQ(inFile(kTerminal, kScrollback).toInt(), 5);
}

TEST_F(AfterglowSettingsTest, AnEditOfTheFileShowsAndAChangeOfAnotherSettingStays)
{
    write(R"({"Font": {"weight": 500}})");
    AfterglowSettings& settings = open();
    settings.setValue(kTerminal, kScrollback, 5);
    QSignalSpy baseline(&settings, &PhosphorControl::ConfigValueSource::baselineChanged);
    write(R"({"Font": {"weight": 800}})");
    ASSERT_TRUE(waitFor([&] {
        return settings.value(kFont, kWeight) == 800;
    }));
    EXPECT_EQ(baseline.size(), 1);
    EXPECT_EQ(settings.value(kTerminal, kScrollback), 5);
    EXPECT_TRUE(settings.isModified(kTerminal, kScrollback));

    // The file has the value of the change now.
    QSignalSpy changed(&settings, &PhosphorControl::ConfigValueSource::valueChanged);
    write(R"({"Font": {"weight": 800}, "Terminal": {"scrollback": 5}})");
    ASSERT_TRUE(waitFor([&] {
        return !settings.isModified(kTerminal, kScrollback);
    }));
    ASSERT_EQ(changed.size(), 1);
    EXPECT_EQ(changed.at(0).at(1).toString(), kScrollback);

    ASSERT_TRUE(QFile::remove(path()));
    ASSERT_TRUE(waitFor([&] {
        return settings.value(kFont, kWeight) == 400;
    }));
    EXPECT_TRUE(settings.notice()->text().isEmpty());
}

TEST_F(AfterglowSettingsTest, AChangeOfOneEntryKeepsTheChangesOfOthersToTheRest)
{
    const QString packages = QStringLiteral("packages");
    write(R"({"Scripts": {"packages": {"a": {"enabled": false}, "b": {"enabled": true, "permissions": ["mux"]},
        "c": {"enabled": false}}}})");
    AfterglowSettings& settings = open();
    QVariantMap entries = settings.value(kScripts, packages).toMap();
    entries.insert(QStringLiteral("a"), QVariantMap{{kEnabled, true}});
    settings.setValue(kScripts, packages, entries);
    // Another program turns one off, adds one, and removes one.
    write(R"({"Scripts": {"packages": {"a": {"enabled": false, "note": 1},
        "b": {"enabled": false, "permissions": ["mux"]}, "d": {"enabled": true}}}})");
    ASSERT_TRUE(settings.commit());
    const QByteArray expected = R"({"a": {"enabled": true, "note": 1},
        "b": {"enabled": false, "permissions": ["mux"]}, "d": {"enabled": true}})";
    EXPECT_EQ(inFile(kScripts, packages).toObject(), QJsonDocument::fromJson(expected).object());
    EXPECT_FALSE(settings.isModified(kScripts, packages));
}

TEST_F(AfterglowSettingsTest, AnEntryThatTheUserAddsOrRemovesIsTheOneOfTheUser)
{
    const QString shaders = QStringLiteral("Shaders");
    const QString params = QStringLiteral("params");
    write(R"({"Shaders": {"params": {"gone": {"strength": 0.5}, "plain": {"size": 1}}}})");
    AfterglowSettings& settings = open();
    QVariantMap entries = settings.value(shaders, params).toMap();
    entries.insert(QStringLiteral("new"), QVariantMap{{QStringLiteral("strength"), 0.5}});
    entries.remove(QStringLiteral("gone"));
    entries.remove(QStringLiteral("plain"));
    settings.setValue(shaders, params, entries);
    write(R"({"Shaders": {"params": {"gone": {"strength": 0.5, "radius": 3}, "plain": {"size": 2},
        "new": {"strength": 0.1, "radius": 3}}}})");
    ASSERT_TRUE(settings.commit());
    const QByteArray expected = R"({"new": {"strength": 0.5}})";
    EXPECT_EQ(inFile(shaders, params).toObject(), QJsonDocument::fromJson(expected).object());
}

TEST_F(AfterglowSettingsTest, AFaultyFileGivesOneNoticeAndNoSaveTouchesIt)
{
    const QByteArray faulty = "{\"Font\": {\"weight\": 500}\n\"Terminal\": {}}";
    write(faulty);
    AfterglowSettings& settings = open();
    EXPECT_EQ(settings.value(kFont, kWeight), 400);
    PhosphorControl::Notice& notice = *settings.notice();
    QSignalSpy told(&notice, &PhosphorControl::Notice::textChanged);
    ASSERT_TRUE(waitFor([&] {
        return !notice.text().isEmpty();
    }));
    EXPECT_EQ(notice.severity(), PhosphorControl::Notice::Severity::Error);
    EXPECT_TRUE(notice.detail().startsWith(QLatin1String("config.json, line 1: "))) << notice.detail().toStdString();

    settings.setValue(kTerminal, kScrollback, 5);
    const auto saved = settings.save();
    ASSERT_FALSE(saved);
    EXPECT_EQ(saved.error(), notice.detail());
    EXPECT_EQ(bytes(), faulty);
    EXPECT_TRUE(settings.isModified(kTerminal, kScrollback));
    EXPECT_EQ(told.size(), 1);

    write(R"({"Font": {"weight": 500}})");
    ASSERT_TRUE(waitFor([&] {
        return notice.text().isEmpty();
    }));
    EXPECT_EQ(settings.value(kFont, kWeight), 500);
    ASSERT_TRUE(settings.save());
    EXPECT_EQ(inFile(kTerminal, kScrollback).toInt(), 5);
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 500);

    // Now there are settings from before, and they stay.
    write("{");
    ASSERT_TRUE(waitFor([&] {
        return !notice.text().isEmpty();
    }));
    EXPECT_EQ(settings.value(kFont, kWeight), 500);
}

TEST_F(AfterglowSettingsTest, AnEmptyFileAndALinkWithoutTargetAreFaulty)
{
    write("");
    AfterglowSettings& settings = open();
    settings.setValue(kFont, kWeight, 600);
    EXPECT_FALSE(settings.save());
    EXPECT_TRUE(bytes().isEmpty());

    // A save makes the target of the link, as Afterglow does.
    ASSERT_TRUE(QFile::remove(path()));
    const QString target = m_dir.filePath(QStringLiteral("dotfiles/afterglow.json"));
    ASSERT_TRUE(QFile::link(target, path()));
    AfterglowSettings& linked = open();
    ASSERT_TRUE(waitFor([&] {
        return !linked.notice()->text().isEmpty();
    }));
    linked.setValue(kFont, kWeight, 600);
    ASSERT_TRUE(linked.save());
    EXPECT_TRUE(linked.notice()->text().isEmpty());
    EXPECT_TRUE(QFile::exists(target));
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 600);
}

// Afterglow does not take these values from the desktop when the file has them, also with the default value. A wrong
// value keeps the last good one, so it keeps this too.
TEST_F(AfterglowSettingsTest, AGivenDefaultStaysGivenAfterAMistake)
{
    const QString text = QStringLiteral("foreground");
    const QString bell = QStringLiteral("visualBellIntensity");
    const auto schemaDefault = [this](const QString& key) {
        const auto& keys = m_schema.groups.value(kColors);
        const auto def = std::ranges::find(keys, key, &PhosphorConfig::KeyDef::key);
        return def == keys.end() ? QVariant() : def->defaultValue;
    };
    const QJsonObject colors{{text, schemaDefault(text).toString()}, {bell, schemaDefault(bell).toDouble()}};
    write(QJsonDocument(QJsonObject{{kColors, colors}}).toJson());
    AfterglowSettings& settings = open();
    EXPECT_TRUE(settings.isCustomized(kColors, text));
    EXPECT_TRUE(settings.isCustomized(kColors, bell));

    for (const QByteArray& wrong : {QByteArray(R"({"Colors": {"foreground": "bogus", "visualBellIntensity": "much"}})"),
                                    QByteArray(R"({"Colors": 3})")}) {
        const QString last = settings.notice()->detail();
        write(wrong);
        ASSERT_TRUE(waitFor([&] {
            return settings.notice()->detail() != last;
        }));
        EXPECT_TRUE(settings.isCustomized(kColors, text)) << wrong.toStdString();
        EXPECT_TRUE(settings.isCustomized(kColors, bell)) << wrong.toStdString();
    }

    write("{}");
    EXPECT_TRUE(waitFor([&] {
        return !settings.isCustomized(kColors, text) && !settings.isCustomized(kColors, bell);
    }));

    write(QJsonDocument(QJsonObject{{kColors, colors}}).toJson());
    ASSERT_TRUE(waitFor([&] {
        return settings.isCustomized(kColors, bell);
    }));
    settings.reset({{kColors, bell}});
    ASSERT_TRUE(settings.save());
    EXPECT_TRUE(inFile(kColors, bell).isUndefined());
    EXPECT_FALSE(inFile(kColors, text).isUndefined());
}

// The same message as in Afterglow, and the last good value. With two mistakes in a group, the order can differ:
// config-schema.json has the keys in the order of the alphabet.
TEST_F(AfterglowSettingsTest, AWrongValueKeepsTheLastGoodOne)
{
    write(R"({"Font": {"weight": 500}, "Colors": {"background": "#101010"}})");
    AfterglowSettings& settings = open();
    SettingsStore afterglow(path());
    QSignalSpy theirs(&afterglow, &SettingsStore::mistakeFound);
    write(R"({"Font": {"weight": 5000}, "Colors": {"background": "grayish"}})");
    ASSERT_TRUE(waitFor([&] {
        return !settings.notice()->text().isEmpty() && !theirs.isEmpty();
    }));
    EXPECT_EQ(settings.notice()->detail(), theirs.at(0).at(0).toString());
    EXPECT_EQ(settings.value(kFont, kWeight), 500);
    EXPECT_EQ(settings.value(kColors, QStringLiteral("background")), QStringLiteral("#101010"));
    EXPECT_FALSE(settings.isModified(kFont, kWeight));

    // The value in use is a change here, so a save can correct the file.
    settings.setValue(kFont, kWeight, 500);
    EXPECT_TRUE(settings.isModified(kFont, kWeight));
    settings.reset({{kColors, QStringLiteral("background")}});
    ASSERT_TRUE(settings.save());
    EXPECT_TRUE(settings.notice()->text().isEmpty());
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 500);
    EXPECT_TRUE(inFile(kColors, QStringLiteral("background")).isUndefined());
}

TEST_F(AfterglowSettingsTest, TheNoticeNamesWhatStandsInForAMistake)
{
    write(R"({"Font": {"weight": 5000, "size": 12}})");
    AfterglowSettings& settings = open();
    const QString size = QStringLiteral("size");
    const auto tells = [&settings](const char* key, const char* fallback) {
        const QString detail = settings.notice()->detail();
        return detail.contains(QLatin1String(key)) && detail.endsWith(QLatin1String(fallback));
    };
    EXPECT_TRUE(tells("Font.weight", "Using the default.")) << settings.notice()->detail().toStdString();
    settings.setValue(kTerminal, kScrollback, 5);
    ASSERT_TRUE(settings.save());
    EXPECT_TRUE(tells("Font.weight", "Using the default.")) << settings.notice()->detail().toStdString();

    // Each mistake has its own text, also when only one of them has a good value from before.
    write(R"({"Font": {"weight": 5000, "size": 5000}, "Scripts": "off"})");
    ASSERT_TRUE(waitFor([&] {
        return settings.notice()->detail().count(QLatin1Char('\n')) == 2;
    })) << settings.notice()->detail().toStdString();
    const QStringList lines = settings.notice()->detail().split(QLatin1Char('\n'));
    EXPECT_TRUE(lines.at(0).startsWith(QLatin1String("config.json: Font.size")));
    EXPECT_TRUE(lines.at(0).endsWith(QLatin1String("Keeping the current value.")));
    EXPECT_TRUE(lines.at(1).startsWith(QLatin1String("config.json: Font.weight")));
    EXPECT_TRUE(lines.at(1).endsWith(QLatin1String("Using the default.")));
    EXPECT_EQ(lines.at(2), QStringLiteral("config.json: Scripts must be an object of settings. It is off now."));

    write(R"({"Font": {"weight": 600, "size": 5000}})");
    ASSERT_TRUE(waitFor([&] {
        return tells("Font.size", "Keeping the current value.");
    })) << settings.notice()->detail().toStdString();
    EXPECT_EQ(settings.value(kFont, size), 12.0);

    write("{");
    ASSERT_TRUE(waitFor([&] {
        return tells("line 1", "Keeping the current settings.");
    })) << settings.notice()->detail().toStdString();
    EXPECT_EQ(settings.value(kFont, size), 12.0);
}

TEST_F(AfterglowSettingsTest, AWrongSwitchOfTheScriptsIsOffAsInAfterglow)
{
    write(R"({"Scripts": {"enabled": "maybe"}})");
    AfterglowSettings& settings = open();
    const SettingsStore afterglow(path());
    EXPECT_FALSE(settings.value(kScripts, kEnabled).toBool());
    EXPECT_EQ(settings.value(kScripts, kEnabled), afterglow.persisted(kScripts, kEnabled));
    EXPECT_EQ(settings.notice()->detail(),
              QStringLiteral("config.json: Scripts.enabled must be true or false. It is off now."));

    // It stays off when another setting of the group changes.
    settings.setValue(kScripts, QStringLiteral("allowReadText"), false);
    ASSERT_TRUE(settings.save());
    EXPECT_EQ(inFile(kScripts, kEnabled), QJsonValue(QStringLiteral("maybe")));
    EXPECT_FALSE(settings.value(kScripts, kEnabled).toBool());
    settings.setValue(kScripts, kEnabled, true);
    ASSERT_TRUE(settings.save());
    EXPECT_TRUE(settings.value(kScripts, kEnabled).toBool());
    EXPECT_TRUE(SettingsStore(path()).persisted(kScripts, kEnabled).toBool());
}

// It may turn them off, so they are off until the first good read.
TEST_F(AfterglowSettingsTest, AFileThatWasNeverReadLeavesTheSwitchesOff)
{
    const QString control = QStringLiteral("Control");
    write("{");
    AfterglowSettings& settings = open();
    EXPECT_FALSE(settings.value(kScripts, kEnabled).toBool());
    EXPECT_FALSE(settings.value(control, kEnabled).toBool());
    EXPECT_FALSE(SettingsStore(path()).settings().control.enabled);
    write("{}");
    ASSERT_TRUE(waitFor([&] {
        return settings.value(kScripts, kEnabled).toBool();
    }));
    EXPECT_TRUE(settings.value(control, kEnabled).toBool());
    // A good value from before stays.
    write("{");
    ASSERT_TRUE(waitFor([&] {
        return !settings.notice()->text().isEmpty();
    }));
    EXPECT_TRUE(settings.value(kScripts, kEnabled).toBool());
}

// The user cannot know what the file has, so a change to the shown value counts too.
TEST_F(AfterglowSettingsTest, AChangeToTheShownValueOfAFaultyFileStays)
{
    const QByteArray faulty = R"({"Font": {"weight": 500})";
    write(faulty);
    AfterglowSettings& settings = open();
    settings.reset({{kFont, kWeight}});
    settings.setValue(kScripts, kEnabled, true);
    settings.setValue(kScripts, kEnabled, false);
    EXPECT_TRUE(settings.isModified(kFont, kWeight));
    EXPECT_FALSE(settings.save());
    write(faulty + "}");
    ASSERT_TRUE(waitFor([&] {
        return settings.save().has_value();
    }));
    EXPECT_TRUE(inFile(kFont, kWeight).isUndefined());
    EXPECT_EQ(inFile(kScripts, kEnabled), QJsonValue(false));

    // The same when the file was good before.
    write(faulty);
    ASSERT_TRUE(waitFor([&] {
        return !settings.notice()->text().isEmpty();
    }));
    settings.reset({{kFont, kWeight}});
    EXPECT_TRUE(settings.isModified(kFont, kWeight));
    write("{}");
    ASSERT_TRUE(waitFor([&] {
        return settings.notice()->text().isEmpty();
    }));
    EXPECT_FALSE(settings.isModified(kFont, kWeight));
}

// An object in place of the text would turn the scripts on.
TEST_F(AfterglowSettingsTest, ASaveDoesNotReplaceAGroupThatIsNoObject)
{
    const QByteArray text = R"({"Scripts": "off"})";
    write(text);
    AfterglowSettings& settings = open();
    EXPECT_FALSE(settings.value(kScripts, kEnabled).toBool());
    settings.setValue(kScripts, QStringLiteral("allowReadText"), false);
    settings.setValue(kFont, kWeight, 600);
    const auto saved = settings.save();
    ASSERT_FALSE(saved);
    EXPECT_EQ(saved.error(), QStringLiteral("config.json: Scripts must be an object of settings."));
    EXPECT_EQ(bytes(), text);
    EXPECT_TRUE(settings.isModified(kFont, kWeight));

    settings.discard({{kScripts, QStringLiteral("allowReadText")}});
    ASSERT_TRUE(settings.save());
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 600);
}

TEST_F(AfterglowSettingsTest, AFailedWriteKeepsTheChange)
{
    if (geteuid() == 0)
        GTEST_SKIP() << "The user root can write in each folder";
    write(R"({"Font": {"weight": 500}})");
    AfterglowSettings& settings = open();
    settings.setValue(kFont, kWeight, 600);
    const QString folder = m_dir.filePath(QStringLiteral("afterglow"));
    ASSERT_TRUE(QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const auto saved = settings.save();
    ASSERT_TRUE(
        QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    ASSERT_FALSE(saved);
    EXPECT_FALSE(saved.error().isEmpty());
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 500);
    EXPECT_TRUE(settings.isModified(kFont, kWeight));
    ASSERT_TRUE(settings.save());
    EXPECT_EQ(inFile(kFont, kWeight).toInt(), 600);
}

// The page has no rule of its own for the codes, so each spelling that HarfBuzz reads counts.
TEST(FontFeatures, SayWhatHarfBuzzReads)
{
    struct Case
    {
        const char* code;
        const char* name;
        bool isOn;
        bool isForAllText = true;
    };
    for (const auto& [code, name, isOn, isForAllText] : {Case{"liga", "liga", true},
                                                         {"+liga", "liga", true},
                                                         {"liga=on", "liga", true},
                                                         {"liga 1", "liga", true},
                                                         {"cv01=2", "cv01", true},
                                                         {"-liga", "liga", false},
                                                         {"-liga true", "liga", false},
                                                         {"liga=0", "liga", false},
                                                         {"'liga' off", "liga", false},
                                                         {"calt=OFF", "calt", false},
                                                         {"liga[:]=0", "liga", false},
                                                         {"liga[;]=0", "liga", false},
                                                         {"-liga[]", "liga", false},
                                                         {"liga[0]=0", "liga", false, false},
                                                         {"liga[3:5]", "liga", true, false},
                                                         {"LIGA", "LIGA", true}}) {
        const auto feature = SettingRules::fontFeature(QString::fromLatin1(code));
        ASSERT_TRUE(feature) << code;
        EXPECT_EQ(feature->name, QLatin1String(name)) << code;
        EXPECT_EQ(feature->isOn, isOn) << code;
        EXPECT_EQ(feature->isForAllText, isForAllText) << code;
    }
    for (const char* const code : {"", "stylistic", "liga0", "liga=x"}) {
        EXPECT_FALSE(SettingRules::fontFeature(QString::fromLatin1(code))) << code;
    }
}

} // namespace
} // namespace Afterglow::ControlModule

int main(int argc, char** argv)
{
    // ctest lists the tests in the environment of its caller. The tests need no display.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_PLATFORMTHEME", "generic");
    ::testing::InitGoogleTest(&argc, argv);
    const QGuiApplication app(argc, argv);
    PhosphorPaths::setAppDirectoryName(QStringLiteral("afterglow"));
    return RUN_ALL_TESTS();
}
