// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "OverlaySpec.h"
#include "ScriptNames.h"

#include <AfterglowVt/Unicode.h>

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Afterglow {

namespace {

constexpr std::pair<const char*, OverlaySpec::Position> Positions[] = {
    {"center", OverlaySpec::Position::Center},
    {"top", OverlaySpec::Position::Top},
    {"bottom", OverlaySpec::Position::Bottom},
    {"left", OverlaySpec::Position::Left},
    {"right", OverlaySpec::Position::Right},
    {"top-left", OverlaySpec::Position::TopLeft},
    {"top-right", OverlaySpec::Position::TopRight},
    {"bottom-left", OverlaySpec::Position::BottomLeft},
    {"bottom-right", OverlaySpec::Position::BottomRight},
};

/// Cells as an integer, or a percentage as a string: "80%". JSON integers and
/// Luau whole numbers arrive as qlonglong, other numbers as double.
std::optional<OverlaySpec::Extent> extent(const QVariant& v)
{
    if (v.typeId() == QMetaType::QString) {
        // 1 to 100, written as such: no sign, no leading zero, nothing after.
        static const QRegularExpression Percent(QStringLiteral("\\A(100|[1-9][0-9]?)%\\z"));
        const QRegularExpressionMatch match = Percent.match(v.toString());
        if (!match.hasMatch())
            return std::nullopt;
        return OverlaySpec::Extent{match.captured(1).toInt(), true};
    }
    switch (v.typeId()) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double:
    case QMetaType::Float:
        break;
    default:
        return std::nullopt;
    }
    const double cells = v.toDouble();
    if (!std::isfinite(cells) || cells != std::floor(cells) || cells < 1 || cells > OverlaySpec::MaxCells)
        return std::nullopt;
    return OverlaySpec::Extent{int(cells), false};
}

} // namespace

OverlaySpec::Placement OverlaySpec::place(int cols, int rows) const
{
    cols = std::max(1, cols);
    rows = std::max(1, rows);
    auto along = [](const std::optional<Extent>& size, const std::optional<Extent>& most, int whole) {
        auto cells = [whole](const Extent& extent) {
            return extent.percent ? int(qint64(whole) * extent.value / 100) : extent.value;
        };
        const int wanted = size ? cells(*size) : whole;
        return most ? std::min(wanted, cells(*most)) : wanted;
    };
    // The program's least grid, and the border's cell on each side, when
    // the host has room for both.
    const bool border = framed() && cols >= 4 && rows >= 3;
    const int edge = border ? 1 : 0;
    const int w = std::clamp(along(width, maxWidth, cols), std::min(cols, 2 + 2 * edge), cols);
    // A fit height: the rows of the lines, each wrapped at the width inside
    // the border, as a pager or cat shows them.
    std::optional<Extent> tall = height;
    if (fitLines) {
        const qint64 inside = std::max(1, w - 2 * edge);
        qint64 count = 2 * edge;
        for (const int cells : *fitLines) {
            count += std::max<qint64>(1, (cells + inside - 1) / inside);
            if (count >= MaxCells)
                break;
        }
        tall = Extent{int(std::min<qint64>(count, MaxCells)), false};
    }
    const int h = std::clamp(along(tall, maxHeight, rows), 1 + 2 * edge, rows);
    int x = (cols - w) / 2;
    int y = (rows - h) / 2;
    switch (position) {
    case Position::Center:
        break;
    case Position::Top:
        y = 0;
        break;
    case Position::Bottom:
        y = rows - h;
        break;
    case Position::Left:
        x = 0;
        break;
    case Position::Right:
        x = cols - w;
        break;
    case Position::TopLeft:
        x = 0, y = 0;
        break;
    case Position::TopRight:
        x = cols - w, y = 0;
        break;
    case Position::BottomLeft:
        x = 0, y = rows - h;
        break;
    case Position::BottomRight:
        x = cols - w, y = rows - h;
        break;
    }
    return {QRect(x + edge, y + edge, w - 2 * edge, h - 2 * edge), border};
}

int OverlaySpec::edgeTextCells(QStringView text)
{
    // As the renderer lays out the title and the footer: a cluster takes 1
    // or 2 cells, VS16 widens it, and a zero-width character that starts no
    // cluster takes none.
    namespace Unicode = AfterglowVt::Unicode;
    Unicode::GraphemeSegmenter segmenter;
    int cells = 0;
    int last = 0;
    char32_t first = 0;
    bool any = false;
    for (const char32_t cp : text.toUcs4()) {
        if (cp < 0x20 || (cp >= 0x7F && cp < 0xA0))
            continue;
        const Unicode::Props props = Unicode::props(cp);
        if (segmenter.breaksBefore(props) || !any) {
            if (props.width == 0)
                continue;
            any = true;
            first = cp;
            last = std::clamp(int(props.width), 1, 2);
            cells += last;
        } else if (cp == Unicode::VariationSelector16 && last == 1 && Unicode::props(first).widensWithVs16) {
            last = 2;
            ++cells;
        }
    }
    return cells;
}

QSize OverlaySpec::textSize(QStringView text, QList<int>* lines)
{
    namespace Unicode = AfterglowVt::Unicode;
    const QList<uint> points = text.toUcs4();
    int widest = 0;
    int column = 0;
    int count = 0;
    // The widest that the line under way was: a carriage return or a
    // backspace moves the column back, as on a terminal.
    int lineWidest = 0;
    auto endLine = [&] {
        lineWidest = std::max(lineWidest, column);
        widest = std::max(widest, lineWidest);
        if (lines && count < MaxCells)
            lines->append(lineWidest);
        ++count;
        lineWidest = 0;
    };
    // Whether the line under way has a character yet: a break at the end
    // of the text starts no new line.
    bool started = false;
    Unicode::GraphemeSegmenter clusters;
    // The first character of the cluster under way, and its cells now.
    Unicode::Props base;
    int baseWidth = 0;
    for (qsizetype i = 0; i < points.size(); ++i) {
        const char32_t cp = points[i];
        if (cp == U'\n') {
            endLine();
            column = 0;
            started = false;
            clusters.reset();
            continue;
        }
        // A control character that ends a sequence, or acts in its place.
        auto control = [&points](qsizetype at) {
            return at < points.size() && points[at] < 0x20;
        };
        if (cp == 0x1B && i + 1 < points.size() && !control(i + 1)) {
            // A terminal shows none of an escape sequence: CSI ends at its
            // final byte, a string (OSC, DCS, APC, PM, SOS) at BEL or ST,
            // and any other escape at its final byte after its intermediate
            // bytes, such as ESC ( B. A control character ends an escape or
            // a CSI and still acts. A line break ends a string too.
            const char32_t kind = points[++i];
            if (kind == U'[') {
                while (i + 1 < points.size() && !control(i + 1) && !(points[i + 1] >= 0x40 && points[i + 1] <= 0x7E))
                    ++i;
                if (i + 1 < points.size() && !control(i + 1))
                    ++i;
            } else if (kind == U']' || kind == U'P' || kind == U'_' || kind == U'^' || kind == U'X') {
                while (i + 1 < points.size() && points[i + 1] != 0x07 && points[i + 1] != U'\n'
                       && !(points[i + 1] == 0x1B && i + 2 < points.size() && points[i + 2] == U'\\'))
                    ++i;
                if (i + 1 < points.size() && points[i + 1] == 0x07)
                    ++i;
                else if (i + 1 < points.size() && points[i + 1] == 0x1B)
                    i += 2;
            } else if (kind >= 0x20 && kind <= 0x2F) {
                while (i + 1 < points.size() && points[i + 1] >= 0x20 && points[i + 1] <= 0x2F)
                    ++i;
                if (i + 1 < points.size() && points[i + 1] >= 0x30 && points[i + 1] <= 0x7E)
                    ++i;
            }
            clusters.reset();
            continue;
        }
        if (cp == U'\t') {
            started = true;
            column = (column / 8 + 1) * 8;
            clusters.reset();
            continue;
        }
        // A carriage return goes back to the start of the line, and a
        // backspace one cell back. The other controls take no cells.
        if (cp == U'\r' || cp == 0x08) {
            lineWidest = std::max(lineWidest, column);
            column = cp == U'\r' ? 0 : std::max(0, column - 1);
            clusters.reset();
            continue;
        }
        if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F))
            continue;
        started = true;
        const Unicode::Props props = Unicode::props(cp);
        if (clusters.breaksBefore(props)) {
            base = props;
            baseWidth = props.width;
            column += baseWidth;
        } else if (cp == Unicode::VariationSelector16 && base.widensWithVs16 && baseWidth == 1) {
            baseWidth = 2;
            ++column;
        } else if (cp == Unicode::VariationSelector15 && base.narrowsWithVs15 && baseWidth == 2) {
            baseWidth = 1;
            --column;
        }
    }
    if (started)
        endLine();
    return {widest, count};
}

QString EnvironmentOverrides::read(const QVariant& value, QVariantMap& env)
{
    env.clear();
    if (!value.isValid() || value.isNull())
        return {};
    if (value.typeId() == QMetaType::QVariantList && value.toList().isEmpty())
        return {};
    if (value.typeId() != QMetaType::QVariantMap)
        return QStringLiteral("env must be an object");
    const QVariantMap variables = value.toMap();
    if (variables.size() > MaxVariables)
        return QStringLiteral("env sets at most %1 variables").arg(MaxVariables);
    qsizetype bytes = 0;
    for (auto it = variables.cbegin(); it != variables.cend(); ++it) {
        const QVariant& v = it.value();
        bytes += it.key().toUtf8().size() + v.toString().toUtf8().size();
        if (it.key().isEmpty() || it.key().contains(QLatin1Char('=')) || it.key().contains(QChar::Null)
            || !((v.typeId() == QMetaType::QString && !v.toString().contains(QChar::Null))
                 || (v.typeId() == QMetaType::Bool && !v.toBool())))
            return QStringLiteral("env needs valid variable names and string values or false to remove");
    }
    if (bytes > MaxBytes)
        return QStringLiteral("env is over %1 KiB of names and values").arg(MaxBytes >> 10);
    env = variables;
    return {};
}

std::optional<OverlaySpec> OverlaySpec::read(const QStringList& argv, const QVariantMap& options, QString* error)
{
    auto refuse = [error](const QString& message) -> std::optional<OverlaySpec> {
        if (error)
            *error = message;
        return std::nullopt;
    };
    auto option = [&options](const char* key) {
        return options.value(QLatin1String(key));
    };
    auto given = [](const QVariant& v) {
        return v.isValid() && !v.isNull();
    };
    OverlaySpec spec;
    if (argv.isEmpty() || argv.size() > MaxArguments)
        return refuse(QStringLiteral("An overlay needs an argv list of 1 to %1 strings").arg(MaxArguments));
    for (const QString& arg : argv) {
        if (arg.size() > MaxArgument || arg.contains(QChar::Null))
            return refuse(
                QStringLiteral("A command argument is over %1 characters or has a NUL character").arg(MaxArgument));
    }
    if (argv.first().isEmpty())
        return refuse(QStringLiteral("An overlay needs a program to run"));
    spec.argv = argv;
    for (auto it = options.cbegin(); it != options.cend(); ++it) {
        static const QStringList Known = {
            QStringLiteral("stdin"),  QStringLiteral("capture"),   QStringLiteral("cwd"),
            QStringLiteral("env"),    QStringLiteral("title"),     QStringLiteral("width"),
            QStringLiteral("height"), QStringLiteral("position"),  QStringLiteral("border"),
            QStringLiteral("footer"), QStringLiteral("max_width"), QStringLiteral("max_height")};
        if (!Known.contains(it.key()))
            return refuse(QStringLiteral("Unknown overlay option %1").arg(it.key()));
    }
    for (const char* key : {"stdin", "capture", "cwd", "title", "footer"}) {
        const QVariant v = option(key);
        if (given(v) && v.typeId() != QMetaType::QString)
            return refuse(QStringLiteral("The overlay option %1 must be a string").arg(QLatin1String(key)));
    }
    // The text as the script or the client gave it, for a fit.
    QString inputText;
    if (const QVariant input = option("stdin"); given(input)) {
        inputText = input.toString();
        QByteArray bytes = inputText.toUtf8();
        if (bytes.size() > MaxInput)
            return refuse(QStringLiteral("The overlay's stdin is over %1 MiB").arg(MaxInput >> 20));
        spec.input = std::move(bytes);
    }
    // Left out, the program's stdout; an empty string is no choice.
    if (const QVariant capture = option("capture"); !given(capture) || capture.toString() == QLatin1String("stdout"))
        spec.capture = Capture::Stdout;
    else if (capture.toString() == QLatin1String("file"))
        spec.capture = Capture::File;
    else if (capture.toString() == QLatin1String("none"))
        spec.capture = Capture::None;
    else
        return refuse(QStringLiteral("capture must be stdout, file or none"));
    // A relative path has no directory to start from: the window's own
    // directory means nothing to the script or the client.
    spec.cwd = option("cwd").toString();
    if (spec.cwd.contains(QChar::Null))
        return refuse(QStringLiteral("cwd must be a string without NUL"));
    // A leading slash, not QDir::isAbsolutePath: that takes ":/x", a Qt
    // resource, for absolute, and no program can start there.
    if (!spec.cwd.isEmpty() && !spec.cwd.startsWith(QLatin1Char('/')) && spec.cwd != QLatin1String("~")
        && !spec.cwd.startsWith(QLatin1String("~/")))
        return refuse(QStringLiteral("cwd must be an absolute path, ~ or a path that starts with ~/"));
    spec.title = option("title").toString();
    if (spec.title.size() > MaxTitle)
        return refuse(QStringLiteral("The overlay title is over %1 UTF-16 units").arg(MaxTitle));
    if (std::any_of(spec.title.begin(), spec.title.end(), unprintable))
        return refuse(
            QStringLiteral("The overlay title has a control character, a line break or a bidirectional control"));
    spec.footer = option("footer").toString();
    if (spec.footer.size() > MaxTitle)
        return refuse(QStringLiteral("The overlay footer is over %1 UTF-16 units").arg(MaxTitle));
    if (std::any_of(spec.footer.begin(), spec.footer.end(), unprintable))
        return refuse(
            QStringLiteral("The overlay footer has a control character, a line break or a bidirectional control"));
    if (const QString problem = EnvironmentOverrides::read(option("env"), spec.env); !problem.isEmpty())
        return refuse(problem);
    // Unset and null both leave an option at its default. "fit" stands in
    // as one cell until the border is known.
    bool fitWidth = false;
    bool fitHeight = false;
    for (const char* key : {"width", "height"}) {
        const QVariant value = option(key);
        if (!given(value))
            continue;
        const bool fit = value.typeId() == QMetaType::QString && value.toString() == QLatin1String("fit");
        const auto size = fit ? Extent{1, false} : extent(value);
        if (!size)
            return refuse(QStringLiteral("%1 must be a number of cells from 1 to %2, a percentage from \"1%\" to "
                                         "\"100%\", or \"fit\"")
                              .arg(QLatin1String(key))
                              .arg(MaxCells));
        if (fit && !spec.input)
            return refuse(QStringLiteral("%1 \"fit\" needs stdin, the text that it fits").arg(QLatin1String(key)));
        const bool wide = qstrcmp(key, "width") == 0;
        (wide ? spec.width : spec.height) = size;
        (wide ? fitWidth : fitHeight) = fit;
    }
    for (const char* key : {"max_width", "max_height"}) {
        const QVariant value = option(key);
        if (!given(value))
            continue;
        const auto size = extent(value);
        if (!size)
            return refuse(
                QStringLiteral("%1 must be a number of cells from 1 to %2, or a percentage from \"1%\" to \"100%\"")
                    .arg(QLatin1String(key))
                    .arg(MaxCells));
        const bool wide = qstrcmp(key, "max_width") == 0;
        if (!(wide ? spec.width : spec.height))
            return refuse(QStringLiteral("%1 needs %2")
                              .arg(QLatin1String(key), wide ? QLatin1String("width") : QLatin1String("height")));
        (wide ? spec.maxWidth : spec.maxHeight) = size;
    }
    if (const QVariant value = option("position"); given(value)) {
        const QString name = value.typeId() == QMetaType::QString ? value.toString() : QString();
        const auto known = std::find_if(std::begin(Positions), std::end(Positions), [&name](const auto& p) {
            return name == QLatin1String(p.first);
        });
        if (known == std::end(Positions)) {
            QStringList names;
            for (const auto& [each, position] : Positions)
                names.append(QLatin1String(each));
            const QString last = names.takeLast();
            return refuse(QStringLiteral("position must be %1 or %2").arg(names.join(QStringLiteral(", ")), last));
        }
        spec.position = known->second;
    }
    if (const QVariant value = option("border"); given(value)) {
        if (value.typeId() != QMetaType::Bool)
            return refuse(QStringLiteral("border must be true or false"));
        spec.border = value.toBool();
    }
    if (fitWidth || fitHeight) {
        // The text's cells and the border's, which place() takes off again.
        QList<int> lines;
        const QSize text = textSize(inputText, fitHeight ? &lines : nullptr);
        const bool framed = spec.framed();
        const int edge = framed ? 2 : 0;
        auto cells = [](int wanted) {
            return Extent{std::clamp(wanted, 1, MaxCells), false};
        };
        if (fitWidth) {
            int wanted = text.width() + edge;
            // A border shows its title and its footer whole, with a cell of
            // line and a space on each side of them.
            if (framed) {
                for (const QString* edgeText : {&spec.title, &spec.footer}) {
                    if (!edgeText->isEmpty())
                        wanted = std::max(wanted, edgeTextCells(*edgeText) + EdgeTextMargin);
                }
            }
            spec.width = cells(wanted);
        }
        if (fitHeight) {
            spec.height = cells(text.height() + edge);
            spec.fitLines = std::move(lines);
        }
    }
    return spec;
}

} // namespace Afterglow
