// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/PageController.h>

#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QString>
#include <QStringList>

namespace Afterglow::ControlModule {

class AfterglowConfigStore;

/// Controller for the Afterglow Privacy page (`afterglow:privacy`).
///
/// Stages all persistent `Privacy.*` settings from Afterglow's `config.json`:
/// `enabled`, `mode` (`block`, `blur`, `mask`), `maskChar`, `presets`
/// (`username`, `home`, `email`, `ip`, `tokens`), `patterns` (up to 256 PCRE2
/// regular expressions with live syntax validation), `redactTitles`, and
/// `redactChrome`.
class PrivacyPageController final : public PhosphorControl::PageController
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
    explicit PrivacyPageController(const QString& id, AfterglowConfigStore* store, QObject* parent = nullptr);

    [[nodiscard]] bool enabled() const noexcept;
    void setEnabled(bool enabled);

    [[nodiscard]] QString mode() const;
    void setMode(const QString& mode);

    [[nodiscard]] QString maskChar() const;
    void setMaskChar(const QString& maskChar);

    [[nodiscard]] bool presetUsername() const noexcept;
    void setPresetUsername(bool enabled);

    [[nodiscard]] bool presetHome() const noexcept;
    void setPresetHome(bool enabled);

    [[nodiscard]] bool presetEmail() const noexcept;
    void setPresetEmail(bool enabled);

    [[nodiscard]] bool presetIp() const noexcept;
    void setPresetIp(bool enabled);

    [[nodiscard]] bool presetTokens() const noexcept;
    void setPresetTokens(bool enabled);

    [[nodiscard]] bool redactTitles() const noexcept;
    void setRedactTitles(bool enabled);

    [[nodiscard]] bool redactChrome() const noexcept;
    void setRedactChrome(bool enabled);

    [[nodiscard]] QStringList patterns() const;
    [[nodiscard]] int patternCount() const noexcept;
    [[nodiscard]] int maxPatterns() const noexcept;
    [[nodiscard]] bool canAddPattern() const noexcept;

    [[nodiscard]] bool enabledModified() const noexcept;
    [[nodiscard]] bool modeModified() const noexcept;
    [[nodiscard]] bool maskCharModified() const noexcept;
    [[nodiscard]] bool presetUsernameModified() const noexcept;
    [[nodiscard]] bool presetHomeModified() const noexcept;
    [[nodiscard]] bool presetEmailModified() const noexcept;
    [[nodiscard]] bool presetIpModified() const noexcept;
    [[nodiscard]] bool presetTokensModified() const noexcept;
    [[nodiscard]] bool redactTitlesModified() const noexcept;
    [[nodiscard]] bool redactChromeModified() const noexcept;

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

    [[nodiscard]] bool isDirty() const override;
    [[nodiscard]] bool supportsReset() const override;

public Q_SLOTS:
    void apply() override;
    void discard() override;
    void resetToDefaults() override;

Q_SIGNALS:
    void valuesChanged();
    void draftChanged();
    void patternErrorChanged();
    void inlineEditsReset();

private:
    struct PrivacyConfigState
    {
        bool enabled = false;
        QString mode = QStringLiteral("block");
        QString maskChar = QStringLiteral("\u2022");
        QStringList presets;
        QStringList patterns;
        bool redactTitles = true;
        bool redactChrome = true;

        PrivacyConfigState();
        bool operator==(const PrivacyConfigState& other) const = default;
    };

    [[nodiscard]] bool loadFromStore(PrivacyConfigState& outState, QString& errorOut) const;
    [[nodiscard]] static QJsonObject toJson(const PrivacyConfigState& state);
    [[nodiscard]] static QString normalizeMode(const QString& mode);
    [[nodiscard]] static QStringList normalizePresets(const QStringList& presets);
    void setPreset(const QString& name, bool enabled);
    void setStaged(const PrivacyConfigState& next);
    void updateDirty();
    void clearRowEditErrors();
    void revalidateDraft(bool draftTextChanged = false);

    QPointer<AfterglowConfigStore> m_store;
    PrivacyConfigState m_saved;
    PrivacyConfigState m_staged;
    QString m_draftPattern;
    QString m_draftError;
    QMap<int, QString> m_rowEditErrors;
    bool m_draftValid = false;
    bool m_dirty = false;
};

} // namespace Afterglow::ControlModule
