// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "afterglowcomposition.h"

#include "afterglowmodulelogging.h"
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

QString AfterglowComposition::privacyPageId()
{
    return QStringLiteral("privacy");
}

AfterglowComposition::AfterglowComposition(PhosphorControl::ModuleContext& context, QObject* parent)
    : QObject(parent)
    , m_app(context.application())
    , m_privacyScopedId(context.pageId(privacyPageId()))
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
    m_privacy = new PrivacyPageController(m_privacyScopedId, *settings, this);

    context.registerNotice(settings->notice());
    context.registerPage(privacyPageId(), m_privacy, qmlSource("PrivacyPage.qml"));
}

AfterglowComposition::~AfterglowComposition() = default;

bool AfterglowComposition::isBound() const
{
    return m_app && m_privacy != nullptr && m_app->registry()->controller(m_privacyScopedId) == m_privacy;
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
