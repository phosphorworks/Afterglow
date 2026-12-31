// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowcomposition.h"

#include "afterglowmodulelogging.h"
#include "afterglowpages.h"
#include "afterglowsettings.h"
#include "configschema.h"
#include "privacypagecontroller.h"

#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleContext.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QDir>
#include <QUrl>

#include <algorithm>
#include <memory>
#include <utility>

namespace Afterglow::ControlModule {

Q_LOGGING_CATEGORY(lcAfterglowControlModule, "afterglow.control.module")

namespace {

QUrl qmlSource(const char* file)
{
    return QUrl(QStringLiteral("qrc:/qt/qml/org/phosphor/afterglow/controlmodule/qml/") + QLatin1String(file));
}

QString configPath()
{
    return QDir(PhosphorPaths::appConfigDirFor(QStringLiteral(AFTERGLOW_APP_DIRECTORY_NAME)))
        .filePath(QStringLiteral("config.json"));
}

} // namespace

AfterglowComposition::AfterglowComposition(PhosphorControl::ModuleContext& context, QObject* parent)
    : QObject(parent)
    , m_app(context.application())
{
    PhosphorConfig::IBackend* backend = context.configBackend(configPath(), [](const QString& path) {
        return std::make_unique<PhosphorConfig::JsonBackend>(path);
    });
    auto* json = dynamic_cast<PhosphorConfig::JsonBackend*>(backend);
    if (json == nullptr) {
        qCWarning(lcAfterglowControlModule)
            << "Host provided no JsonBackend for Afterglow config, skipping module registration";
        return;
    }

    auto schema = readConfigSchema(builtInConfigSchemaPath());
    if (!schema) {
        qCWarning(lcAfterglowControlModule).noquote()
            << "No schema of the Afterglow settings, skipping module registration:" << schema.error();
        return;
    }
    auto* settings = new AfterglowSettings(*json, *std::move(schema), this);
    context.registerNotice(settings->notice());

    const auto add = [&](const QString& id, PhosphorControl::PageController* page, const char* file) {
        m_pages.insert(page->id(), page);
        context.registerPage(id, page, qmlSource(file));
    };
    for (const PageData& page : afterglowPages()) {
        if (page.id == QLatin1String("font")) {
            add(page.id, new FontPageController(context.pageId(page.id), *settings, page.entries, this),
                "FontPage.qml");
        } else if (page.id == QLatin1String("colors")) {
            add(page.id, new ColorsPageController(context.pageId(page.id), *settings, page.entries, this),
                "ColorsPage.qml");
        } else if (page.id == QLatin1String("window")) {
            add(page.id, new AfterglowPageController(context.pageId(page.id), *settings, page.entries, this),
                "WindowPage.qml");
        } else if (page.id == QLatin1String("behavior")) {
            add(page.id,
                new BehaviorPageController(context.pageId(page.id), *settings, shownEntries(page, context.moduleIds()),
                                           this),
                "BehaviorPage.qml");
        } else if (page.id == QLatin1String("mouse")) {
            add(page.id,
                new AfterglowPageController(context.pageId(page.id), *settings, shownEntries(page, context.moduleIds()),
                                            this),
                "MousePage.qml");
        } else if (page.id == QLatin1String("permissions")) {
            add(page.id,
                new AfterglowPageController(context.pageId(page.id), *settings, shownEntries(page, context.moduleIds()),
                                            this),
                "PermissionsPage.qml");
        } else if (page.id == QLatin1String("effects")) {
            add(page.id,
                new EffectsPageController(context.pageId(page.id), *settings, shownEntries(page, context.moduleIds()),
                                          this),
                "EffectsPage.qml");
        } else if (page.id == QLatin1String("sessions")) {
            add(page.id, new AfterglowPageController(context.pageId(page.id), *settings, page.entries, this),
                "SessionsPage.qml");
        } else if (page.id == QLatin1String("quick-terminal")) {
            add(page.id,
                new AfterglowPageController(context.pageId(page.id), *settings, shownEntries(page, context.moduleIds()),
                                            this),
                "QuickTerminalPage.qml");
        }
    }
    const QString privacy = QStringLiteral("privacy");
    add(privacy, new PrivacyPageController(context.pageId(privacy), *settings, this), "PrivacyPage.qml");
}

AfterglowComposition::~AfterglowComposition() = default;

bool AfterglowComposition::isBound() const
{
    return m_app && !m_pages.isEmpty() && std::ranges::all_of(m_pages.asKeyValueRange(), [this](const auto& page) {
               return m_app->registry()->controller(page.first) == page.second;
           });
}

void AfterglowComposition::detachFrom(QObject* application)
{
    QObject::disconnect(this, nullptr, application, nullptr);
    const QList<QObject*> children = findChildren<QObject*>();
    for (QObject* child : children) {
        QObject::disconnect(child, nullptr, application, nullptr);
    }
}

} // namespace Afterglow::ControlModule
