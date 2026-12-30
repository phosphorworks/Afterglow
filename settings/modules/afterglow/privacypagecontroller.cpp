// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "privacypagecontroller.h"

#include "afterglowconfigstore.h"
#include "afterglowmodulelogging.h"

#include <AfterglowRender/RedactionRules.h>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>

namespace Afterglow::ControlModule {

namespace {

const QString kPrivacySection = QStringLiteral("Privacy");
const QString kDefaultMaskChar = QStringLiteral("\u2022");

} // namespace

PrivacyPageController::PrivacyConfigState::PrivacyConfigState()
    : presets(AfterglowRender::knownRedactionPresetNames())
{
}

PrivacyPageController::PrivacyPageController(const QString& id, AfterglowConfigStore* store, QObject* parent)
    : PageController(id, parent)
    , m_store(store)
{
    QString err;
    PrivacyConfigState initial;
    if (loadFromStore(initial, err)) {
        m_saved = initial;
    } else {
        qCWarning(lcAfterglowControlModule).noquote() << "Failed to load initial privacy settings:" << err;
    }
    m_staged = m_saved;
}

bool PrivacyPageController::enabled() const noexcept
{
    return m_staged.enabled;
}

void PrivacyPageController::setEnabled(bool enabled)
{
    PrivacyConfigState next = m_staged;
    next.enabled = enabled;
    setStaged(next);
}

QString PrivacyPageController::mode() const
{
    return m_staged.mode;
}

void PrivacyPageController::setMode(const QString& mode)
{
    PrivacyConfigState next = m_staged;
    next.mode = normalizeMode(mode);
    setStaged(next);
}

QString PrivacyPageController::maskChar() const
{
    return m_staged.maskChar;
}

void PrivacyPageController::setMaskChar(const QString& maskChar)
{
    PrivacyConfigState next = m_staged;
    next.maskChar = AfterglowRender::isValidRedactionMaskScalar(maskChar) ? maskChar : kDefaultMaskChar;
    setStaged(next);
}

bool PrivacyPageController::presetUsername() const noexcept
{
    return m_staged.presets.contains(QStringLiteral("username"));
}

void PrivacyPageController::setPresetUsername(bool enabled)
{
    setPreset(QStringLiteral("username"), enabled);
}

bool PrivacyPageController::presetHome() const noexcept
{
    return m_staged.presets.contains(QStringLiteral("home"));
}

void PrivacyPageController::setPresetHome(bool enabled)
{
    setPreset(QStringLiteral("home"), enabled);
}

bool PrivacyPageController::presetEmail() const noexcept
{
    return m_staged.presets.contains(QStringLiteral("email"));
}

void PrivacyPageController::setPresetEmail(bool enabled)
{
    setPreset(QStringLiteral("email"), enabled);
}

bool PrivacyPageController::presetIp() const noexcept
{
    return m_staged.presets.contains(QStringLiteral("ip"));
}

void PrivacyPageController::setPresetIp(bool enabled)
{
    setPreset(QStringLiteral("ip"), enabled);
}

bool PrivacyPageController::presetTokens() const noexcept
{
    return m_staged.presets.contains(QStringLiteral("tokens"));
}

void PrivacyPageController::setPresetTokens(bool enabled)
{
    setPreset(QStringLiteral("tokens"), enabled);
}

bool PrivacyPageController::redactTitles() const noexcept
{
    return m_staged.redactTitles;
}

void PrivacyPageController::setRedactTitles(bool enabled)
{
    PrivacyConfigState next = m_staged;
    next.redactTitles = enabled;
    setStaged(next);
}

bool PrivacyPageController::redactChrome() const noexcept
{
    return m_staged.redactChrome;
}

void PrivacyPageController::setRedactChrome(bool enabled)
{
    PrivacyConfigState next = m_staged;
    next.redactChrome = enabled;
    setStaged(next);
}

QStringList PrivacyPageController::patterns() const
{
    return m_staged.patterns;
}

int PrivacyPageController::patternCount() const noexcept
{
    return int(m_staged.patterns.size());
}

int PrivacyPageController::maxPatterns() const noexcept
{
    return int(AfterglowRender::MaxRedactionPatterns);
}

bool PrivacyPageController::canAddPattern() const noexcept
{
    return m_staged.patterns.size() < AfterglowRender::MaxRedactionPatterns;
}

bool PrivacyPageController::enabledModified() const noexcept
{
    return m_staged.enabled != false;
}

bool PrivacyPageController::modeModified() const noexcept
{
    return m_staged.mode != QLatin1String("block");
}

bool PrivacyPageController::maskCharModified() const noexcept
{
    return m_staged.maskChar != kDefaultMaskChar;
}

bool PrivacyPageController::presetUsernameModified() const noexcept
{
    return !presetUsername();
}

bool PrivacyPageController::presetHomeModified() const noexcept
{
    return !presetHome();
}

bool PrivacyPageController::presetEmailModified() const noexcept
{
    return !presetEmail();
}

bool PrivacyPageController::presetIpModified() const noexcept
{
    return !presetIp();
}

bool PrivacyPageController::presetTokensModified() const noexcept
{
    return !presetTokens();
}

bool PrivacyPageController::redactTitlesModified() const noexcept
{
    return !m_staged.redactTitles;
}

bool PrivacyPageController::redactChromeModified() const noexcept
{
    return !m_staged.redactChrome;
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
    if (m_staged.patterns.size() >= AfterglowRender::MaxRedactionPatterns) {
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
    PrivacyConfigState next = m_staged;
    next.patterns.append(pattern);
    setStaged(next);
    const bool hadDraft = !m_draftPattern.isEmpty();
    m_draftPattern.clear();
    clearRowEditErrors();
    revalidateDraft(hadDraft);
    return true;
}

bool PrivacyPageController::updatePattern(int index, const QString& pattern)
{
    if (index < 0 || index >= m_staged.patterns.size()) {
        return false;
    }
    const AfterglowRender::RedactionPatternValidation check = AfterglowRender::validateRedactionPattern(pattern);
    if (!check.valid) {
        setRowEditError(index, check.message);
        return false;
    }
    setRowEditError(index, {});
    if (m_staged.patterns.at(index) == pattern) {
        return true;
    }
    PrivacyConfigState next = m_staged;
    next.patterns[index] = pattern;
    clearRowEditErrors();
    setStaged(next);
    return true;
}

void PrivacyPageController::removePattern(int index)
{
    if (index < 0 || index >= m_staged.patterns.size()) {
        return;
    }
    PrivacyConfigState next = m_staged;
    next.patterns.removeAt(index);
    clearRowEditErrors();
    setStaged(next);
    revalidateDraft(false);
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
    if (field == QLatin1String("enabled")) {
        setEnabled(false);
    } else if (field == QLatin1String("mode")) {
        setMode(QStringLiteral("block"));
    } else if (field == QLatin1String("maskChar")) {
        setMaskChar(kDefaultMaskChar);
    } else if (field == QLatin1String("presetUsername")) {
        setPresetUsername(true);
    } else if (field == QLatin1String("presetHome")) {
        setPresetHome(true);
    } else if (field == QLatin1String("presetEmail")) {
        setPresetEmail(true);
    } else if (field == QLatin1String("presetIp")) {
        setPresetIp(true);
    } else if (field == QLatin1String("presetTokens")) {
        setPresetTokens(true);
    } else if (field == QLatin1String("redactTitles")) {
        setRedactTitles(true);
    } else if (field == QLatin1String("redactChrome")) {
        setRedactChrome(true);
    }
}

bool PrivacyPageController::isDirty() const
{
    return m_dirty;
}

bool PrivacyPageController::supportsReset() const
{
    return true;
}

void PrivacyPageController::apply()
{
    if (!m_dirty) {
        clearRowEditErrors();
        Q_EMIT inlineEditsReset();
        Q_EMIT applyResult(true, QString());
        return;
    }
    if (!m_store) {
        Q_EMIT applyResult(false, QCoreApplication::translate("afterglow", "Configuration store is unavailable."));
        return;
    }

    QString err;
    if (!m_store->saveSectionDiff(kPrivacySection, toJson(m_saved), toJson(m_staged), err)) {
        Q_EMIT applyResult(false, err);
        return;
    }

    m_saved = m_staged;
    clearRowEditErrors();
    updateDirty();
    Q_EMIT inlineEditsReset();
    Q_EMIT applyResult(true, QString());
}

void PrivacyPageController::discard()
{
    PrivacyConfigState reloaded;
    QString err;
    if (!loadFromStore(reloaded, err)) {
        Q_EMIT discardResult(false, err);
        return;
    }
    m_saved = reloaded;
    const bool hadDraft = !m_draftPattern.isEmpty();
    m_draftPattern.clear();
    clearRowEditErrors();
    setStaged(m_saved);
    revalidateDraft(hadDraft);
    Q_EMIT inlineEditsReset();
    Q_EMIT discardResult(true, QString());
}

void PrivacyPageController::resetToDefaults()
{
    const bool hadDraft = !m_draftPattern.isEmpty();
    m_draftPattern.clear();
    clearRowEditErrors();
    setStaged(PrivacyConfigState{});
    revalidateDraft(hadDraft);
    Q_EMIT inlineEditsReset();
}

bool PrivacyPageController::loadFromStore(PrivacyConfigState& outState, QString& errorOut) const
{
    outState = PrivacyConfigState{};
    if (!m_store) {
        errorOut = QCoreApplication::translate("afterglow", "Configuration store is unavailable.");
        return false;
    }
    QJsonObject obj;
    if (!m_store->readSectionObject(kPrivacySection, obj, errorOut)) {
        return false;
    }
    if (obj.contains(QLatin1String("enabled"))) {
        outState.enabled = obj.value(QLatin1String("enabled")).toBool(false);
    }
    if (obj.contains(QLatin1String("mode"))) {
        outState.mode = normalizeMode(obj.value(QLatin1String("mode")).toString());
    }
    if (obj.contains(QLatin1String("maskChar"))) {
        const QString ch = obj.value(QLatin1String("maskChar")).toString();
        outState.maskChar = AfterglowRender::isValidRedactionMaskScalar(ch) ? ch : kDefaultMaskChar;
    }
    if (obj.contains(QLatin1String("presets")) && obj.value(QLatin1String("presets")).isArray()) {
        QStringList rawPresets;
        for (const QJsonValue& item : obj.value(QLatin1String("presets")).toArray()) {
            if (item.isString()) {
                rawPresets.append(item.toString());
            }
        }
        outState.presets = normalizePresets(rawPresets);
    }
    if (obj.contains(QLatin1String("patterns")) && obj.value(QLatin1String("patterns")).isArray()) {
        outState.patterns.clear();
        for (const QJsonValue& item : obj.value(QLatin1String("patterns")).toArray()) {
            if (!item.isString()) {
                continue;
            }
            const QString pattern = item.toString();
            if (pattern.isEmpty() || !AfterglowRender::validateRedactionPattern(pattern).valid) {
                continue;
            }
            if (outState.patterns.size() >= AfterglowRender::MaxRedactionPatterns) {
                break;
            }
            outState.patterns.append(pattern);
        }
    }
    if (obj.contains(QLatin1String("redactTitles"))) {
        outState.redactTitles = obj.value(QLatin1String("redactTitles")).toBool(true);
    }
    if (obj.contains(QLatin1String("redactChrome"))) {
        outState.redactChrome = obj.value(QLatin1String("redactChrome")).toBool(true);
    }
    return true;
}

QJsonObject PrivacyPageController::toJson(const PrivacyConfigState& state)
{
    const PrivacyConfigState defaults;
    QJsonObject obj;
    if (state.enabled != defaults.enabled) {
        obj.insert(QLatin1String("enabled"), state.enabled);
    }
    if (state.mode != defaults.mode) {
        obj.insert(QLatin1String("mode"), state.mode);
    }
    if (state.maskChar != defaults.maskChar) {
        obj.insert(QLatin1String("maskChar"), state.maskChar);
    }
    if (state.presets != defaults.presets) {
        obj.insert(QLatin1String("presets"), QJsonArray::fromStringList(state.presets));
    }
    if (!state.patterns.isEmpty()) {
        obj.insert(QLatin1String("patterns"), QJsonArray::fromStringList(state.patterns));
    }
    if (state.redactTitles != defaults.redactTitles) {
        obj.insert(QLatin1String("redactTitles"), state.redactTitles);
    }
    if (state.redactChrome != defaults.redactChrome) {
        obj.insert(QLatin1String("redactChrome"), state.redactChrome);
    }
    return obj;
}

QString PrivacyPageController::normalizeMode(const QString& mode)
{
    const QString lower = mode.trimmed().toLower();
    if (lower == QLatin1String("blur") || lower == QLatin1String("mask") || lower == QLatin1String("block")) {
        return lower;
    }
    return QStringLiteral("block");
}

QStringList PrivacyPageController::normalizePresets(const QStringList& presets)
{
    QStringList seen;
    for (const QString& raw : presets) {
        const QString lower = raw.trimmed().toLower();
        if (AfterglowRender::isKnownRedactionPresetName(lower) && !seen.contains(lower)) {
            seen.append(lower);
        }
    }
    QStringList canonical;
    for (const QString& name : AfterglowRender::knownRedactionPresetNames()) {
        if (seen.contains(name)) {
            canonical.append(name);
        }
    }
    return canonical;
}

void PrivacyPageController::setPreset(const QString& name, bool enabled)
{
    PrivacyConfigState next = m_staged;
    if (enabled && !next.presets.contains(name)) {
        next.presets.append(name);
        next.presets = normalizePresets(next.presets);
    } else if (!enabled) {
        next.presets.removeAll(name);
    }
    setStaged(next);
}

void PrivacyPageController::setStaged(const PrivacyConfigState& next)
{
    if (m_staged == next) {
        updateDirty();
        return;
    }
    m_staged = next;
    updateDirty();
    Q_EMIT valuesChanged();
}

void PrivacyPageController::updateDirty()
{
    const bool nextDirty = !(m_staged == m_saved);
    if (m_dirty == nextDirty) {
        return;
    }
    m_dirty = nextDirty;
    Q_EMIT dirtyChanged();
}

void PrivacyPageController::revalidateDraft(bool draftTextChanged)
{
    const QString prevError = patternError();
    QString nextError;
    bool nextValid = false;
    if (m_staged.patterns.size() >= AfterglowRender::MaxRedactionPatterns) {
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
