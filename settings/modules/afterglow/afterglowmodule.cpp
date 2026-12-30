// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowmodule.h"

#include "afterglowcomposition.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleContext.h>

#include <QTimer>

#include <utility>

namespace Afterglow::ControlModule {

AfterglowModule::AfterglowModule(QObject* parent)
    : QObject(parent)
{
}

AfterglowModule::~AfterglowModule() = default;

void AfterglowModule::registerInto(PhosphorControl::ModuleContext& context)
{
    dropRefused();
    Entry entry;
    entry.composition = std::make_unique<AfterglowComposition>(context, nullptr);
    if (PhosphorControl::ApplicationController* app = context.application()) {
        const AfterglowComposition* composition = entry.composition.get();
        entry.applicationGone = connect(app, &QObject::destroyed, this, [this, composition](QObject* application) {
            dropApplication(composition, application);
        });
    }
    m_compositions.push_back(std::move(entry));
    QTimer::singleShot(0, this, [this] {
        dropRefused();
    });
}

void AfterglowModule::dropRefused()
{
    for (std::size_t i = m_compositions.size(); i-- > 0;) {
        if (!m_compositions[i].composition->isBound()) {
            disconnect(m_compositions[i].applicationGone);
            m_compositions.erase(m_compositions.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}

void AfterglowModule::dropApplication(const AfterglowComposition* composition, QObject* application)
{
    for (std::size_t i = 0; i < m_compositions.size(); ++i) {
        if (m_compositions[i].composition.get() == composition) {
            m_compositions[i].composition->detachFrom(application);
            disconnect(m_compositions[i].applicationGone);
            m_compositions.erase(m_compositions.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

} // namespace Afterglow::ControlModule
