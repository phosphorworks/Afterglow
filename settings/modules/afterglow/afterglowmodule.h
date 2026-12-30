// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ControlModule.h>

#include <QObject>

#include <memory>
#include <vector>

namespace Afterglow::ControlModule {

class AfterglowComposition;

/// The `afterglow` control module plugin loaded by a PhosphorControl ModuleHost
/// (Facet) from the `control` seam.
class AfterglowModule final : public QObject, public PhosphorControl::IControlModule
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PhosphorControlModule_iid FILE "module_metadata.json")
    Q_INTERFACES(PhosphorControl::IControlModule)

public:
    explicit AfterglowModule(QObject* parent = nullptr);
    ~AfterglowModule() override;

    void registerInto(PhosphorControl::ModuleContext& context) override;

private:
    struct Entry
    {
        std::unique_ptr<AfterglowComposition> composition;
        QMetaObject::Connection applicationGone;
    };

    void dropRefused();
    void dropApplication(const AfterglowComposition* composition, QObject* application);

    std::vector<Entry> m_compositions;
};

} // namespace Afterglow::ControlModule
