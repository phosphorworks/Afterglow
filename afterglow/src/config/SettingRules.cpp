// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "SettingRules.h"

#include "../scripting/ScriptNames.h"
#include "ModifierRemap.h"

#include <AfterglowProto/Color.h>
#include <AfterglowRender/RedactionRules.h>
#include <PhosphorAnimation/CurveRegistry.h>
#include <PhosphorConfig/Schema.h>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QKeySequence>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>

#include <hb.h>

#define PCRE2_CODE_UNIT_WIDTH 32
#include <pcre2.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string_view>

namespace Afterglow::SettingRules {

using PhosphorConfig::KeyDef;

namespace {

struct Modifier
{
    const char* name;
    Qt::KeyboardModifier value;
};

/// The modifiers of a modifier combination ("ctrl+shift"), in the order that
/// it is written in.
constexpr std::array<Modifier, 4> CombinationModifiers{{{"ctrl", Qt::ControlModifier},
                                                        {"shift", Qt::ShiftModifier},
                                                        {"alt", Qt::AltModifier},
                                                        {"super", Qt::MetaModifier}}};

// PhosphorConfig silently reads any other value of a number key as the default.
bool isIntValue(const QJsonValue& raw)
{
    bool ok = false;
    if (raw.isDouble()) {
        const double d = raw.toDouble();
        return std::trunc(d) == d && d >= double(std::numeric_limits<int>::min())
            && d <= double(std::numeric_limits<int>::max());
    }
    if (raw.isString())
        raw.toString().toInt(&ok);
    return ok;
}

/// The validators turn NaN and the infinities into the default, and so does
/// the text of one ("nan", "inf"), which QString::toDouble reads.
bool isNumberValue(const QJsonValue& raw)
{
    bool ok = raw.isDouble();
    double value = raw.toDouble();
    if (raw.isString())
        value = raw.toString().toDouble(&ok);
    return ok && std::isfinite(value);
}

/// The built-in curves, which are the only ones a curve setting can name.
const PhosphorAnimation::CurveRegistry& curveRegistry()
{
    static const PhosphorAnimation::CurveRegistry Curves;
    return Curves;
}

/// Why @p raw is no value of the number key @p def, as wrongValueReason()
QString wrongNumberReason(const QString& name, const KeyDef& def, const QJsonValue& raw)
{
    const bool isInt = def.expectedType == QMetaType::Int;
    const NumberRange range = rangeOf(def);
    if (isInt ? isIntValue(raw) : isNumberValue(raw)) {
        const double value = raw.toVariant().toDouble();
        if ((range.special && value <= *range.special)
            || (value >= range.minimum.toDouble() && value <= range.maximum.toDouble()))
            return {};
    }
    return (isInt ? QStringLiteral("%1 must be a whole number from %2 to %3")
                  : QStringLiteral("%1 must be a number from %2 to %3"))
        .arg(name, range.minimum.toString(), range.maximum.toString());
}

/// The variable names that Afterglow does not take from Terminal.env or
/// Mux.updateEnvironment, each with what to use instead: a setting gives the
/// value, or Afterglow always sets it (ownedVariable()).
const QHash<QString, QString>& reservedVariables()
{
    static const QHash<QString, QString> Names{
        {QStringLiteral("TERM"), QStringLiteral("Use Terminal.term")},
        {QStringLiteral("AFTERGLOW_SSH_HELPER"), QStringLiteral("Use Terminal.sshIntegration")},
        {QStringLiteral("AFTERGLOW_SSH_TERMINFO"), QStringLiteral("Use Terminal.sshTerminfo")},
        {QStringLiteral("AFTERGLOW_PANE_ID"), QStringLiteral("Afterglow sets it for each pane")},
        {QStringLiteral("AFTERGLOW_SOCKET"), QStringLiteral("Afterglow sets it for each pane")},
        {QStringLiteral("AFTERGLOW_MEDIA_SOCKET"), QStringLiteral("Afterglow sets it for each pane")},
        {QStringLiteral("AFTERGLOW_MEDIA_TOKEN"), QStringLiteral("Afterglow sets it for each pane")},
        {QStringLiteral("AFTERGLOW_OVERLAY"),
         QStringLiteral("Afterglow sets it for the program of an overlay and removes it for other panes")},
        {QStringLiteral("AFTERGLOW_SESSION"), QStringLiteral("Afterglow sets it for each pane of a mux session")},
        {QStringLiteral("AFTERGLOW_RESULT"),
         QStringLiteral("Afterglow sets it for an overlay that captures a file and removes it for other panes")},
    };
    return Names;
}

} // namespace

QString hexColor(const QString& name)
{
    // The mux daemon reads the colors of afterglow ctl --session with the same rules.
    const QByteArray utf8 = name.toUtf8();
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    if (!AfterglowProto::parseSettingColor(std::string_view(utf8.constData(), std::size_t(utf8.size())), r, g, b)) {
        return {};
    }
    return QStringLiteral("#%1%2%3")
        .arg(uint(r), 2, 16, QLatin1Char('0'))
        .arg(uint(g), 2, 16, QLatin1Char('0'))
        .arg(uint(b), 2, 16, QLatin1Char('0'));
}

bool isColorName(const QString& name)
{
    return !hexColor(name).isEmpty();
}

QString modifierNames(Qt::KeyboardModifiers modifiers)
{
    QStringList names;
    for (const auto& m : CombinationModifiers) {
        if (modifiers & m.value)
            names << QLatin1String(m.name);
    }
    return names.join(QLatin1Char('+'));
}

std::optional<Qt::KeyboardModifiers> parseModifierNames(const QString& text)
{
    Qt::KeyboardModifiers out;
    for (const QString& part : text.split(QLatin1Char('+'))) {
        const QString name = part.trimmed().toLower();
        const auto it = std::find_if(CombinationModifiers.begin(), CombinationModifiers.end(), [&name](const auto& m) {
            return name == QLatin1String(m.name);
        });
        if (it == CombinationModifiers.end() || (out & it->value))
            return std::nullopt;
        out |= it->value;
    }
    return out;
}

bool isCurve(const QString& spec)
{
    return curveRegistry().tryCreate(spec.trimmed()) != nullptr;
}

bool isColorKey(const QString& group, const KeyDef& def)
{
    if (def.expectedType != QMetaType::QString)
        return false;
    return (group == QLatin1String("Colors") && def.key != QLatin1String("theme"))
        || (group == QLatin1String("Mux") && def.key == QLatin1String("agentColor"));
}

bool isCurveKey(const QString& group, const QString& key)
{
    return (group == QLatin1String("Animation") && key.endsWith(QLatin1String("Curve")))
        || (group == QLatin1String("QuickTerminal") && key == QLatin1String("curve"));
}

QString hintLetters(const QString& value)
{
    const QString letters = value.toLower().remove(QLatin1Char(' '));
    for (qsizetype i = 0; i < letters.size(); ++i) {
        if (!letters[i].isLetter() || letters[i].isSurrogate() || letters.indexOf(letters[i]) != i) {
            return {};
        }
    }
    return letters.size() >= 2 ? letters : QString();
}

std::optional<FontFeature> fontFeature(const QString& code)
{
    const QByteArray text = code.toUtf8();
    hb_feature_t feature;
    if (!hb_feature_from_string(text.constData(), int(text.size()), &feature)) {
        return std::nullopt;
    }
    std::array<char, 4> name{};
    hb_tag_to_string(feature.tag, name.data());
    return FontFeature{QString::fromLatin1(name.data(), name.size()), feature.value != 0,
                       feature.start == HB_FEATURE_GLOBAL_START && feature.end == HB_FEATURE_GLOBAL_END};
}

bool isBoolValue(const QJsonValue& raw)
{
    if (raw.isBool())
        return true;
    if (raw.isDouble())
        return raw.toDouble() == 0.0 || raw.toDouble() == 1.0;
    static const QStringList Words = {QStringLiteral("true"), QStringLiteral("1"),     QStringLiteral("yes"),
                                      QStringLiteral("on"),   QStringLiteral("false"), QStringLiteral("0"),
                                      QStringLiteral("no"),   QStringLiteral("off")};
    return raw.isString() && Words.contains(raw.toString().toLower());
}

NumberRange rangeOf(const KeyDef& def)
{
    const bool isInt = def.expectedType == QMetaType::Int;
    NumberRange range{def.validator(isInt ? QVariant(std::numeric_limits<int>::min()) : QVariant(-1e100)),
                      def.validator(isInt ? QVariant(std::numeric_limits<int>::max()) : QVariant(1e100))};
    if (!isInt) {
        // The range is then what the values just above the special one clamp to.
        const double lowest = range.minimum.toDouble();
        const double above = std::nextafter(lowest, range.maximum.toDouble());
        if (const QVariant clamped = def.validator(above); clamped.toDouble() != above) {
            range.minimum = clamped;
            range.special = lowest;
        }
    }
    return range;
}

bool failsClosed(const QString& group)
{
    return group == QLatin1String("Scripts") || group == QLatin1String("Control");
}

QString wrongValueReason(const QString& group, const KeyDef& def, const QJsonValue& raw)
{
    const QString name = group + QLatin1Char('.') + def.key;
    switch (def.expectedType) {
    case QMetaType::Bool:
        return isBoolValue(raw) ? QString() : QStringLiteral("%1 must be true or false").arg(name);
    case QMetaType::Int:
    case QMetaType::Double:
        return wrongNumberReason(name, def, raw);
    case QMetaType::QVariantMap:
        return raw.isObject() ? QString() : QStringLiteral("%1 must be an object").arg(name);
    case QMetaType::QVariantList:
        if (!raw.isArray())
            return QStringLiteral("%1 must be a list").arg(name);
        if (name == QLatin1String("Links.openFilesWith")) {
            const QJsonArray arguments = raw.toArray();
            if (arguments.isEmpty())
                return {};
            const bool allStrings = std::ranges::all_of(arguments, [](const QJsonValue& argument) {
                return argument.isString();
            });
            if (!allStrings || arguments.size() > MaxCommandArguments)
                return QStringLiteral("%1 must be a list of 1 to %2 strings").arg(name).arg(MaxCommandArguments);
            if (arguments.first().toString().trimmed().isEmpty())
                return QStringLiteral("the first argument of %1 must name a program").arg(name);
        }
        return {};
    case QMetaType::QString:
        if (!raw.isString())
            return QStringLiteral("%1 must be a string").arg(name);
        break;
    default:
        return {};
    }

    const QString text = raw.toString();
    const QString trimmed = text.trimmed();
    if (!def.choices.isEmpty()) {
        QStringList names;
        for (const auto& choice : def.choices)
            names << choice.value.toString();
        if (!names.contains(trimmed.toLower()))
            return QStringLiteral("%1 must be one of: %2").arg(name, names.join(QStringLiteral(", ")));
        return {};
    }
    if (isColorKey(group, def)) {
        return text.isEmpty() || isColorName(text) ? QString() : QStringLiteral("%1 is not a color").arg(name);
    }
    if (isCurveKey(group, def.key))
        return isCurve(text) ? QString() : QStringLiteral("%1 is not a curve").arg(name);
    if (name == QLatin1String("Hints.alphabet")) {
        return hintLetters(text).isEmpty() ? QStringLiteral("%1 needs two or more letters, each one time").arg(name)
                                           : QString();
    }
    if (name == QLatin1String("Privacy.maskChar")) {
        return text.isEmpty() || AfterglowRender::isValidRedactionMaskScalar(text) ? QString() : wrongMaskReason();
    }
    const bool isDirectory =
        name == QLatin1String("Terminal.downloadDirectory") || name == QLatin1String("Window.workingDirectory");
    if (isDirectory && !trimmed.isEmpty()) {
        const bool isWord = group == QLatin1String("Window")
            && (trimmed == QLatin1String("inherit") || trimmed == QLatin1String("home"));
        // A relative path, or ~user, would resolve against wherever Afterglow was started.
        // Not QDir::isAbsolutePath: it takes ":file" for a Qt resource.
        if (!isWord && trimmed != QLatin1String("~") && !trimmed.startsWith(QLatin1String("~/"))
            && !trimmed.startsWith(QLatin1Char('/')))
            return QStringLiteral("%1 \"%2\" must be an absolute path, ~, or start with ~/").arg(name, trimmed);
        return {};
    }
    // The player would look for a relative path wherever Afterglow was started.
    if (name == QLatin1String("Terminal.bellSound") && !trimmed.isEmpty()) {
        const bool isGood = trimmed == QLatin1String("default") || trimmed.startsWith(QLatin1String("~/"))
            || trimmed.startsWith(QLatin1Char('/'));
        return isGood
            ? QString()
            : QStringLiteral("%1 \"%2\" must be an absolute path, start with ~/, or be default").arg(name, trimmed);
    }
    // A name that no file can have names no profile. A valid name without a file is the profile store's problem.
    if (name == QLatin1String("Window.profile") || name == QLatin1String("QuickTerminal.profile")) {
        if (trimmed.isEmpty() || validName(trimmed))
            return {};
        return QStringLiteral(
                   "%1 \"%2\" is no profile name: a profile name has 1 to %3 letters, digits, underscores or "
                   "hyphens")
            .arg(name, trimmed)
            .arg(MaxNameLength);
    }
    if (name == QLatin1String("Mouse.commandOutputModifier")) {
        return parseModifierNames(text)
            ? QString()
            : QStringLiteral("%1 \"%2\" must be ctrl, shift, alt or super, or some of them joined with +")
                  .arg(name, text);
    }
    if (name == QLatin1String("Links.searchUrl") && !trimmed.isEmpty()) {
        // A URL with a scheme once the text is in it, as openLink needs.
        const QUrl example(QString(trimmed).replace(QLatin1String("%s"), QLatin1String("text")));
        if (!trimmed.contains(QLatin1String("%s")) || !example.isValid() || example.scheme().isEmpty())
            return name + QStringLiteral(" \"") + trimmed
                + QStringLiteral("\" must be a URL with a scheme and %s for the text");
        return {};
    }
    // The shortcut backend gets the sequence that this text parses to: one that does not parse would bind nothing.
    if (name == QLatin1String("QuickTerminal.shortcut") && !trimmed.isEmpty()) {
        const QKeySequence sequence = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
        bool isGood = !sequence.isEmpty();
        for (uint i = 0; i < uint(sequence.count()); ++i)
            isGood = isGood && sequence[i].key() != Qt::Key_unknown;
        return isGood ? QString() : QStringLiteral("%1 \"%2\" is not a key combination").arg(name, trimmed);
    }
    if (name == QLatin1String("Keybinds.remapModifiers")) {
        QString error;
        return ModifierRemap::parse(text, &error) ? QString() : QStringLiteral("%1: %2").arg(name, error);
    }
    return {};
}

std::optional<std::vector<std::pair<char32_t, char32_t>>> codepointRanges(const QString& spec)
{
    std::vector<std::pair<char32_t, char32_t>> out;
    auto codepoint = [](QString s) -> std::optional<char32_t> {
        s = s.trimmed();
        if (s.startsWith(QLatin1String("U+"), Qt::CaseInsensitive)) {
            s = s.mid(2);
        }
        bool ok = false;
        const uint v = s.toUInt(&ok, 16);
        return ok && v < 0x110000 ? std::optional<char32_t>(char32_t(v)) : std::nullopt;
    };
    for (const QString& part : spec.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QStringList ends = part.split(QLatin1Char('-'));
        const auto first = codepoint(ends.value(0));
        const auto last = ends.size() == 2 ? codepoint(ends[1]) : first;
        if (!first || !last || ends.size() > 2 || *last < *first) {
            return std::nullopt;
        }
        out.emplace_back(*first, *last);
    }
    if (out.empty()) {
        return std::nullopt;
    }
    return out;
}

QString wrongMaskReason()
{
    return QStringLiteral("Privacy.maskChar must be one visible character");
}

QString wrongGroupReason(const QString& group)
{
    return QStringLiteral("%1 must be an object of settings").arg(group);
}

QString switchedOff(const QString& reason)
{
    return reason + QStringLiteral(". It is off now");
}

bool isShellIntegrationOff(const QString& words)
{
    return words.simplified().split(QLatin1Char(' ')).contains(QLatin1String("disabled"), Qt::CaseInsensitive);
}

QString linkType(const QString& text)
{
    // "https:" and "HTTPS" name the same scheme as "https".
    QString scheme = text.toLower();
    if (scheme.endsWith(QLatin1Char(':')))
        scheme.chop(1);
    // What QUrl::scheme() can return (RFC 3986): another entry would never match a link, which would then ask each
    // time.
    static const QRegularExpression Syntax(QStringLiteral("^[a-z][a-z0-9+.-]*$"));
    return Syntax.match(scheme).hasMatch() ? scheme : QString();
}

QString patternMistake(const QString& pattern)
{
    constexpr qsizetype Longest = 4096;
    constexpr uint32_t DeepestParentheses = 64;
    const QList<uint> text = pattern.toUcs4();
    if (text.size() > Longest)
        return QStringLiteral("it has more than %1 characters").arg(Longest);
    const std::unique_ptr<pcre2_compile_context, decltype(&pcre2_compile_context_free)> limits(
        pcre2_compile_context_create(nullptr), pcre2_compile_context_free);
    if (!limits)
        return QStringLiteral("no memory");
    pcre2_set_parens_nest_limit(limits.get(), DeepestParentheses);
    int error = 0;
    PCRE2_SIZE offset = 0;
    const std::unique_ptr<pcre2_code, decltype(&pcre2_code_free)> code(
        pcre2_compile(reinterpret_cast<PCRE2_SPTR>(text.constData()), PCRE2_SIZE(text.size()),
                      PCRE2_UTF | PCRE2_UCP | PCRE2_AUTO_CALLOUT, &error, &offset, limits.get()),
        pcre2_code_free);
    if (code)
        return {};
    std::array<PCRE2_UCHAR, 256> message{};
    pcre2_get_error_message(error, message.data(), message.size());
    return QString::fromUcs4(reinterpret_cast<const char32_t*>(message.data()));
}

bool isPackageIndexName(const QString& name)
{
    static const QRegularExpression Syntax(QStringLiteral("\\A[a-z0-9][a-z0-9-]{0,31}\\z"));
    return Syntax.match(name).hasMatch();
}

bool isPackageIndexAddress(const QString& url)
{
    return url.startsWith(QLatin1String("https://")) || url.startsWith(QLatin1String("file:///"));
}

bool isVariableName(const QString& name)
{
    return !name.isEmpty() && !name.contains(QLatin1Char('=')) && !name.contains(QChar(u'\0'));
}

QString ownedVariable(const QString& name)
{
    if (const QString reason = reservedVariables().value(name); !reason.isEmpty())
        return reason;
    if (name.startsWith(QLatin1String("AFTERGLOW_")) && name != QLatin1String("AFTERGLOW_SHELL_INTEGRATION")) {
        return QStringLiteral("Afterglow keeps the names that start with AFTERGLOW_ for itself");
    }
    return {};
}

PackageEntryRule packageEntryRule(const QVariantMap& entry)
{
    PackageEntryRule rule;
    if (const QVariant enabled = entry.value(QStringLiteral("enabled")); enabled.typeId() == QMetaType::Bool)
        rule.enabled = enabled.toBool();
    // A list of names. Another value approves nothing: the package asks again.
    if (const QVariant approved = entry.value(QStringLiteral("permissions"));
        approved.typeId() == QMetaType::QVariantList
        && std::ranges::all_of(approved.toList(), [](const QVariant& name) {
               return name.typeId() == QMetaType::QString;
           }))
        rule.approved = approved.toStringList();
    return rule;
}

QStringList profileNames(const QString& directory)
{
    QStringList names;
    // A link counts, also one to a file elsewhere, as the config file can be one.
    const QFileInfoList files =
        QDir(directory).entryInfoList({QStringLiteral("*.json")}, QDir::Files | QDir::CaseSensitive);
    for (const QFileInfo& file : files) {
        // The rule of project names.
        if (const QString name = file.fileName().chopped(5); validName(name))
            names << name;
    }
    names.sort();
    return names;
}

} // namespace Afterglow::SettingRules
