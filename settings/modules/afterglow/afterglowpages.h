// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ConfigPageController.h>

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace Afterglow::ControlModule {

class AfterglowSettings;

/// One page of the module, as data.
struct PageData
{
    QString id;
    /// The settings of the page, with the anchor and the section of each one.
    QList<PhosphorControl::ConfigEntry> entries;
};

/// The pages in the order of the sidebar. The page "privacy" is not one of them: it has a controller of its own.
[[nodiscard]] const QList<PageData>& afterglowPages();

/// Whether a reset of a page leaves @p setting as it is. The packages, their options and their sources are choices and
/// approvals of the user, and no default can stand in for them.
/// They are the section "packages" of their own, so a reset of the section "scripts" leaves them too. resetSection() of
/// "packages" resets all of them, so no page offers it.
[[nodiscard]] bool isKeptOnReset(const PhosphorControl::ConfigKey& setting);

/// The anchor of a setting: `fontFamily` for Font.family. So each one is unique in the module.
[[nodiscard]] QString anchorOf(const QString& group, const QString& key);

/// A page of Afterglow. It binds `values`, and asks meta() for the ranges and the choices.
class AfterglowPageController : public PhosphorControl::ConfigPageController
{
    Q_OBJECT
    /// The anchors of the settings that do not have their default, for the reset button of a row.
    Q_PROPERTY(QStringList customized READ customized NOTIFY changed)

public:
    AfterglowPageController(const QString& id, AfterglowSettings& settings,
                            const QList<PhosphorControl::ConfigEntry>& entries, QObject* parent = nullptr);

    [[nodiscard]] QStringList customized() const;

    void apply() override;
    /// Leaves each setting of isKeptOnReset() as it is.
    void resetToDefaults() override;

private:
    AfterglowSettings& m_settings;
};

/// The page of the fonts.
class FontPageController final : public AfterglowPageController
{
    Q_OBJECT

public:
    using AfterglowPageController::AfterglowPageController;

    /// The characters of @p text, a key of Font.symbolMap, in one spelling. Empty when Afterglow does not read it.
    [[nodiscard]] Q_INVOKABLE QString characterRanges(const QString& text) const;

    /// What @p code, an entry of Font.features, says: `name`, `isOn` and `isForAllText`. Empty when Afterglow does not
    /// read it.
    [[nodiscard]] Q_INVOKABLE QVariantMap fontFeature(const QString& code) const;

    /// The installed families that Afterglow can draw in each size. That is every scalable font, also a color emoji
    /// font, but no font of the settings app itself. With @p isForText only the ones with the letters A to Z, which
    /// symbol and emoji fonts do not have.
    [[nodiscard]] Q_INVOKABLE QStringList drawableFonts(bool isForText) const;
};

} // namespace Afterglow::ControlModule
