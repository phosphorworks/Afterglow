// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

namespace PhosphorControl {
class ApplicationController;
class ModuleContext;
}

namespace Afterglow::ControlModule {

class AfterglowConfigStore;
class PrivacyPageController;

/// Owns the config store and page controllers registered by the `afterglow`
/// Facet control module for one host ApplicationController.
class AfterglowComposition final : public QObject
{
    Q_OBJECT

public:
    explicit AfterglowComposition(PhosphorControl::ModuleContext& context, QObject* parent = nullptr);
    ~AfterglowComposition() override;

    [[nodiscard]] static QString privacyPageId();
    [[nodiscard]] bool isBound() const;
    void detachFrom(QObject* application);

private:
    QPointer<PhosphorControl::ApplicationController> m_app;
    QString m_privacyScopedId;
    AfterglowConfigStore* m_store = nullptr;
    PrivacyPageController* m_privacy = nullptr;
};

} // namespace Afterglow::ControlModule
