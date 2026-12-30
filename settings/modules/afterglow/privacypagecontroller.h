// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ConfigPageController.h>

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>

namespace Afterglow::ControlModule {

class AfterglowSettings;

/// Controller for the Afterglow Privacy page (`afterglow:privacy`).
///
/// The page shows the settings of the group Privacy with properties of its own: a switch for each preset, and a list
/// of PCRE2 patterns with a check of each one. An entry of a list that Afterglow does not know stays in the file until
/// the user changes that entry.
class PrivacyPageController final : public PhosphorControl::ConfigPageController
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY valuesChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY valuesChanged)
    Q_PROPERTY(QString maskChar READ maskChar WRITE setMaskChar NOTIFY valuesChanged)
    Q_PROPERTY(bool presetUsername READ presetUsername WRITE setPresetUsername NOTIFY valuesChanged)
    Q_PROPERTY(bool presetHome READ presetHome WRITE setPresetHome NOTIFY valuesChanged)
    Q_PROPERTY(bool presetEmail READ presetEmail WRITE setPresetEmail NOTIFY valuesChanged)
    Q_PROPERTY(bool presetIp READ presetIp WRITE setPresetIp NOTIFY valuesChanged)
    Q_PROPERTY(bool presetTokens READ presetTokens WRITE setPresetTokens NOTIFY valuesChanged)
    Q_PROPERTY(bool redactTitles READ redactTitles WRITE setRedactTitles NOTIFY valuesChanged)
    Q_PROPERTY(bool redactChrome READ redactChrome WRITE setRedactChrome NOTIFY valuesChanged)
    Q_PROPERTY(QStringList patterns READ patterns NOTIFY valuesChanged)
    Q_PROPERTY(int patternCount READ patternCount NOTIFY valuesChanged)
    Q_PROPERTY(int maxPatterns READ maxPatterns CONSTANT)
    Q_PROPERTY(bool canAddPattern READ canAddPattern NOTIFY valuesChanged)

    Q_PROPERTY(bool enabledModified READ enabledModified NOTIFY valuesChanged)
    Q_PROPERTY(bool modeModified READ modeModified NOTIFY valuesChanged)
    Q_PROPERTY(bool maskCharModified READ maskCharModified NOTIFY valuesChanged)
    Q_PROPERTY(bool presetUsernameModified READ presetUsernameModified NOTIFY valuesChanged)
    Q_PROPERTY(bool presetHomeModified READ presetHomeModified NOTIFY valuesChanged)
    Q_PROPERTY(bool presetEmailModified READ presetEmailModified NOTIFY valuesChanged)
    Q_PROPERTY(bool presetIpModified READ presetIpModified NOTIFY valuesChanged)
    Q_PROPERTY(bool presetTokensModified READ presetTokensModified NOTIFY valuesChanged)
    Q_PROPERTY(bool redactTitlesModified READ redactTitlesModified NOTIFY valuesChanged)
    Q_PROPERTY(bool redactChromeModified READ redactChromeModified NOTIFY valuesChanged)

    Q_PROPERTY(QString draftPattern READ draftPattern WRITE setDraftPattern NOTIFY draftChanged)
    Q_PROPERTY(QString draftError READ draftError NOTIFY draftChanged)
    Q_PROPERTY(bool draftValid READ draftValid NOTIFY draftChanged)
    Q_PROPERTY(QString patternError READ patternError NOTIFY patternErrorChanged)

public:
    explicit PrivacyPageController(const QString& id, AfterglowSettings& settings, QObject* parent = nullptr);

    [[nodiscard]] bool enabled() const;
    void setEnabled(bool enabled);

    [[nodiscard]] QString mode() const;
    void setMode(const QString& mode);

    [[nodiscard]] QString maskChar() const;
    void setMaskChar(const QString& maskChar);

    [[nodiscard]] bool presetUsername() const;
    void setPresetUsername(bool enabled);

    [[nodiscard]] bool presetHome() const;
    void setPresetHome(bool enabled);

    [[nodiscard]] bool presetEmail() const;
    void setPresetEmail(bool enabled);

    [[nodiscard]] bool presetIp() const;
    void setPresetIp(bool enabled);

    [[nodiscard]] bool presetTokens() const;
    void setPresetTokens(bool enabled);

    [[nodiscard]] bool redactTitles() const;
    void setRedactTitles(bool enabled);

    [[nodiscard]] bool redactChrome() const;
    void setRedactChrome(bool enabled);

    [[nodiscard]] QStringList patterns() const;
    [[nodiscard]] int patternCount() const;
    [[nodiscard]] int maxPatterns() const noexcept;
    [[nodiscard]] bool canAddPattern() const;

    [[nodiscard]] bool enabledModified() const;
    [[nodiscard]] bool modeModified() const;
    [[nodiscard]] bool maskCharModified() const;
    [[nodiscard]] bool presetUsernameModified() const;
    [[nodiscard]] bool presetHomeModified() const;
    [[nodiscard]] bool presetEmailModified() const;
    [[nodiscard]] bool presetIpModified() const;
    [[nodiscard]] bool presetTokensModified() const;
    [[nodiscard]] bool redactTitlesModified() const;
    [[nodiscard]] bool redactChromeModified() const;

    [[nodiscard]] QString draftPattern() const;
    void setDraftPattern(const QString& pattern);
    [[nodiscard]] QString draftError() const;
    [[nodiscard]] bool draftValid() const noexcept;
    [[nodiscard]] QString patternError() const;

    /// Returns true when @p maskChar is a single valid visible mask scalar.
    Q_INVOKABLE [[nodiscard]] bool isValidMaskChar(const QString& maskChar) const;
    /// Validates @p pattern as a PCRE2 regular expression. Returns empty when valid.
    Q_INVOKABLE [[nodiscard]] QString validatePattern(const QString& pattern) const;
    /// Validates and appends @p pattern to the staged list (up to maxPatterns).
    Q_INVOKABLE bool addPattern(const QString& pattern);
    /// Validates and replaces the pattern at @p index.
    Q_INVOKABLE bool updatePattern(int index, const QString& pattern);
    /// Removes the staged pattern at @p index.
    Q_INVOKABLE void removePattern(int index);
    /// Reports or clears an inline edit error for the pattern row at @p index.
    Q_INVOKABLE void setRowEditError(int index, const QString& error);
    /// Resets one setting field to its built-in default.
    Q_INVOKABLE void resetField(const QString& field);

    void apply() override;
    void discard() override;
    void resetToDefaults() override;

Q_SIGNALS:
    void valuesChanged();
    void draftChanged();
    void patternErrorChanged();
    void inlineEditsReset();

private:
    [[nodiscard]] QVariant setting(const char* key) const;
    [[nodiscard]] bool isDefault(const char* key) const;
    [[nodiscard]] bool hasPreset(const QString& name) const;
    void setPreset(const QString& name, bool enabled);
    void takeChange();
    void endInlineEdits();
    void clearRowEditErrors();
    void revalidateDraft(bool draftTextChanged = false);

    AfterglowSettings& m_settings;
    QVariantList m_shownPatterns;
    QString m_draftPattern;
    QString m_draftError;
    QMap<int, QString> m_rowEditErrors;
    bool m_draftValid = false;
};

} // namespace Afterglow::ControlModule
