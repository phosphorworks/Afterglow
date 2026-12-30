// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowsettings.h"
#include "configschema.h"
#include "privacypagecontroller.h"

#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorControl/ApplicationController.h>

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtQml/QQmlExtensionPlugin>
#include <gtest/gtest.h>

#include <memory>

Q_IMPORT_QML_PLUGIN(Phosphor_DesignPlugin)
Q_IMPORT_QML_PLUGIN(Phosphor_StylePlugin)
Q_IMPORT_QML_PLUGIN(org_phosphor_afterglow_controlmodulePlugin)

namespace Afterglow::ControlModule {
namespace {

QJsonObject readJsonFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeJsonFile(const QString& path, const QJsonObject& obj)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented)) >= 0;
}

/// The settings in the file at a path, as the module has them
struct Config
{
    explicit Config(const QString& path)
        : file(path)
        , settings(file, readConfigSchema(builtInConfigSchemaPath()).value())
    {
    }

    PhosphorConfig::JsonBackend file;
    AfterglowSettings settings;
};

QQuickItem* findQuickItem(QQuickItem* root, QLatin1String objectName)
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

void polishTree(QQuickItem* root)
{
    if (!root)
        return;
    root->ensurePolished();
    for (QQuickItem* child : root->childItems()) {
        polishTree(child);
    }
}

void settle(QQuickItem* root)
{
    for (int turn = 0; turn < 5; ++turn) {
        QCoreApplication::processEvents();
        polishTree(root);
    }
}

TEST(PrivacyPageControllerTest, DefaultsAndRoundTripPersistencePreserveOtherSections)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("config.json"));
    ASSERT_TRUE(writeJsonFile(path, {{QStringLiteral("Window"), QJsonObject{{QStringLiteral("padding"), 12}}}}));

    Config config(path);
    PrivacyPageController ctrl(QStringLiteral("afterglow:privacy"), config.settings);

    EXPECT_FALSE(ctrl.isDirty());
    EXPECT_TRUE(ctrl.supportsReset());
    EXPECT_FALSE(ctrl.enabled());
    EXPECT_EQ(ctrl.mode(), QStringLiteral("block"));
    EXPECT_EQ(ctrl.maskChar(), QStringLiteral("\u2022"));
    EXPECT_TRUE(ctrl.presetUsername());
    EXPECT_TRUE(ctrl.presetHome());
    EXPECT_TRUE(ctrl.presetEmail());
    EXPECT_TRUE(ctrl.presetIp());
    EXPECT_TRUE(ctrl.presetTokens());
    EXPECT_TRUE(ctrl.redactTitles());
    EXPECT_TRUE(ctrl.redactChrome());
    EXPECT_TRUE(ctrl.patterns().isEmpty());
    EXPECT_EQ(ctrl.maxPatterns(), 256);
    EXPECT_TRUE(ctrl.canAddPattern());

    // The full list of presets is the default again.
    ctrl.setPresetHome(false);
    ctrl.setPresetUsername(false);
    EXPECT_TRUE(ctrl.isDirty());
    ctrl.setPresetHome(true);
    ctrl.setPresetUsername(true);
    EXPECT_FALSE(ctrl.isDirty());

    ctrl.setEnabled(true);
    ctrl.setMode(QStringLiteral("mask"));
    ctrl.setMaskChar(QStringLiteral("*"));
    ctrl.setPresetEmail(false);
    ctrl.setPresetIp(false);
    ctrl.setRedactTitles(false);
    ctrl.setRedactChrome(false);
    EXPECT_TRUE(ctrl.addPattern(QStringLiteral(R"(ACME-[0-9]{6})")));
    EXPECT_TRUE(ctrl.addPattern(QStringLiteral(R"(bearer\s+[A-Za-z0-9._-]+)")));
    EXPECT_TRUE(ctrl.isDirty());

    int applyCount = 0;
    bool applyOk = false;
    QObject::connect(&ctrl, &PhosphorControl::StagingDomain::applyResult, &ctrl, [&](bool ok, const QString&) {
        ++applyCount;
        applyOk = ok;
    });
    ctrl.apply();
    ASSERT_EQ(applyCount, 1);
    EXPECT_TRUE(applyOk);
    EXPECT_FALSE(ctrl.isDirty());

    const QJsonObject saved = readJsonFile(path);
    EXPECT_EQ(saved.value(QLatin1String("Window")).toObject().value(QLatin1String("padding")).toInt(), 12);
    const QJsonObject privacy = saved.value(QLatin1String("Privacy")).toObject();
    EXPECT_TRUE(privacy.value(QLatin1String("enabled")).toBool());
    EXPECT_EQ(privacy.value(QLatin1String("mode")).toString(), QStringLiteral("mask"));
    EXPECT_EQ(privacy.value(QLatin1String("maskChar")).toString(), QStringLiteral("*"));
    EXPECT_FALSE(privacy.value(QLatin1String("redactTitles")).toBool());
    EXPECT_FALSE(privacy.value(QLatin1String("redactChrome")).toBool());
    EXPECT_EQ(privacy.value(QLatin1String("presets")).toArray(),
              (QJsonArray{QStringLiteral("username"), QStringLiteral("home"), QStringLiteral("tokens")}));
    EXPECT_EQ(privacy.value(QLatin1String("patterns")).toArray(),
              (QJsonArray{QStringLiteral(R"(ACME-[0-9]{6})"), QStringLiteral(R"(bearer\s+[A-Za-z0-9._-]+)")}));

    // Reload into a fresh controller and verify every key matches.
    Config reloadConfig(path);
    PrivacyPageController reloaded(QStringLiteral("afterglow:privacy"), reloadConfig.settings);
    EXPECT_FALSE(reloaded.isDirty());
    EXPECT_TRUE(reloaded.enabled());
    EXPECT_EQ(reloaded.mode(), QStringLiteral("mask"));
    EXPECT_EQ(reloaded.maskChar(), QStringLiteral("*"));
    EXPECT_TRUE(reloaded.presetUsername());
    EXPECT_TRUE(reloaded.presetHome());
    EXPECT_FALSE(reloaded.presetEmail());
    EXPECT_FALSE(reloaded.presetIp());
    EXPECT_TRUE(reloaded.presetTokens());
    EXPECT_FALSE(reloaded.redactTitles());
    EXPECT_FALSE(reloaded.redactChrome());
    EXPECT_EQ(reloaded.patterns(),
              (QStringList{QStringLiteral(R"(ACME-[0-9]{6})"), QStringLiteral(R"(bearer\s+[A-Za-z0-9._-]+)")}));

    // Edit then discard restores saved values.
    reloaded.setMode(QStringLiteral("blur"));
    EXPECT_TRUE(reloaded.isDirty());
    int discardCount = 0;
    bool discardOk = false;
    QObject::connect(&reloaded, &PhosphorControl::StagingDomain::discardResult, &reloaded,
                     [&](bool ok, const QString&) {
                         ++discardCount;
                         discardOk = ok;
                     });
    reloaded.discard();
    ASSERT_EQ(discardCount, 1);
    EXPECT_TRUE(discardOk);
    EXPECT_FALSE(reloaded.isDirty());
    EXPECT_EQ(reloaded.mode(), QStringLiteral("mask"));

    // Reset to defaults stages defaults and removes Privacy keys cleanly on apply.
    reloaded.resetToDefaults();
    EXPECT_TRUE(reloaded.isDirty());
    EXPECT_FALSE(reloaded.enabled());
    EXPECT_EQ(reloaded.mode(), QStringLiteral("block"));
    EXPECT_TRUE(reloaded.patterns().isEmpty());
    reloaded.apply();
    const QJsonObject afterReset = readJsonFile(path);
    EXPECT_EQ(afterReset.value(QLatin1String("Window")).toObject().value(QLatin1String("padding")).toInt(), 12);
    EXPECT_FALSE(afterReset.contains(QLatin1String("Privacy")));
}

// The file can come to hold a password, and each save keeps its permissions.
TEST(PrivacyPageControllerTest, ANewConfigFileIsPrivate)
{
    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("afterglow/config.json"));
    Config config(path);
    PrivacyPageController page(QStringLiteral("privacy"), config.settings);
    page.setEnabled(true);
    page.apply();
    EXPECT_TRUE(readJsonFile(path).value(QLatin1String("Privacy")).toObject().value(QLatin1String("enabled")).toBool());
    EXPECT_FALSE(QFile::permissions(path) & (QFileDevice::ReadGroup | QFileDevice::ReadOther));
}

// Afterglow ignores an entry that it does not know. The page shows it, and only the user changes it.
TEST(PrivacyPageControllerTest, AnUnknownEntryOfAListStaysInTheFile)
{
    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("config.json"));
    const QJsonArray patterns{QStringLiteral("[broken"), QStringLiteral("GOOD-[0-9]+"), 7};
    const QJsonArray presets{QStringLiteral("Email"), QStringLiteral("cards")};
    ASSERT_TRUE(
        writeJsonFile(path,
                      {{QStringLiteral("Privacy"),
                        QJsonObject{{QStringLiteral("patterns"), patterns}, {QStringLiteral("presets"), presets}}}}));
    const auto inFile = [&path](QLatin1StringView key) {
        return readJsonFile(path).value(QLatin1String("Privacy")).toObject().value(key).toArray();
    };
    Config config(path);
    PrivacyPageController page(QStringLiteral("privacy"), config.settings);
    EXPECT_EQ(page.patterns(),
              (QStringList{QStringLiteral("[broken"), QStringLiteral("GOOD-[0-9]+"), QStringLiteral("7")}));
    EXPECT_TRUE(page.presetEmail());
    EXPECT_FALSE(page.presetHome());

    // Return in a row with the same text, and a switch that goes back, are no changes.
    EXPECT_TRUE(page.updatePattern(2, QStringLiteral("7")));
    EXPECT_FALSE(page.isDirty());
    page.setPresetHome(true);
    EXPECT_TRUE(page.isDirty());
    page.setPresetHome(false);
    EXPECT_FALSE(page.isDirty());

    page.setRedactTitles(false);
    page.apply();
    EXPECT_EQ(inFile(QLatin1StringView("patterns")), patterns);
    EXPECT_EQ(inFile(QLatin1StringView("presets")), presets);

    EXPECT_TRUE(page.updatePattern(1, QStringLiteral("BETTER-[0-9]+")));
    page.setPresetHome(true);
    page.apply();
    EXPECT_EQ(inFile(QLatin1StringView("patterns")),
              (QJsonArray{QStringLiteral("[broken"), QStringLiteral("BETTER-[0-9]+"), 7}));
    EXPECT_EQ(inFile(QLatin1StringView("presets")),
              (QJsonArray{QStringLiteral("home"), QStringLiteral("Email"), QStringLiteral("cards")}));
}

// Each page of the module shows the same settings.
TEST(PrivacyPageControllerTest, AChangeFromElsewhereShows)
{
    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    Config config(dir.filePath(QStringLiteral("config.json")));
    PrivacyPageController page(QStringLiteral("privacy"), config.settings);
    ASSERT_TRUE(page.addPattern(QStringLiteral("ONE")));
    page.setRowEditError(0, QStringLiteral("error"));
    int changes = 0;
    QObject::connect(&page, &PrivacyPageController::valuesChanged, &page, [&changes] {
        ++changes;
    });
    config.settings.setValue(QStringLiteral("Privacy"), QStringLiteral("patterns"),
                             QVariantList{QStringLiteral("TWO"), QStringLiteral("ONE")});
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(page.patterns(), (QStringList{QStringLiteral("TWO"), QStringLiteral("ONE")}));
    EXPECT_TRUE(page.patternError().isEmpty());
    EXPECT_TRUE(page.isDirty());
    // A save of another page writes the changes of all pages.
    ASSERT_TRUE(config.settings.save().has_value());
    EXPECT_FALSE(page.isDirty());
}

TEST(PrivacyPageControllerTest, AFaultyFileStaysAndApplyGivesTheReason)
{
    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("config.json"));
    const QByteArray faulty = "{ \"Privacy\": ";
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(faulty), faulty.size());
    file.close();
    Config config(path);
    PrivacyPageController page(QStringLiteral("privacy"), config.settings);
    page.setEnabled(true);
    QString reason;
    bool ok = true;
    QObject::connect(&page, &PhosphorControl::StagingDomain::applyResult, &page,
                     [&](bool isApplied, const QString& error) {
                         ok = isApplied;
                         reason = error;
                     });
    page.apply();
    EXPECT_FALSE(ok);
    EXPECT_TRUE(reason.contains(QLatin1String("config.json"))) << qPrintable(reason);
    EXPECT_TRUE(page.isDirty());
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), faulty);
}

TEST(PrivacyPageControllerTest, ValidatesPcre2PatternsAndEnforces256PatternCap)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    Config config(dir.filePath(QStringLiteral("config.json")));
    PrivacyPageController ctrl(QStringLiteral("afterglow:privacy"), config.settings);

    // Invalid regex sets draftError with character offset and disables Add.
    ctrl.setDraftPattern(QStringLiteral("(?P<token>[a-z"));
    EXPECT_FALSE(ctrl.draftValid());
    EXPECT_FALSE(ctrl.draftError().isEmpty());
    EXPECT_TRUE(ctrl.draftError().contains(QStringLiteral("Invalid regular expression")));
    EXPECT_FALSE(ctrl.addPattern(ctrl.draftPattern()));
    EXPECT_EQ(ctrl.patternCount(), 0);

    // Valid regex clears error and succeeds.
    ctrl.setDraftPattern(QStringLiteral("PROJ-[0-9]{4}"));
    EXPECT_TRUE(ctrl.draftValid());
    EXPECT_TRUE(ctrl.draftError().isEmpty());
    EXPECT_TRUE(ctrl.addPattern(ctrl.draftPattern()));
    EXPECT_EQ(ctrl.patternCount(), 1);
    EXPECT_TRUE(ctrl.draftPattern().isEmpty());

    // Inline update rejects invalid regex and accepts valid regex.
    EXPECT_FALSE(ctrl.updatePattern(0, QStringLiteral("[unclosed")));
    EXPECT_FALSE(ctrl.patternError().isEmpty());
    EXPECT_EQ(ctrl.patterns().first(), QStringLiteral("PROJ-[0-9]{4}"));
    EXPECT_TRUE(ctrl.updatePattern(0, QStringLiteral("TICKET-[0-9]+")));
    EXPECT_TRUE(ctrl.patternError().isEmpty());
    EXPECT_EQ(ctrl.patterns().first(), QStringLiteral("TICKET-[0-9]+"));

    // Invalid maskChar falls back to bullet, and isValidMaskChar validates single scalars.
    EXPECT_TRUE(ctrl.isValidMaskChar(QStringLiteral("#")));
    EXPECT_FALSE(ctrl.isValidMaskChar(QString()));
    EXPECT_FALSE(ctrl.isValidMaskChar(QStringLiteral(" ")));
    EXPECT_FALSE(ctrl.isValidMaskChar(QStringLiteral("##")));
    ctrl.setMaskChar(QStringLiteral(" "));
    EXPECT_EQ(ctrl.maskChar(), QStringLiteral("\u2022"));
    ctrl.setMaskChar(QStringLiteral("##"));
    EXPECT_EQ(ctrl.maskChar(), QStringLiteral("\u2022"));
    ctrl.setMaskChar(QStringLiteral("#"));
    EXPECT_EQ(ctrl.maskChar(), QStringLiteral("#"));

    // Per-row edit errors do not clobber each other, and draftChanged does not fire spuriously.
    ASSERT_TRUE(ctrl.addPattern(QStringLiteral("SECOND-[0-9]+")));
    ctrl.setRowEditError(0, QStringLiteral("Row 0 error"));
    EXPECT_EQ(ctrl.patternError(), QStringLiteral("Row 0 error"));
    ctrl.setRowEditError(1, QString());
    EXPECT_EQ(ctrl.patternError(), QStringLiteral("Row 0 error"));
    ctrl.setRowEditError(0, QString());
    EXPECT_TRUE(ctrl.patternError().isEmpty());

    int draftSignals = 0;
    QObject::connect(&ctrl, &PrivacyPageController::draftChanged, &ctrl, [&]() {
        ++draftSignals;
    });
    ctrl.removePattern(1);
    EXPECT_EQ(draftSignals, 0);

    // Fill up to 256 patterns, then verify the 257th is rejected.
    for (int i = 1; i < 256; ++i) {
        ASSERT_TRUE(ctrl.addPattern(QStringLiteral("RULE_%1").arg(i)));
    }
    EXPECT_EQ(ctrl.patternCount(), 256);
    EXPECT_FALSE(ctrl.canAddPattern());
    EXPECT_FALSE(ctrl.addPattern(QStringLiteral("RULE_257")));
    EXPECT_EQ(ctrl.patternCount(), 256);

    // Removing one opens room again.
    ctrl.removePattern(0);
    EXPECT_EQ(ctrl.patternCount(), 255);
    EXPECT_TRUE(ctrl.canAddPattern());
    EXPECT_TRUE(ctrl.addPattern(QStringLiteral("RULE_257")));
    EXPECT_EQ(ctrl.patternCount(), 256);
}

TEST(PrivacyPageQmlTest, LoadsWithZeroWarningsAndBindsControls)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    Config config(dir.filePath(QStringLiteral("config.json")));
    PrivacyPageController ctrl(QStringLiteral("afterglow:privacy"), config.settings);
    PhosphorControl::ApplicationController app;

    QQmlEngine engine;
    QStringList warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, [&warnings](const QList<QQmlError>& list) {
        for (const QQmlError& e : list)
            warnings.append(e.toString());
    });

    QQmlComponent component(
        &engine, QUrl(QStringLiteral("qrc:/qt/qml/org/phosphor/afterglow/controlmodule/qml/PrivacyPage.qml")));
    ASSERT_EQ(component.status(), QQmlComponent::Ready) << qPrintable(component.errorString());

    QQuickWindow window;
    window.resize(900, 320);
    std::unique_ptr<QObject> obj(
        component.createWithInitialProperties({{QStringLiteral("controller"), QVariant::fromValue(&ctrl)},
                                               {QStringLiteral("settingsApp"), QVariant::fromValue(&app)}}));
    ASSERT_NE(obj, nullptr) << qPrintable(component.errorString());
    auto* item = qobject_cast<QQuickItem*>(obj.get());
    ASSERT_NE(item, nullptr);
    item->setParentItem(window.contentItem());
    item->setSize(QSizeF(900, 320));
    settle(item);

    auto* maskRow = item->findChild<QQuickItem*>(QStringLiteral("privacyMaskCharRow"));
    auto* modeSegmented = item->findChild<QQuickItem*>(QStringLiteral("privacyModeSegmented"));
    ASSERT_NE(maskRow, nullptr);
    ASSERT_NE(modeSegmented, nullptr);
    EXPECT_FALSE(maskRow->isEnabled());
    EXPECT_EQ(modeSegmented->property("value").toString(), QStringLiteral("block"));

    // Picking a segment imperatively must not sever the binding on resetField, discard or resetToDefaults.
    EXPECT_TRUE(QMetaObject::invokeMethod(modeSegmented, "_step", Q_ARG(int, 1)));
    QCoreApplication::processEvents();
    EXPECT_EQ(ctrl.mode(), QStringLiteral("blur"));
    EXPECT_EQ(modeSegmented->property("value").toString(), QStringLiteral("blur"));

    ctrl.resetField(QStringLiteral("mode"));
    QCoreApplication::processEvents();
    EXPECT_EQ(ctrl.mode(), QStringLiteral("block"));
    EXPECT_EQ(modeSegmented->property("value").toString(), QStringLiteral("block"));

    EXPECT_TRUE(QMetaObject::invokeMethod(modeSegmented, "_step", Q_ARG(int, -1)));
    QCoreApplication::processEvents();
    EXPECT_EQ(ctrl.mode(), QStringLiteral("mask"));
    EXPECT_EQ(modeSegmented->property("value").toString(), QStringLiteral("mask"));
    EXPECT_TRUE(maskRow->isEnabled());

    ctrl.discard();
    QCoreApplication::processEvents();
    EXPECT_EQ(ctrl.mode(), QStringLiteral("block"));
    EXPECT_EQ(modeSegmented->property("value").toString(), QStringLiteral("block"));
    EXPECT_FALSE(maskRow->isEnabled());

    ctrl.setMode(QStringLiteral("mask"));
    ctrl.apply();
    QCoreApplication::processEvents();
    EXPECT_TRUE(maskRow->isEnabled());
    auto* maskField = item->findChild<QQuickItem*>(QStringLiteral("privacyMaskCharField"));
    ASSERT_NE(maskField, nullptr);
    maskField->forceActiveFocus();
    QCoreApplication::processEvents();
    ASSERT_TRUE(maskField->hasActiveFocus());
    ctrl.setMaskChar(QStringLiteral("*"));
    maskField->setProperty("text", QStringLiteral("*"));
    EXPECT_TRUE(QMetaObject::invokeMethod(maskRow, "reset"));
    QCoreApplication::processEvents();
    EXPECT_TRUE(maskField->hasActiveFocus());
    EXPECT_EQ(ctrl.maskChar(), QStringLiteral("\u2022"));
    EXPECT_EQ(maskField->property("text").toString(), QStringLiteral("\u2022"));
    maskField->setProperty("text", QStringLiteral(" "));
    ASSERT_TRUE(maskField->hasActiveFocus());
    ctrl.discard();
    QCoreApplication::processEvents();
    EXPECT_TRUE(maskField->hasActiveFocus());
    EXPECT_EQ(maskField->property("text").toString(), QStringLiteral("\u2022"));
    maskField->setProperty("text", QStringLiteral(" "));
    ASSERT_TRUE(maskField->hasActiveFocus());
    ctrl.apply();
    QCoreApplication::processEvents();
    EXPECT_TRUE(maskField->hasActiveFocus());
    EXPECT_EQ(maskField->property("text").toString(), QStringLiteral("\u2022"));
    ctrl.resetToDefaults();
    ctrl.apply();
    QCoreApplication::processEvents();
    EXPECT_EQ(modeSegmented->property("value").toString(), QStringLiteral("block"));

    auto* errorMsg = item->findChild<QQuickItem*>(QStringLiteral("patternErrorMessage"));
    auto* addBtn = item->findChild<QQuickItem*>(QStringLiteral("addPatternButton"));
    ASSERT_NE(errorMsg, nullptr);
    ASSERT_NE(addBtn, nullptr);
    EXPECT_FALSE(errorMsg->isVisible());
    EXPECT_FALSE(addBtn->isEnabled());

    ctrl.setDraftPattern(QStringLiteral("(?P<bad>[0-9"));
    EXPECT_TRUE(errorMsg->isVisible());
    EXPECT_FALSE(addBtn->isEnabled());

    ctrl.setDraftPattern(QStringLiteral("ACME-[0-9]{4}"));
    EXPECT_FALSE(errorMsg->isVisible());
    EXPECT_TRUE(addBtn->isEnabled());

    // Inline row edit error clears cleanly on discard and apply.
    ASSERT_TRUE(ctrl.addPattern(QStringLiteral("ACME-[0-9]{4}")));
    ctrl.apply();
    QCoreApplication::processEvents();
    auto* editField = findQuickItem(item, QLatin1String("patternEditField"));
    ASSERT_NE(editField, nullptr);
    editField->setProperty("text", QStringLiteral("[broken"));
    ctrl.setRowEditError(0, ctrl.validatePattern(QStringLiteral("[broken")));
    EXPECT_TRUE(errorMsg->isVisible());
    ctrl.discard();
    QCoreApplication::processEvents();
    EXPECT_EQ(editField->property("text").toString(), QStringLiteral("ACME-[0-9]{4}"));
    EXPECT_FALSE(errorMsg->isVisible());

    editField->setProperty("text", QStringLiteral("[broken"));
    ctrl.setRowEditError(0, ctrl.validatePattern(QStringLiteral("[broken")));
    ctrl.apply();
    QCoreApplication::processEvents();
    EXPECT_EQ(editField->property("text").toString(), QStringLiteral("ACME-[0-9]{4}"));
    EXPECT_FALSE(errorMsg->isVisible());

    // Deep-link anchor reveal scrolls into view when viewport is shorter than content.
    settle(item);
    EXPECT_TRUE(QMetaObject::invokeMethod(item, "revealAnchor", Q_ARG(QString, QStringLiteral("patterns"))));
    settle(item);
    EXPECT_GT(item->property("contentY").toReal(), 0.0);
    EXPECT_TRUE(QMetaObject::invokeMethod(item, "revealAnchor", Q_ARG(QString, QStringLiteral("mode"))));
    settle(item);

    EXPECT_TRUE(warnings.isEmpty()) << qPrintable(warnings.join(QLatin1Char('\n')));
}

} // namespace
} // namespace Afterglow::ControlModule

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QSG_RHI_BACKEND", "software");
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        QQuickStyle::setStyle(QStringLiteral("Phosphor.Style"));
    }
    QGuiApplication app(argc, argv);
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
