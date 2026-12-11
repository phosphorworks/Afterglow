// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "scripting/ScriptNames.h"

#include <QByteArray>
#include <QString>

#include <cstdio>
#include <iostream>
#include <string>

/// The text of the commands that run with no Afterglow, as afterglow pkg and
/// afterglow profile: what they print and what they ask.
namespace Afterglow::CommandText {

/// @p text with each control character as '?': a path can hold any.
inline QByteArray shown(QString text)
{
    for (QChar& c : text)
        if (unprintable(c))
            c = QLatin1Char('?');
    return text.toLocal8Bit();
}

/// @p line and a line break on stdout.
inline void print(const QString& line)
{
    std::fputs(shown(line).constData(), stdout);
    std::fputc('\n', stdout);
}

/// Asks @p question on stderr and reads the answer from stdin. True only for
/// y or yes, in any case and with spaces around it.
inline bool ask(const QString& question)
{
    std::fprintf(stderr, "%s [y/N] ", shown(question).constData());
    std::fflush(stderr);
    std::string line;
    if (!std::getline(std::cin, line))
        return false;
    const QString answer = QString::fromLocal8Bit(line).trimmed().toLower();
    return answer == QLatin1String("y") || answer == QLatin1String("yes");
}

} // namespace Afterglow::CommandText
