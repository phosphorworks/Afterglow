// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowpages.h"

#include "afterglowsettings.h"

#include "config/SettingRules.h"

#include <PhosphorConfig/Schema.h>

#include <fontconfig/fontconfig.h>

#include <initializer_list>
#include <memory>

namespace Afterglow::ControlModule {

using PhosphorControl::ConfigEntry;
using PhosphorControl::ConfigKey;

namespace {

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
              {"tabs", {{"Window", {"tabBar", "tabBarHeight", "scrollbar", "scrollbarWidth", "scrollbarHideDelay"}}}},
              {"panes",
               {{"Window", {"paneTitles", "focusFrameWidth"}},
                {"Colors", {"focusFrame", "divider", "unfocusedDim"}},
                {"Window", {"popupCorners"}},
                {"Colors", {"popupBorder", "popupDim"}}}},
              {"newWindows",
               {{"Window",
                 {"startMode", "initialColumns", "initialRows", "workingDirectory", "profile", "restoreAfterLogout",
                  "restoreScrollback"}}}}}),
        page("behavior",
             {{"shell", {{"Terminal", {"shell", "shellIntegration", "sshIntegration", "sshTerminfo", "env", "term"}}}},
              {"scrolling", {{"Terminal", {"scrollback", "scrollOnInput", "scrollOnOutput", "pager"}}}},
              {"cursor", {{"Terminal", {"cursorShape", "cursorBlink", "cursorBlinkInterval", "textBlinkInterval"}}}},
              {"copyAndClose", {{"Terminal", {"copyOnSelect", "confirmUnsafePaste", "confirmClose"}}}},
              {"bell",
               {{"Terminal", {"bell", "bellSound"}},
                {"Colors", {"visualBell", "visualBellIntensity"}},
                {"Terminal", {"bellSoundInterval", "silenceSeconds"}}}},
              {"languages", {{"Terminal", {"bidi", "ambiguousWide"}}}}}),
        page("mouse",
             {{"mouse",
               {{"Mouse", {"rightClick", "middleClick"}},
                {"Terminal", {"scrollLines"}},
                {"Mouse",
                 {"touchScrollMultiplier", "momentumScroll", "clickMovesCursor", "dragSelection", "commandOutputClick",
                  "commandOutputModifier"}},
                {"Terminal", {"wordSeparators"}}}},
              {"links",
               {{"Links",
                 {"detectUrls", "detectPaths", "modifier", "openWith", "openFilesWith", "searchUrl", "schemes"}},
                {"Hints", {"alphabet", "patterns"}}}}}),
        page("permissions",
             {{"programs",
               {{"Terminal",
                 {"clipboardRead", "clipboardWrite", "downloads", "downloadDirectory", "uploads",
                  "graphicsFileTransfer"}},
                {"Media", {"enabled", "sshForward"}},
                {"Notifications", {"enabled", "filters"}},
                {"Terminal", {"allowScreenReadback", "sshRemoteCommands"}}}},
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
        page("sessions", {{"sessions", {{"Mux", {"onClose", "sessionInTitle", "agentLabel", "agentColor"}}}}}),
        page("quick-terminal",
             {{"quickTerminal",
               {{"QuickTerminal",
                 {"shortcut", "position", "height", "screen", "profile", "animate", "curve", "duration"}}}}}),
        page("shortcuts", {{"shortcuts", {{"Keybinds", {"leader", "bindings"}}}}}),
    };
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

AfterglowPageController::AfterglowPageController(const QString& id, AfterglowSettings& settings,
                                                 const QList<ConfigEntry>& entries, QObject* parent)
    : ConfigPageController(id, settings, entries, parent)
    , m_settings(settings)
{
}

QStringList AfterglowPageController::customized() const
{
    QStringList customized;
    const PhosphorControl::ConfigKeyList pageKeys = keys();
    const QStringList pageAnchors = anchors();
    for (qsizetype i = 0; i < pageKeys.size(); ++i) {
        const auto& [group, key] = pageKeys.at(i);
        if (m_settings.value(group, key) != m_settings.keyDef(group, key)->defaultValue) {
            customized.append(pageAnchors.at(i));
        }
    }
    return customized;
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

} // namespace Afterglow::ControlModule
