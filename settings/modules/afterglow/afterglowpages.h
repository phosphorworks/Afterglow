// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ConfigPageController.h>

#include <QList>
#include <QString>
#include <QStringList>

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
class AfterglowPageController final : public PhosphorControl::ConfigPageController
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

} // namespace Afterglow::ControlModule
