// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QCoreApplication>
#include <QTranslator>

/// A catalog for the texts of one context, while it lives. As in Polish, 2 to 4 have a form of their own:
/// "%n panes" becomes "few: %n panes" or "many: %n panes". A text that gets its number in another way, such
/// as "%1 panes", stays as it is. Only a text that is made later has the forms.
class PluralForms : public QTranslator
{
public:
    /// The context of a QML file is its name without the suffix.
    explicit PluralForms(const QByteArray& context)
        : m_context(context)
    {
        QCoreApplication::installTranslator(this);
    }

    ~PluralForms() override
    {
        QCoreApplication::removeTranslator(this);
    }

    QString translate(const char* context, const char* sourceText, const char*, int n) const override
    {
        const QString source = QString::fromUtf8(sourceText);
        if (m_context != context || !source.contains(QLatin1String("%n"))) {
            return {};
        }
        return (n >= 2 && n <= 4 ? QStringLiteral("few: ") : QStringLiteral("many: ")) + source;
    }

    bool isEmpty() const override
    {
        return false;
    }

private:
    QByteArray m_context;
};
