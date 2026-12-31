// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowpages.h"

#include "afterglowsettings.h"

#include "config/NotificationFilter.h"
#include "config/SettingRules.h"
#include "config/ThemeFiles.h"
#include "scripting/PackageCatalog.h"
#include "scripting/PackageDirs.h"
#include "scripting/ScriptPermissions.h"

#include <PhosphorConfig/Schema.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QSet>
#include <QStyleHints>

#include <fontconfig/fontconfig.h>

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <utility>

namespace Afterglow::ControlModule {

using PhosphorControl::ConfigEntry;
using PhosphorControl::ConfigKey;

namespace {

const QString kColors = QStringLiteral("Colors");
const QString kPalette = QStringLiteral("palette");
const QString kTheme = QStringLiteral("theme");
const QString kScripts = QStringLiteral("Scripts");
const QString kEnabled = QStringLiteral("enabled");
const QString kPackages = QStringLiteral("packages");
const QString kShaders = QStringLiteral("Shaders");
const QString kParams = QStringLiteral("params");

/// The name of the theme file @p name in words: "Phosphor Dark" for phosphor-dark. A name with a space or a capital
/// letter is in words already.
[[nodiscard]] QString themeTitle(const QString& name)
{
    if (name.contains(QLatin1Char(' ')) || name != name.toLower()) {
        return name;
    }
    QStringList words = name.split(QLatin1Char('-'), Qt::SkipEmptyParts);
    for (QString& word : words) {
        word[0] = word.at(0).toUpper();
    }
    return words.isEmpty() ? name : words.join(QLatin1Char(' '));
}

/// Settings of one group that are together in a section
struct Rows
{
    const char* group;
    std::initializer_list<const char*> keys;
};

struct Section
{
    const char* name;
    std::initializer_list<Rows> rows;
};

[[nodiscard]] PageData page(const char* id, std::initializer_list<Section> sections)
{
    PageData page{QString::fromLatin1(id), {}};
    for (const Section& section : sections) {
        for (const Rows& rows : section.rows) {
            const QString group = QString::fromLatin1(rows.group);
            for (const char* const name : rows.keys) {
                const QString key = QString::fromLatin1(name);
                page.entries.append({anchorOf(group, key), group, key, QString::fromLatin1(section.name)});
            }
        }
    }
    return page;
}

[[nodiscard]] QList<PageData> makePages()
{
    return {
        page("font",
             {{"text", {{"Font", {"family", "size", "weight", "boldWeight", "features"}}}},
              {"otherStyles",
               {{"Font", {"boldFamily", "italicFamily", "boldItalicFamily", "symbolMap", "fallbackFamilies"}}}},
              {"shape", {{"Font", {"cellHeight", "cellWidth", "width", "italicSlant"}}}},
              {"drawing", {{"Font", {"antialiasing", "hinting", "gamma", "sizeStep"}}}}}),
        page("colors",
             {{"theme",
               {{"Colors", {"theme"}}, {"Window", {"colorScheme"}}, {"Colors", {"minimumContrast", "boldIsBright"}}}},
              {"ownColors",
               {{"Colors",
                 {"foreground", "background", "cursor", "cursorText", "selectionForeground", "selectionBackground",
                  "palette", "searchMatch", "searchCurrentMatch", "searchMatchText"}}}}}),
        page("window",
             {{"window", {{"Window", {"backgroundOpacity", "blur", "decorations", "padding", "balancePadding"}}}},
              {"tabs", {{"Window", {"tabBar", "tabBarHeight"}}}},
              {"panes",
               {{"Window", {"paneTitles", "focusFrameWidth"}},
                {"Colors", {"focusFrame", "divider", "unfocusedDim"}},
                {"Window", {"popupCorners"}},
                {"Colors", {"popupBorder", "popupDim"}}}},
              {"scrollbar", {{"Window", {"scrollbar", "scrollbarWidth", "scrollbarHideDelay"}}}},
              {"newWindows",
               {{"Window",
                 {"startMode", "initialColumns", "initialRows", "workingDirectory", "profile", "restoreAfterLogout",
                  "restoreScrollback"}}}}}),
        page("behavior",
             {{"shell",
               {{"Terminal",
                 {"shell", "scrollback", "shellIntegration", "sshIntegration", "sshTerminfo", "term", "pager"}}}},
              {"cursorAndText",
               {{"Terminal",
                 {"cursorShape", "cursorBlink", "cursorBlinkInterval", "textBlinkInterval", "bidi", "ambiguousWide"}}}},
              {"scrollCopyClose",
               {{"Terminal",
                 {"scrollOnInput", "scrollOnOutput", "copyOnSelect", "confirmClose", "confirmUnsafePaste",
                  "silenceSeconds"}}}},
              {"bell",
               {{"Terminal", {"bell", "bellSound"}},
                {"Colors", {"visualBell", "visualBellIntensity"}},
                {"Terminal", {"bellSoundInterval"}}}},
              {"environment", {{"Terminal", {"env"}}}}}),
        page("mouse",
             {{"mouse",
               {{"Mouse",
                 {"rightClick", "middleClick", "clickMovesCursor", "dragSelection", "commandOutputClick",
                  "commandOutputModifier"}},
                {"Terminal", {"hideMouseWhileTyping", "wordSeparators"}}}},
              {"scroll", {{"Terminal", {"scrollLines"}}, {"Mouse", {"touchScrollMultiplier", "momentumScroll"}}}},
              {"links",
               {{"Links",
                 {"detectUrls", "detectPaths", "modifier", "openWith", "openFilesWith", "searchUrl", "schemes"}},
                {"Hints", {"alphabet", "patterns"}}}}}),
        page("permissions",
             {{"programs",
               {{"Terminal",
                 {"clipboardRead", "clipboardWrite", "downloads", "downloadDirectory", "uploads", "sshRemoteCommands",
                  "allowScreenReadback"}}}},
              {"images", {{"Media", {"enabled", "sshForward"}}, {"Terminal", {"graphicsFileTransfer"}}}},
              {"notifications", {{"Notifications", {"enabled", "filters"}}}},
              {"control", {{"Control", {"enabled", "allowReadText", "allowRemoteReadText", "allowAdopt"}}}},
              {"scripts", {{"Scripts", {"enabled", "allowReadText", "allowAgentSessions"}}}},
              {"packages", {{"Scripts", {"packages", "config", "packageIndexes"}}}}}),
        page("effects",
             {{"shaders",
               {{"Shaders", {"background", "text", "cursor", "pane", "window", "params"}}, {"Audio", {"enabled"}}}},
              {"transitions", {{"Shaders", {"tabTransition", "paneEffects", "overview", "overlayTransition"}}}},
              {"motion", {{"Animation", {"cursor", "scroll", "splits"}}}},
              {"curves",
               {{"Animation",
                 {"cursorCurve", "scrollCurve", "splitCurve", "tabCurve", "overviewCurve", "overlayCurve",
                  "bellCurve"}}}},
              {"durations", {{"Animation", {"overlayDuration", "paneEffectDuration", "contextDuration"}}}}}),
        page("sessions",
             {{"sessions", {{"Mux", {"onClose", "sessionInTitle"}}}},
              {"agentBadge", {{"Mux", {"agentLabel", "agentColor"}}}}}),
        page("quick-terminal",
             {{"quickTerminal",
               {{"QuickTerminal",
                 {"shortcut", "position", "height", "screen", "profile", "animate", "curve", "duration"}}}}}),
        page("shortcuts", {{"shortcuts", {{"Keybinds", {"leader", "bindings"}}}}}),
    };
}

/// The color @p color, "#rrggbb", as the file gets it. The file does not keep a value that is the same as the default,
/// so the default color has a longer spelling there, "#rrrrggggbbbb".
[[nodiscard]] QString ownColor(const QString& color, const QString& standard)
{
    if (SettingRules::hexColor(color) != SettingRules::hexColor(standard)) {
        return color;
    }
    QString longer = QStringLiteral("#");
    for (const qsizetype channel : {1, 3, 5}) {
        longer += color.mid(channel, 2).repeated(2);
    }
    return longer;
}

} // namespace

bool isKeptOnReset(const ConfigKey& setting)
{
    static const QStringList Kept{QStringLiteral("packages"), QStringLiteral("config"),
                                  QStringLiteral("packageIndexes")};
    return setting.first == QLatin1String("Scripts") && Kept.contains(setting.second);
}

QString anchorOf(const QString& group, const QString& key)
{
    QString anchor = group + key;
    anchor[0] = anchor.at(0).toLower();
    anchor[group.size()] = anchor.at(group.size()).toUpper();
    return anchor;
}

const QList<PageData>& afterglowPages()
{
    static const QList<PageData> Pages = makePages();
    return Pages;
}

QList<ConfigEntry> shownEntries(const PageData& page, const QStringList& modules)
{
    // The settings that have no row on their page yet.
    QStringList hidden{QStringLiteral("scriptsConfig"), QStringLiteral("quickTerminalShortcut"),
                       QStringLiteral("quickTerminalCurve"), QStringLiteral("quickTerminalDuration"),
                       // The page Shaders of the settings app turns the sound of all effects on or off.
                       QStringLiteral("audioEnabled"), QStringLiteral("animationCursorCurve"),
                       QStringLiteral("animationScrollCurve"), QStringLiteral("animationSplitCurve"),
                       QStringLiteral("animationTabCurve"), QStringLiteral("animationOverviewCurve"),
                       QStringLiteral("animationOverlayCurve"), QStringLiteral("animationBellCurve"),
                       QStringLiteral("animationOverlayDuration")};
    if (!modules.contains(QLatin1String("plasmazones"))) {
        hidden.append(QStringLiteral("terminalHideMouseWhileTyping"));
    }
    QList<ConfigEntry> entries = page.entries;
    entries.removeIf([&hidden](const ConfigEntry& entry) {
        return hidden.contains(entry.anchor);
    });
    return entries;
}

AfterglowPageController::AfterglowPageController(const QString& id, AfterglowSettings& settings,
                                                 const QList<ConfigEntry>& entries, QObject* parent)
    : ConfigPageController(id, settings, entries, parent)
    , m_settings(settings)
    , m_customized(readCustomized())
    , m_theme(theme())
    , m_themeHasColors(readThemeHasColors())
    , m_profiles(readProfiles())
{
    // A reset can change this and not the value, so changed() does not tell it.
    connect(&settings, &AfterglowSettings::valueChanged, this, [this] {
        if (const QStringList now = readCustomized(); now != m_customized) {
            m_customized = now;
            Q_EMIT customizedChanged();
        }
        if (const QString now = theme(); now != m_theme) {
            m_theme = now;
            updateTheme();
        }
    });
    if (auto* const app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
                &AfterglowPageController::updateTheme);
        // The user can add or remove the file of a theme or of a profile in a different window.
        connect(app, &QGuiApplication::applicationStateChanged, this, [this] {
            updateTheme();
            if (const QStringList now = readProfiles(); now != m_profiles) {
                m_profiles = now;
                Q_EMIT profilesChanged();
            }
        });
    }
}

AfterglowSettings& AfterglowPageController::settings() const
{
    return m_settings;
}

QStringList AfterglowPageController::customized() const
{
    return m_customized;
}

QStringList AfterglowPageController::readCustomized() const
{
    QStringList customized;
    const PhosphorControl::ConfigKeyList pageKeys = keys();
    const QStringList pageAnchors = anchors();
    for (qsizetype i = 0; i < pageKeys.size(); ++i) {
        const auto& [group, key] = pageKeys.at(i);
        if (m_settings.isCustomized(group, key)) {
            customized.append(pageAnchors.at(i));
        }
    }
    return customized;
}

QString AfterglowPageController::theme() const
{
    return m_settings.value(kColors, kTheme).toString().trimmed();
}

void AfterglowPageController::updateTheme()
{
    if (const bool now = readThemeHasColors(); now != m_themeHasColors) {
        m_themeHasColors = now;
        Q_EMIT themeHasColorsChanged();
    }
}

bool AfterglowPageController::themeHasColors() const
{
    return m_themeHasColors;
}

bool AfterglowPageController::readThemeHasColors() const
{
    const bool dark = !qobject_cast<QGuiApplication*>(QCoreApplication::instance())
        || QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light;
    const QString name = Themes::pick(m_theme, dark);
    // The colors of the desktop need no file. The palette of plasma:NAME does, but most of its colors do not.
    if (Themes::isPlasma(name)) {
        return true;
    }
    const QString directory = PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME));
    return !Themes::locate(name, Themes::searchDirs(directory), directory).isEmpty();
}

void AfterglowPageController::resetToDefaults()
{
    PhosphorControl::ConfigKeyList settings = keys();
    settings.removeIf(isKeptOnReset);
    m_settings.reset(settings);
}

void AfterglowPageController::apply()
{
    const auto saved = m_settings.save();
    Q_EMIT applyResult(saved.has_value(), saved ? QString() : saved.error());
}

QString FontPageController::characterRanges(const QString& text) const
{
    QStringList parts;
    for (const auto& [first, last] : SettingRules::codepointRanges(text).value_or({})) {
        parts.append(QStringLiteral("%1-%2").arg(uint(first), 0, 16).arg(uint(last), 0, 16));
    }
    return parts.join(QLatin1Char(','));
}

QVariantMap FontPageController::fontFeature(const QString& code) const
{
    const auto feature = SettingRules::fontFeature(code);
    return feature ? QVariantMap{{QStringLiteral("name"), feature->name},
                                 {QStringLiteral("isOn"), feature->isOn},
                                 {QStringLiteral("isForAllText"), feature->isForAllText}}
                   : QVariantMap();
}

QStringList FontPageController::drawableFonts(bool isForText) const
{
    const std::unique_ptr<FcConfig, decltype(&FcConfigDestroy)> config(FcConfigReference(nullptr), &FcConfigDestroy);
    // The terminal has only these. The settings app adds fonts of its own, which are in a different set.
    FcFontSet* installed = config ? FcConfigGetFonts(config.get(), FcSetSystem) : nullptr;
    if (!installed) {
        return {};
    }
    const std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)> wanted(FcPatternCreate(), &FcPatternDestroy);
    FcPatternAddBool(wanted.get(), FC_SCALABLE, FcTrue);
    if (isForText) {
        const std::unique_ptr<FcCharSet, decltype(&FcCharSetDestroy)> letters(FcCharSetCreate(), &FcCharSetDestroy);
        for (char letter = 'A'; letter <= 'Z'; ++letter) {
            FcCharSetAddChar(letters.get(), FcChar32(letter));
            FcCharSetAddChar(letters.get(), FcChar32(letter - 'A' + 'a'));
        }
        FcPatternAddCharSet(wanted.get(), FC_CHARSET, letters.get());
    }
    const std::unique_ptr<FcObjectSet, decltype(&FcObjectSetDestroy)> names(FcObjectSetBuild(FC_FAMILY, nullptr),
                                                                            &FcObjectSetDestroy);
    const std::unique_ptr<FcFontSet, decltype(&FcFontSetDestroy)> fonts(
        FcFontSetList(config.get(), &installed, 1, wanted.get(), names.get()), &FcFontSetDestroy);
    QStringList families;
    for (int i = 0; fonts && i < fonts->nfont; ++i) {
        FcChar8* family = nullptr;
        // A font can have its name in more than one language.
        for (int n = 0; FcPatternGetString(fonts->fonts[i], FC_FAMILY, n, &family) == FcResultMatch; ++n) {
            families.append(QString::fromUtf8(reinterpret_cast<const char*>(family)));
        }
    }
    return families;
}

void AfterglowPageController::setColor(const QString& anchor, const QString& color)
{
    const qsizetype index = anchors().indexOf(anchor);
    if (index < 0) {
        return;
    }
    const auto [group, key] = keys().at(index);
    settings().setValue(group, key, ownColor(color, settings().keyDef(group, key)->defaultValue.toString()));
}

QStringList ColorsPageController::palette() const
{
    QStringList colors = settings().keyDef(kColors, kPalette)->defaultValue.toStringList();
    const QVariantList own = settings().value(kColors, kPalette).toList();
    for (qsizetype i = 0; i < std::min(colors.size(), own.size()); ++i) {
        if (const QString color = hexColor(own.at(i).toString()); !color.isEmpty()) {
            colors[i] = color;
        }
    }
    return colors;
}

void ColorsPageController::setPaletteColor(int index, const QString& color)
{
    const QStringList used = palette();
    if (index < 0 || index >= used.size()) {
        return;
    }
    QVariantList own = settings().value(kColors, kPalette).toList();
    for (qsizetype i = own.size(); i <= index; ++i) {
        own.append(used.at(i));
    }
    const QStringList standard = settings().keyDef(kColors, kPalette)->defaultValue.toStringList();
    own[index] = ownColor(color, standard.at(index));
    settings().setValue(kColors, kPalette, own);
}

QVariantList ColorsPageController::themes() const
{
    const auto option = [](const QString& value, const QString& text) {
        return QVariantMap{{QStringLiteral("value"), value}, {QStringLiteral("text"), text}};
    };
    QVariantList themes{option(QString(), tr("Follow desktop"))};
    QSet<QString> titles;
    const QStringList names = Themes::available(Themes::searchDirs());
    for (const QString& name : names) {
        const QString title = themeTitle(name);
        // Another terminal can have a theme with the same words, and then the name of its file tells them apart.
        themes.append(option(name, titles.contains(title) ? name : title));
        titles.insert(title);
    }
    return themes;
}

bool BehaviorPageController::isShellIntegrationOff(const QString& text) const
{
    return SettingRules::isShellIntegrationOff(text);
}

bool BehaviorPageController::isVariableName(const QString& name) const
{
    return SettingRules::isVariableName(name);
}

bool BehaviorPageController::isOwnVariable(const QString& name) const
{
    return !SettingRules::ownedVariable(name).isEmpty();
}

QString MousePageController::commandText(const QStringList& command) const
{
    QStringList words;
    for (QString word : command) {
        const bool isPlain = !word.isEmpty() && std::ranges::none_of(word, [](QChar c) {
            return c.isSpace() || c == QLatin1Char('"');
        });
        // Three quotes are one quote of the word, as in QProcess::splitCommand.
        words.append(isPlain ? word
                             : QLatin1Char('"') + word.replace(QLatin1Char('"'), QLatin1String("\"\"\""))
                             + QLatin1Char('"'));
    }
    return words.join(QLatin1Char(' '));
}

QStringList MousePageController::commandWords(const QString& text) const
{
    // As QProcess::splitCommand, which leaves out a word without letters: emacsclient -a "" {file}.
    QStringList words;
    std::optional<QString> word;
    bool isQuoted = false;
    for (qsizetype i = 0; i < text.size();) {
        qsizetype quotes = 0;
        while (i + quotes < text.size() && text.at(i + quotes) == QLatin1Char('"')) {
            ++quotes;
        }
        if (quotes > 0) {
            word = word.value_or(QString()) + QString(quotes / 3, QLatin1Char('"'));
            isQuoted = isQuoted != (quotes % 3 == 1);
            i += quotes;
            continue;
        }
        if (isQuoted || !text.at(i).isSpace()) {
            word = word.value_or(QString()) + text.at(i);
        } else if (word) {
            words.append(*std::exchange(word, std::nullopt));
        }
        ++i;
    }
    if (word) {
        words.append(*word);
    }
    return words;
}

QString MousePageController::linkType(const QString& text) const
{
    return SettingRules::linkType(text);
}

QString MousePageController::patternMistake(const QString& pattern) const
{
    return SettingRules::patternMistake(pattern);
}

int MousePageController::maxHintPatterns()
{
    return int(SettingRules::MaxPatterns);
}

int MousePageController::maxCommandWords()
{
    return int(SettingRules::MaxCommandArguments);
}

/// The script packages of this computer, with the states and the approvals of @p settings
[[nodiscard]] static QList<PackageEntry> packageEntries(const AfterglowSettings& settings)
{
    QHash<QString, bool> states;
    QHash<QString, QStringList> approved;
    const QVariantMap entries = settings.value(kScripts, kPackages).toMap();
    for (const auto& [id, entry] : entries.asKeyValueRange()) {
        const SettingRules::PackageEntryRule rule = SettingRules::packageEntryRule(entry.toMap());
        if (rule.enabled) {
            states.insert(id, *rule.enabled);
        }
        if (rule.approved) {
            approved.insert(id, *rule.approved);
        }
    }
    const PackageDirs dirs = packageDirs(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME));
    return scanPackages(dirs.scripts, dirs.library, dirs.folders.links, states, approved, packageProfile(dirs.folders));
}

PermissionsPageController::PermissionsPageController(const QString& id, AfterglowSettings& settings,
                                                     const QList<ConfigEntry>& entries, QObject* parent)
    : AfterglowPageController(id, settings, entries, parent)
{
    if (auto* const app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        // The user can add or remove a package in a terminal.
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive) {
                updatePackages();
            }
        });
    }
    connect(&settings, &AfterglowSettings::valueChanged, this, [this](const QString& group, const QString& key) {
        if (group == kScripts && key == kPackages) {
            updatePackages();
        }
    });
}

void PermissionsPageController::updatePackages()
{
    // Nothing shows the list yet.
    if (!m_packages) {
        return;
    }
    if (const QVariantList now = readPackages(); now != *m_packages) {
        m_packages = now;
        Q_EMIT packagesChanged();
    }
}

QVariantList PermissionsPageController::packages()
{
    if (!m_packages) {
        m_packages = readPackages();
    }
    return *m_packages;
}

QVariantList PermissionsPageController::readPackages() const
{
    QList<PackageEntry> found = packageEntries(settings());
    found.removeIf([](const PackageEntry& entry) {
        return !entry.error.isEmpty();
    });
    QHash<QString, int> names;
    for (const PackageEntry& entry : std::as_const(found)) {
        ++names[entry.package.name];
    }
    const QVariantMap entries = settings().value(kScripts, kPackages).toMap();
    QVariantList packages;
    for (const PackageEntry& entry : std::as_const(found)) {
        const QStringList approved =
            SettingRules::packageEntryRule(entries.value(entry.id).toMap()).approved.value_or(QStringList());
        const QStringList missing = unapprovedPermissions(entry.package, approved);
        const bool isUpdate = !approved.isEmpty();
        QVariantList permissions;
        for (const QString& name : packagePermissionNames()) {
            if (entry.package.permissions.contains(name)) {
                permissions.append(QVariantMap{{QStringLiteral("name"), name},
                                               {QStringLiteral("text"), permissionSummary(name)},
                                               {QStringLiteral("reason"), entry.package.permissions.value(name)},
                                               {QStringLiteral("isNew"), isUpdate && missing.contains(name)}});
            }
        }
        // Two packages can have one name, and then the ID tells them apart.
        const QString& name = entry.package.name;
        packages.append(
            QVariantMap{{QStringLiteral("id"), entry.id},
                        {QStringLiteral("name"),
                         name.isEmpty()              ? entry.id
                             : names.value(name) > 1 ? QStringLiteral("%1 (%2)").arg(name, entry.id)
                                                     : name},
                        {QStringLiteral("on"), entry.on},
                        {QStringLiteral("permissions"), permissions},
                        {QStringLiteral("warnings"), permissionWarnings(entry.package.permissions.keys())}});
    }
    return packages;
}

void PermissionsPageController::setPackage(const QString& id, bool on, const QStringList& approved)
{
    QVariantMap entries = settings().value(kScripts, kPackages).toMap();
    QVariantMap entry = entries.value(id).toMap();
    entry.insert(kEnabled, on);
    if (!approved.isEmpty()) {
        entry.insert(QStringLiteral("permissions"), QVariantList(approved.cbegin(), approved.cend()));
    }
    entries.insert(id, entry);
    settings().setValue(kScripts, kPackages, entries);
}

QString PermissionsPageController::notificationRuleMistake(const QString& text) const
{
    QString mistake;
    if (NotificationFilter::parse(text, &mistake)) {
        return {};
    }
    mistake[0] = mistake.at(0).toUpper();
    return mistake;
}

bool PermissionsPageController::isSourceName(const QString& text) const
{
    return SettingRules::isPackageIndexName(text);
}

bool PermissionsPageController::isSourceAddress(const QString& text) const
{
    return SettingRules::isPackageIndexAddress(text);
}

EffectsPageController::EffectsPageController(const QString& id, AfterglowSettings& settings,
                                             const QList<ConfigEntry>& entries, QObject* parent)
    : AfterglowPageController(id, settings, entries, parent)
{
    if (auto* const app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        // The user can add or remove a pack in a different window.
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive) {
                updateEffects();
            }
        });
    }
    connect(&settings, &AfterglowSettings::valueChanged, this, [this](const QString& group, const QString& key) {
        if (group == kScripts && (key == kEnabled || key == kPackages)) {
            updateEffects();
        }
    });
}

void EffectsPageController::updateEffects()
{
    // Nothing shows the list yet.
    if (!m_effects) {
        return;
    }
    if (const QVariantList now = readEffects(); now != *m_effects) {
        m_effects = now;
        Q_EMIT effectsChanged();
    }
}

QVariantList EffectsPageController::effects()
{
    // The settings app makes every page at its start. So the packages are read only when the page shows.
    if (!m_effects) {
        m_effects = readEffects();
    }
    return *m_effects;
}

/// The shader directories of the script packages that are on, by package ID.
static QMap<QString, QString> packageShaders(const AfterglowSettings& settings)
{
    if (!settings.value(kScripts, kEnabled).toBool()) {
        return {};
    }
    QMap<QString, QString> shaders;
    for (const PackageEntry& entry : packageEntries(settings)) {
        if (entry.on && !entry.package.shaderDirectory.isEmpty()) {
            shaders.insert(entry.id, entry.package.shaderDirectory);
        }
    }
    return shaders;
}

QList<Packs::Pack> EffectsPageController::readPacks() const
{
    return Packs::available(
        Packs::searchDirs(PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME))),
        packageShaders(settings()));
}

/// The name that the page shows for each of @p packs, by its reference. Two packs can have one name, and then the name
/// of its folder tells them apart.
[[nodiscard]] static QHash<QString, QString> shownNames(const QList<Packs::Pack>& packs)
{
    QHash<QString, QString> shown;
    QSet<QString> names;
    for (const Packs::Pack& pack : packs) {
        shown.insert(pack.ref, names.contains(pack.name) ? pack.ref : pack.name);
        names.insert(pack.name);
    }
    return shown;
}

QVariantList EffectsPageController::readEffects() const
{
    const QList<Packs::Pack> packs = readPacks();
    const QHash<QString, QString> names = shownNames(packs);
    QVariantList effects;
    for (const Packs::Pack& pack : packs) {
        effects.append(QVariantMap{{QStringLiteral("value"), pack.ref},
                                   {QStringLiteral("text"), names.value(pack.ref)},
                                   {QStringLiteral("places"), pack.places}});
    }
    return effects;
}

/// A row of effectParameters() for @p parameter, with the value @p own of the file. Nothing for one without a control.
[[nodiscard]] static std::optional<QVariantMap> parameterRow(const Packs::Parameter& parameter, const QVariant& own)
{
    const bool isWhole = parameter.type == QLatin1String("int");
    const bool isNumber = isWhole || parameter.type == QLatin1String("float");
    if (parameter.slot < 0
        || (!isNumber && parameter.type != QLatin1String("bool") && parameter.type != QLatin1String("color"))) {
        return std::nullopt;
    }
    const auto isInRange = [&](const QVariant& value) {
        return !isNumber
            || ((!parameter.minValue.isValid() || value.toDouble() >= parameter.minValue.toDouble())
                && (!parameter.maxValue.isValid() || value.toDouble() <= parameter.maxValue.toDouble()));
    };
    // The terminal uses the default for a value that the pack does not take.
    const bool isTaken = own.isValid() && Packs::valueTypeProblem(parameter, own).isEmpty() && isInRange(own);
    const QVariant value = isTaken ? own : parameter.defaultValue;
    QVariantMap row{{QStringLiteral("id"), parameter.id},
                    {QStringLiteral("text"), parameter.name.isEmpty() ? parameter.id : parameter.name},
                    {QStringLiteral("type"), parameter.type},
                    {QStringLiteral("unit"), parameter.unit},
                    {QStringLiteral("options"), parameter.options},
                    {QStringLiteral("standard"), parameter.defaultValue},
                    {QStringLiteral("value"), value},
                    {QStringLiteral("isSet"), own.isValid()}};
    if (isNumber) {
        // A pack can leave its limits out.
        const double standard = parameter.defaultValue.toDouble();
        // The names of the values count from the lower limit, or from 0 without one.
        const double from = parameter.minValue.isValid() ? parameter.minValue.toDouble()
            : parameter.options.isEmpty()                ? std::min({0.0, standard, value.toDouble()})
                                                         : 0.0;
        const double to = parameter.maxValue.isValid() ? parameter.maxValue.toDouble()
                                                       : std::max({isWhole ? 100.0 : 1.0, standard, value.toDouble()});
        const double range = to - from;
        row.insert(QStringLiteral("from"), from);
        row.insert(QStringLiteral("to"), to);
        row.insert(QStringLiteral("decimals"),
                   range >= 20 || parameter.unit == QLatin1String("px") ? 1
                       : range >= 0.5                                   ? 2
                                                                        : 3);
    }
    return row;
}

QVariantList EffectsPageController::effectParameters() const
{
    const QList<Packs::Pack> packs = readPacks();
    const QVariantMap params = settings().value(kShaders, kParams).toMap();
    // The references of the page, each with its places.
    QStringList refs;
    QHash<QString, QStringList> places;
    for (const char* const key : {"pane", "text", "background", "cursor", "window", "tabTransition", "paneEffects",
                                  "overview", "overlayTransition"}) {
        const QString place = QString::fromLatin1(key);
        const QStringList used = settings().value(kShaders, place).toStringList();
        for (const QString& text : used) {
            const QString ref = text.trimmed();
            if (!refs.contains(ref)) {
                refs.append(ref);
            }
            if (!places[ref].contains(place)) {
                places[ref].append(place);
            }
        }
    }
    const Packs::PackNames names = Packs::namesOf(packs);
    const QHash<QString, QString> texts = shownNames(packs);
    QVariantList effects;
    for (const QString& ref : std::as_const(refs)) {
        const auto index = names.find(ref);
        if (!index) {
            continue;
        }
        const Packs::Pack* const pack = &packs.at(*index);
        const QVariantMap own = params.value(ref).toMap();
        QVariantList rows;
        for (const Packs::Parameter& parameter : pack->parameters) {
            if (auto row = parameterRow(parameter, own.value(parameter.id))) {
                row->insert(QStringLiteral("ref"), ref);
                row->insert(QStringLiteral("effect"), texts.value(pack->ref));
                rows.append(*row);
            }
        }
        if (!rows.isEmpty()) {
            effects.append(QVariantMap{{QStringLiteral("ref"), ref},
                                       {QStringLiteral("name"), texts.value(pack->ref)},
                                       {QStringLiteral("places"), places.value(ref)},
                                       {QStringLiteral("rows"), rows}});
        }
    }
    return effects;
}

void EffectsPageController::setEffectParameters(const QVariantList& changes)
{
    const QVariantMap before = settings().value(kShaders, kParams).toMap();
    QVariantMap params = before;
    for (const QVariant& entry : changes) {
        const QVariantMap change = entry.toMap();
        const QString ref = change.value(QStringLiteral("ref")).toString();
        const QString id = change.value(QStringLiteral("id")).toString();
        QVariantMap own = params.value(ref).toMap();
        if (const QVariant value = change.value(QStringLiteral("value")); value.isValid()) {
            own.insert(id, value);
        } else if (!own.remove(id)) {
            continue;
        }
        if (own.isEmpty()) {
            params.remove(ref);
        } else {
            params.insert(ref, own);
        }
    }
    // A write would also replace a wrong value in the file.
    if (params != before) {
        settings().setValue(kShaders, kParams, params);
    }
}

bool AfterglowPageController::takes(const QString& anchor, const QVariant& value) const
{
    const qsizetype index = anchors().indexOf(anchor);
    return index >= 0 && m_settings.takes(keys().at(index).first, keys().at(index).second, value);
}

QStringList AfterglowPageController::profiles() const
{
    return m_profiles;
}

QStringList AfterglowPageController::readProfiles()
{
    return SettingRules::profileNames(profilesFolder());
}

QString AfterglowPageController::profilesFolder()
{
    return PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME)) + QStringLiteral("/profiles");
}

bool AfterglowPageController::openProfiles() const
{
    return QDir().mkpath(profilesFolder()) && QDesktopServices::openUrl(QUrl::fromLocalFile(profilesFolder()));
}

QString AfterglowPageController::localPath(const QUrl& url) const
{
    return url.isLocalFile() ? QDir::cleanPath(url.toLocalFile()) : QString();
}

QUrl AfterglowPageController::folderUrl(const QString& path) const
{
    const QString folder = path.startsWith(QLatin1String("~/")) ? QDir::homePath() + path.mid(1) : path;
    return QUrl::fromLocalFile(QDir::isAbsolutePath(folder) && QDir(folder).exists() ? QDir::cleanPath(folder)
                                                                                     : QDir::homePath());
}

QString AfterglowPageController::hexColor(const QString& text) const
{
    return SettingRules::hexColor(text.trimmed());
}

} // namespace Afterglow::ControlModule
