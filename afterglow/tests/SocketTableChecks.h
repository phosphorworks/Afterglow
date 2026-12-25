// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/IpcAccess.h>
#include <PhosphorIpc/IpcRouter.h>

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>

namespace Afterglow::SocketTableChecks {

/// The names in @p list of the schema, each with the names of its arguments:
/// "split", "split(pane)". One set for the overloads of a name.
inline QSet<QString> schemaPaths(const QJsonObject& schema, QLatin1StringView list)
{
    QSet<QString> paths;
    for (const QJsonValue& value : schema.value(list).toArray()) {
        const QString name = value.toObject().value(QLatin1String("name")).toString();
        paths.insert(name);
        for (const QJsonValue& param : value.toObject().value(QLatin1String("params")).toArray())
            paths.insert(QStringLiteral("%1(%2)").arg(name, param.toObject().value(QLatin1String("name")).toString()));
    }
    return paths;
}

/// The entries of @p table that the schema does not have: a call, an event or
/// an argument that has another name now.
template<typename Info>
QStringList staleEntries(const QList<Info>& table, const QSet<QString>& schema)
{
    QStringList stale;
    for (const Info& info : table) {
        if (!schema.contains(info.name))
            stale << info.name;
        for (const PhosphorIpc::IpcArgumentInfo& argument : info.arguments) {
            const QString path = QStringLiteral("%1(%2)").arg(info.name, argument.name);
            if (!schema.contains(path))
                stale << path;
        }
    }
    return stale;
}

/// Each target of @p router has a description for each call, event, argument
/// and declared result, and describes nothing that is not there
/// (SocketTables). A call that answers later declares no result.
inline void expectDescribed(const PhosphorIpc::IpcRouter& router)
{
    EXPECT_EQ(router.withoutDescription(), QStringList());
    const QStringList targets = router.listTargets();
    for (const QString& target : targets) {
        SCOPED_TRACE(target.toStdString());
        const QJsonObject schema = router.schemaFor(target);
        EXPECT_EQ(staleEntries(router.functionInfo(target), schemaPaths(schema, QLatin1StringView("functions"))),
                  QStringList());
        EXPECT_EQ(staleEntries(router.eventInfo(target), schemaPaths(schema, QLatin1StringView("signals"))),
                  QStringList());
        for (const QJsonValue& value : schema.value(QLatin1String("functions")).toArray()) {
            const QJsonObject function = value.toObject();
            const QJsonObject returns = function.value(QLatin1String("returns")).toObject();
            EXPECT_TRUE(returns.isEmpty() || !returns.value(QLatin1String("description")).toString().isEmpty())
                << "the result of " << qPrintable(function.value(QLatin1String("name")).toString());
        }
    }
}

} // namespace Afterglow::SocketTableChecks
