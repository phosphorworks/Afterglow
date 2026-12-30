// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <QChar>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <expected>

namespace AfterglowRender {

/// Maximum number of user regular expressions accepted in Privacy.patterns or
/// window-local temporary redaction rules.
inline constexpr qsizetype MaxRedactionPatterns = 256;

/// PCRE2 inline backtracking limits prepended after validating raw syntax so
/// pathological patterns cannot stall the GUI thread.
inline QString redactionPcreLimitsPrefix()
{
    return QStringLiteral("(*LIMIT_MATCH=10000)(*LIMIT_DEPTH=256)");
}

/// Canonical built-in preset names accepted in Privacy.presets.
inline const QStringList& knownRedactionPresetNames()
{
    static const QStringList Presets{QStringLiteral("username"), QStringLiteral("home"), QStringLiteral("email"),
                                     QStringLiteral("ip"), QStringLiteral("tokens")};
    return Presets;
}

inline bool isKnownRedactionPresetName(const QString& name)
{
    return knownRedactionPresetNames().contains(name);
}

/// Result of validating one user-supplied PCRE2 redaction regular expression.
struct RedactionPatternValidation
{
    bool valid = false;
    int errorOffset = -1;
    QString errorString;
    QString message;
};

/// Compiles @p pattern with PCRE2 syntax and the runtime backtracking limits.
/// Reports exact character offsets from the raw pattern before adding limits.
inline std::expected<QRegularExpression, RedactionPatternValidation> compileRedactionPattern(const QString& pattern)
{
    if (pattern.isEmpty()) {
        return std::unexpected(RedactionPatternValidation{false, 0, QStringLiteral("empty pattern"),
                                                          QStringLiteral("Enter a regular expression.")});
    }
    const QRegularExpression raw(pattern, QRegularExpression::UseUnicodePropertiesOption);
    if (!raw.isValid()) {
        const int offset = int(raw.patternErrorOffset());
        const QString err = raw.errorString();
        const QString message = offset >= 0
            ? QStringLiteral("Invalid regular expression at character %1: %2.").arg(offset).arg(err)
            : QStringLiteral("Invalid regular expression: %1.").arg(err);
        return std::unexpected(RedactionPatternValidation{false, offset, err, message});
    }
    QRegularExpression bounded(redactionPcreLimitsPrefix() + pattern, QRegularExpression::UseUnicodePropertiesOption);
    if (!bounded.isValid()) {
        const QString err = bounded.errorString();
        return std::unexpected(
            RedactionPatternValidation{false, -1, err, QStringLiteral("Invalid regular expression: %1.").arg(err)});
    }
    return bounded;
}

/// Validates @p pattern with PCRE2 syntax and the runtime backtracking limits.
/// Reports exact character offsets from the raw pattern before adding limits.
inline RedactionPatternValidation validateRedactionPattern(const QString& pattern)
{
    const auto compiled = compileRedactionPattern(pattern);
    if (!compiled) {
        return compiled.error();
    }
    return {true, -1, {}, {}};
}

/// True when @p text is a single visible, non-whitespace, non-control,
/// non-combining Unicode scalar suitable for Privacy.maskChar.
/// Does not link the terminal Unicode width table, so settings modules can
/// validate mask characters with Qt6::Core alone.
inline bool isValidRedactionMaskScalar(const QString& text)
{
    const bool singleScalar = (text.size() == 1 && !text[0].isSurrogate())
        || (text.size() == 2 && text[0].isHighSurrogate() && text[1].isLowSurrogate());
    if (!singleScalar)
        return false;
    const QList<uint> scalars = text.toUcs4();
    if (scalars.size() != 1)
        return false;
    const char32_t cp = char32_t(scalars.first());
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return false;
    if (QChar::isSpace(cp))
        return false;
    switch (QChar::category(cp)) {
    case QChar::Other_Control:
    case QChar::Other_Format:
    case QChar::Other_Surrogate:
    case QChar::Other_NotAssigned:
    case QChar::Separator_Space:
    case QChar::Separator_Line:
    case QChar::Separator_Paragraph:
    case QChar::Mark_NonSpacing:
    case QChar::Mark_Enclosing:
        return false;
    default:
        return true;
    }
}

} // namespace AfterglowRender
