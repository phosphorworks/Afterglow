// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <Qt>

#include <optional>
#include <utility>
#include <vector>

namespace PhosphorConfig {
struct KeyDef;
}

/// What a value in the config file must be. SettingsStore and the control module of Afterglow read the file with these
/// rules. The module must not link the renderer, the terminal core or the scripts, so no rule here needs them.
namespace Afterglow::SettingRules {

/// The most arguments of a command that a setting holds (Links.openFilesWith, an entry of Hints.patterns).
inline constexpr qsizetype MaxCommandArguments = 32;
/// The most entries of Hints.patterns that Afterglow uses.
inline constexpr qsizetype MaxPatterns = 16;

/// The numbers that a key takes
struct NumberRange
{
    QVariant minimum;
    QVariant maximum;
    /// This and less have a meaning of their own below the range: Font.size 0, the desktop's size.
    std::optional<double> special{};
};

/// The range of the number key @p def, as its validator keeps to it
[[nodiscard]] NumberRange rangeOf(const PhosphorConfig::KeyDef& def);

/// The color @p name as the settings read it, as "#rrggbb". Empty for a name that is no color.
[[nodiscard]] QString hexColor(const QString& name);
/// Whether the settings read @p name as a color.
[[nodiscard]] bool isColorName(const QString& name);
/// The color settings: the colors of Colors (not its theme or palette) and
/// Mux.agentColor. Each reads a color name, and an empty value means none.
[[nodiscard]] bool isColorKey(const QString& group, const PhosphorConfig::KeyDef& def);

/// Whether @p spec names a curve of Phosphor.
[[nodiscard]] bool isCurve(const QString& spec);
/// The curve settings: Animation.*Curve and QuickTerminal.curve.
[[nodiscard]] bool isCurveKey(const QString& group, const QString& key);

/// @p modifiers as a config writes them: "ctrl+shift".
[[nodiscard]] QString modifierNames(Qt::KeyboardModifiers modifiers);
/// The modifiers of @p text: one or more of ctrl, shift, alt and super,
/// joined with +, each once, in any case. Nothing for another text.
[[nodiscard]] std::optional<Qt::KeyboardModifiers> parseModifierNames(const QString& text);

/// Hint labels without spaces, in lower case: two or more letters, each one
/// time. Empty when @p value is not such a set.
[[nodiscard]] QString hintLetters(const QString& value);

/// The characters of @p text, which is a key of Font.symbolMap: "U+E000-U+F8FF,U+2500" as ranges with both of their
/// ends. Nothing when a part is wrong.
[[nodiscard]] std::optional<std::vector<std::pair<char32_t, char32_t>>> codepointRanges(const QString& text);

/// What an entry of Font.features says
struct FontFeature
{
    /// Four characters, such as "liga".
    QString name;
    bool isOn = true;
    /// False for a code that is only for a part of the text, such as "liga[3:5]".
    bool isForAllText = true;
};

/// @p code, an entry of Font.features, as HarfBuzz reads it. Nothing when it is no OpenType feature.
[[nodiscard]] std::optional<FontFeature> fontFeature(const QString& code);

/// Whether PhosphorConfig reads @p raw as true or false. Anything else silently becomes the default.
[[nodiscard]] bool isBoolValue(const QJsonValue& raw);

/// Scripts and the control socket fail closed: a file that means to turn them off and says it wrongly turns them off.
[[nodiscard]] bool failsClosed(const QString& group);

/// Why @p raw is no value of the key @p def, as a text without a period. Empty for a value that can be read.
///
/// PhosphorConfig reads any JSON value of a string key as its text ("pager": false would run false), and a list or a
/// map of another JSON type as empty or as the JSON that its text holds. So the type counts first.
[[nodiscard]] QString wrongValueReason(const QString& group, const PhosphorConfig::KeyDef& def, const QJsonValue& raw);
/// The reason for a Privacy.maskChar that is no visible character. These rules do not know the width of a
/// character, so SettingsStore refuses some more.
[[nodiscard]] QString wrongMaskReason();
/// The same for @p group, which holds something that is no object.
[[nodiscard]] QString wrongGroupReason(const QString& group);
/// @p reason for a switch that fails closed.
[[nodiscard]] QString switchedOff(const QString& reason);

/// Whether @p words, a value of Terminal.shellIntegration, turns all of it off. As in Kitty, the word disabled wins
/// over the other words.
[[nodiscard]] bool isShellIntegrationOff(const QString& words);

/// The type of a link that @p text, an entry of Links.schemes, names: "https" for "HTTPS:". Empty when it is none.
[[nodiscard]] QString linkType(const QString& text);

/// The mistake in the regular expression @p pattern of Hints.patterns, in the words of PCRE2, or empty. It has the
/// limits and the options of AfterglowVt::searchText(), which the terminal uses.
[[nodiscard]] QString patternMistake(const QString& pattern);

/// Whether an entry of Scripts.packageIndexes can have the name @p name, or the address @p url of an index.json.
[[nodiscard]] bool isPackageIndexName(const QString& name);
[[nodiscard]] bool isPackageIndexAddress(const QString& url);

/// Whether an environment variable can have the name @p name.
[[nodiscard]] bool isVariableName(const QString& name);
/// Why Terminal.env and Mux.updateEnvironment do not take the variable @p name, or empty. Afterglow keeps the prefix
/// AFTERGLOW_ for its own variables, which it and the daemon set, read or remove for each pane
/// (AFTERGLOW_BASH_INJECT and the saved AFTERGLOW_ORIGINAL_ values of shell integration too), and a value from the user
/// would fight them. AFTERGLOW_SHELL_INTEGRATION is the user's own: 0 turns shell integration off (docs/INPUT.md).
[[nodiscard]] QString ownedVariable(const QString& name);

/// What an entry of Scripts.packages says. A part that is missing or wrong has no value.
struct PackageEntryRule
{
    std::optional<bool> enabled; ///< whether the package is on
    std::optional<QStringList> approved; ///< the permissions that the user approved
};
[[nodiscard]] PackageEntryRule packageEntryRule(const QVariantMap& entry);

/// The names of the profile files in @p directory, sorted. A file whose name is no valid profile name is not one.
[[nodiscard]] QStringList profileNames(const QString& directory);

} // namespace Afterglow::SettingRules
