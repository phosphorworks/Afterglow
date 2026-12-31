// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QHash>
#include <QPointer>
#include <QString>

namespace PhosphorControl {
class ApplicationController;
class ModuleContext;
class PageController;
}

namespace Afterglow::ControlModule {

/// Owns the settings and the page controllers registered by the `afterglow`
/// Facet control module for one host ApplicationController.
class AfterglowComposition final : public QObject
{
    Q_OBJECT

public:
    explicit AfterglowComposition(PhosphorControl::ModuleContext& context, QObject* parent = nullptr);
    ~AfterglowComposition() override;

    [[nodiscard]] bool isBound() const;
    void detachFrom(QObject* application);

private:
    QPointer<PhosphorControl::ApplicationController> m_app;
    /// The pages by the IDs that they have in the settings app.
    QHash<QString, PhosphorControl::PageController*> m_pages;
};

} // namespace Afterglow::ControlModule
