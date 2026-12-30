// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "privacypagecontroller.h"

#include "afterglowsettings.h"

#include <AfterglowRender/RedactionRules.h>
#include <PhosphorConfig/Schema.h>

#include <QCoreApplication>

#include <algorithm>

namespace Afterglow::ControlModule {

namespace {

const QString kPrivacy = QStringLiteral("Privacy");
const QString kDefaultMaskChar = QStringLiteral("\u2022");

/// The settings of the page, and their anchors in afterglow-module.json
[[nodiscard]] QList<PhosphorControl::ConfigEntry> entries()
{
    QList<PhosphorControl::ConfigEntry> entries;
    for (const char* const name :
         {"enabled", "mode", "maskChar", "presets", "redactTitles", "redactChrome", "patterns"}) {
        const QString key = QString::fromLatin1(name);
        entries.append({key, kPrivacy, key});
    }
    return entries;
}

/// The name that Afterglow reads from an entry of Privacy.presets
[[nodiscard]] QString presetName(const QVariant& entry)
{
    return entry.toString().trimmed().toLower();
}

} // namespace

PrivacyPageController::PrivacyPageController(const QString& id, AfterglowSettings& settings, QObject* parent)
    : ConfigPageController(id, settings, entries(), parent)
    , m_settings(settings)
    , m_shownPatterns(setting("patterns").toList())
{
    connect(this, &ConfigPageController::changed, this, &PrivacyPageController::takeChange);
}

QVariant PrivacyPageController::setting(const char* key) const
{
    return m_settings.value(kPrivacy, QString::fromLatin1(key));
}

bool PrivacyPageController::isDefault(const char* key) const
{
    return setting(key) == m_settings.keyDef(kPrivacy, QString::fromLatin1(key))->defaultValue;
}

void PrivacyPageController::takeChange()
{
    const QVariantList patterns = setting("patterns").toList();
    if (patterns != m_shownPatterns) {
        m_shownPatterns = patterns;
        // An error belongs to the position of its row.
        clearRowEditErrors();
        revalidateDraft();
    }
    Q_EMIT valuesChanged();
}

bool PrivacyPageController::enabled() const
{
    return setting("enabled").toBool();
}

void PrivacyPageController::setEnabled(bool enabled)
{
    m_settings.setValue(kPrivacy, QStringLiteral("enabled"), enabled);
}

QString PrivacyPageController::mode() const
{
    return setting("mode").toString();
}

void PrivacyPageController::setMode(const QString& mode)
{
    m_settings.setValue(kPrivacy, QStringLiteral("mode"), mode);
}

QString PrivacyPageController::maskChar() const
{
    // Afterglow uses the bullet for an empty text.
    const QString text = setting("maskChar").toString();
    return text.isEmpty() ? kDefaultMaskChar : text;
}

void PrivacyPageController::setMaskChar(const QString& maskChar)
{
    m_settings.setValue(kPrivacy, QStringLiteral("maskChar"),
                        AfterglowRender::isValidRedactionMaskScalar(maskChar) ? maskChar : kDefaultMaskChar);
}

bool PrivacyPageController::presetUsername() const
{
    return hasPreset(QStringLiteral("username"));
}

void PrivacyPageController::setPresetUsername(bool enabled)
{
    setPreset(QStringLiteral("username"), enabled);
}

bool PrivacyPageController::presetHome() const
{
    return hasPreset(QStringLiteral("home"));
}

void PrivacyPageController::setPresetHome(bool enabled)
{
    setPreset(QStringLiteral("home"), enabled);
}

bool PrivacyPageController::presetEmail() const
{
    return hasPreset(QStringLiteral("email"));
}

void PrivacyPageController::setPresetEmail(bool enabled)
{
    setPreset(QStringLiteral("email"), enabled);
}

bool PrivacyPageController::presetIp() const
{
    return hasPreset(QStringLiteral("ip"));
}

void PrivacyPageController::setPresetIp(bool enabled)
{
    setPreset(QStringLiteral("ip"), enabled);
}

bool PrivacyPageController::presetTokens() const
{
    return hasPreset(QStringLiteral("tokens"));
}

void PrivacyPageController::setPresetTokens(bool enabled)
{
    setPreset(QStringLiteral("tokens"), enabled);
}

bool PrivacyPageController::redactTitles() const
{
    return setting("redactTitles").toBool();
}

void PrivacyPageController::setRedactTitles(bool enabled)
{
    m_settings.setValue(kPrivacy, QStringLiteral("redactTitles"), enabled);
}

bool PrivacyPageController::redactChrome() const
{
    return setting("redactChrome").toBool();
}

void PrivacyPageController::setRedactChrome(bool enabled)
{
    m_settings.setValue(kPrivacy, QStringLiteral("redactChrome"), enabled);
}

QStringList PrivacyPageController::patterns() const
{
    QStringList patterns;
    for (const QVariant& entry : m_shownPatterns) {
        patterns.append(entry.toString());
    }
    return patterns;
}

int PrivacyPageController::patternCount() const
{
    return int(m_shownPatterns.size());
}

int PrivacyPageController::maxPatterns() const noexcept
{
    return int(AfterglowRender::MaxRedactionPatterns);
}

bool PrivacyPageController::canAddPattern() const
{
    return m_shownPatterns.size() < AfterglowRender::MaxRedactionPatterns;
}

bool PrivacyPageController::enabledModified() const
{
    return !isDefault("enabled");
}

bool PrivacyPageController::modeModified() const
{
    return !isDefault("mode");
}

bool PrivacyPageController::maskCharModified() const
{
    return maskChar() != kDefaultMaskChar;
}

bool PrivacyPageController::presetUsernameModified() const
{
    return !presetUsername();
}

bool PrivacyPageController::presetHomeModified() const
{
    return !presetHome();
}

bool PrivacyPageController::presetEmailModified() const
{
    return !presetEmail();
}

bool PrivacyPageController::presetIpModified() const
{
    return !presetIp();
}

bool PrivacyPageController::presetTokensModified() const
{
    return !presetTokens();
}

bool PrivacyPageController::redactTitlesModified() const
{
    return !isDefault("redactTitles");
}

bool PrivacyPageController::redactChromeModified() const
{
    return !isDefault("redactChrome");
}

QString PrivacyPageController::draftPattern() const
{
    return m_draftPattern;
}

void PrivacyPageController::setDraftPattern(const QString& pattern)
{
    if (m_draftPattern == pattern) {
        return;
    }
    m_draftPattern = pattern;
    revalidateDraft(true);
}

QString PrivacyPageController::draftError() const
{
    return m_draftError;
}

bool PrivacyPageController::draftValid() const noexcept
{
    return m_draftValid;
}

QString PrivacyPageController::patternError() const
{
    if (!m_rowEditErrors.isEmpty()) {
        return m_rowEditErrors.constBegin().value();
    }
    return m_draftError;
}

bool PrivacyPageController::isValidMaskChar(const QString& maskChar) const
{
    return AfterglowRender::isValidRedactionMaskScalar(maskChar);
}

QString PrivacyPageController::validatePattern(const QString& pattern) const
{
    const AfterglowRender::RedactionPatternValidation result = AfterglowRender::validateRedactionPattern(pattern);
    return result.valid ? QString() : result.message;
}

bool PrivacyPageController::addPattern(const QString& pattern)
{
    if (!canAddPattern()) {
        const QString msg = QCoreApplication::translate("afterglow",
                                                        "Pattern limit reached (%1 of %1). Remove a pattern to add "
                                                        "another.")
                                .arg(AfterglowRender::MaxRedactionPatterns);
        if (m_draftError != msg || m_draftValid) {
            const QString prevError = patternError();
            m_draftError = msg;
            m_draftValid = false;
            Q_EMIT draftChanged();
            if (prevError != patternError()) {
                Q_EMIT patternErrorChanged();
            }
        }
        return false;
    }
    const AfterglowRender::RedactionPatternValidation check = AfterglowRender::validateRedactionPattern(pattern);
    if (!check.valid) {
        if (m_draftError != check.message || m_draftValid) {
            const QString prevError = patternError();
            m_draftError = check.message;
            m_draftValid = false;
            Q_EMIT draftChanged();
            if (prevError != patternError()) {
                Q_EMIT patternErrorChanged();
            }
        }
        return false;
    }
    m_settings.setValue(kPrivacy, QStringLiteral("patterns"), m_shownPatterns + QVariantList{pattern});
    const bool hadDraft = !m_draftPattern.isEmpty();
    m_draftPattern.clear();
    revalidateDraft(hadDraft);
    return true;
}

bool PrivacyPageController::updatePattern(int index, const QString& pattern)
{
    if (index < 0 || index >= m_shownPatterns.size()) {
        return false;
    }
    const AfterglowRender::RedactionPatternValidation check = AfterglowRender::validateRedactionPattern(pattern);
    if (!check.valid) {
        setRowEditError(index, check.message);
        return false;
    }
    setRowEditError(index, {});
    // The same text is no edit: an entry that is no text stays as it is in the file.
    if (m_shownPatterns.at(index).toString() == pattern) {
        return true;
    }
    QVariantList next = m_shownPatterns;
    next[index] = pattern;
    m_settings.setValue(kPrivacy, QStringLiteral("patterns"), next);
    return true;
}

void PrivacyPageController::removePattern(int index)
{
    if (index < 0 || index >= m_shownPatterns.size()) {
        return;
    }
    QVariantList next = m_shownPatterns;
    next.removeAt(index);
    m_settings.setValue(kPrivacy, QStringLiteral("patterns"), next);
}

void PrivacyPageController::setRowEditError(int index, const QString& error)
{
    const QString prevError = patternError();
    if (error.isEmpty()) {
        if (!m_rowEditErrors.remove(index)) {
            return;
        }
    } else {
        auto it = m_rowEditErrors.find(index);
        if (it != m_rowEditErrors.end() && it.value() == error) {
            return;
        }
        m_rowEditErrors.insert(index, error);
    }
    if (prevError != patternError()) {
        Q_EMIT patternErrorChanged();
    }
}

void PrivacyPageController::clearRowEditErrors()
{
    if (m_rowEditErrors.isEmpty()) {
        return;
    }
    const QString prevError = patternError();
    m_rowEditErrors.clear();
    if (prevError != patternError()) {
        Q_EMIT patternErrorChanged();
    }
}

void PrivacyPageController::resetField(const QString& field)
{
    if (field == QLatin1String("presetUsername")) {
        setPresetUsername(true);
    } else if (field == QLatin1String("presetHome")) {
        setPresetHome(true);
    } else if (field == QLatin1String("presetEmail")) {
        setPresetEmail(true);
    } else if (field == QLatin1String("presetIp")) {
        setPresetIp(true);
    } else if (field == QLatin1String("presetTokens")) {
        setPresetTokens(true);
    } else {
        resetAnchors({field});
    }
}

void PrivacyPageController::endInlineEdits()
{
    clearRowEditErrors();
    Q_EMIT inlineEditsReset();
}

void PrivacyPageController::apply()
{
    const auto saved = m_settings.save();
    if (saved) {
        endInlineEdits();
    }
    Q_EMIT applyResult(saved.has_value(), saved ? QString() : saved.error());
}

void PrivacyPageController::discard()
{
    setDraftPattern(QString());
    m_settings.discard(keys());
    endInlineEdits();
    Q_EMIT discardResult(true, QString());
}

void PrivacyPageController::resetToDefaults()
{
    setDraftPattern(QString());
    ConfigPageController::resetToDefaults();
    endInlineEdits();
}

bool PrivacyPageController::hasPreset(const QString& name) const
{
    return std::ranges::contains(setting("presets").toList(), name, presetName);
}

void PrivacyPageController::setPreset(const QString& name, bool enabled)
{
    if (hasPreset(name) == enabled) {
        return;
    }
    // Only this name changes, so a switch back gives the list of the file again.
    QVariantList next = setting("presets").toList();
    if (enabled) {
        // Before the names that follow it by default, so that the full list is the default again.
        const QStringList known = AfterglowRender::knownRedactionPresetNames();
        const auto place = std::ranges::find_if(next, [&](const QVariant& entry) {
            return known.indexOf(presetName(entry)) > known.indexOf(name);
        });
        next.insert(place, name);
    } else {
        next.removeIf([&name](const QVariant& entry) {
            return presetName(entry) == name;
        });
    }
    m_settings.setValue(kPrivacy, QStringLiteral("presets"), next);
}

void PrivacyPageController::revalidateDraft(bool draftTextChanged)
{
    const QString prevError = patternError();
    QString nextError;
    bool nextValid = false;
    if (!canAddPattern()) {
        if (!m_draftPattern.isEmpty()) {
            nextError = QCoreApplication::translate("afterglow",
                                                    "Pattern limit reached (%1 of %1). Remove a pattern to add "
                                                    "another.")
                            .arg(AfterglowRender::MaxRedactionPatterns);
        }
        nextValid = false;
    } else if (!m_draftPattern.isEmpty()) {
        const AfterglowRender::RedactionPatternValidation check =
            AfterglowRender::validateRedactionPattern(m_draftPattern);
        nextValid = check.valid;
        if (!check.valid) {
            nextError = check.message;
        }
    }
    const bool errorOrValidChanged = (m_draftError != nextError || m_draftValid != nextValid);
    m_draftError = nextError;
    m_draftValid = nextValid;
    if (draftTextChanged || errorOrValidChanged) {
        Q_EMIT draftChanged();
    }
    if (prevError != patternError()) {
        Q_EMIT patternErrorChanged();
    }
}

} // namespace Afterglow::ControlModule
