// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace Afterglow {

/// Environment overrides of a program that a script or a control client
/// starts: exec, launch options and overlays.
struct EnvironmentOverrides
{
    static constexpr qsizetype MaxVariables = 256;
    /// UTF-8 of the names and the values together.
    static constexpr qsizetype MaxBytes = 64 * 1024;

    /// @p value as variables in @p env (a string sets one, false unsets it),
    /// or an error. Nothing, an empty object (an empty Luau table) and an
    /// empty JSON list are no overrides.
    static QString read(const QVariant& value, QVariantMap& env);
};

/// What an overlay runs over a pane: the overlay effect of scripts, and the
/// overlay call of the control socket, which share these rules.
struct OverlaySpec
{
    /// Where the program's answer comes from: its standard output, the file
    /// that AFTERGLOW_RESULT names, or nowhere.
    enum class Capture {
        Stdout,
        File,
        None
    };

    QStringList argv;
    /// Empty, absolute, ~ or ~/...: where it starts. Not a local directory
    /// (a remote shell's path): $HOME.
    QString cwd;
    /// A string sets the variable, false unsets it.
    QVariantMap env;
    /// Its standard input; unset reads the terminal.
    std::optional<QByteArray> input;
    Capture capture = Capture::Stdout;
    /// Shows as the pane's title while the overlay runs, and in the top
    /// edge of its border.
    QString title;
    /// Shows in the bottom edge of the border, for example the keys that
    /// the program takes. A popup without a border does not show it.
    QString footer;

    /// A size along one side of a popup: cells, or a percentage of the host
    /// pane's grid. It counts the border.
    struct Extent
    {
        int value = 0;
        bool percent = false;
        bool operator==(const Extent&) const = default;
    };
    /// Where a popup sits in the host pane's grid.
    enum class Position {
        Center,
        Top,
        Bottom,
        Left,
        Right,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight
    };
    /// Unset: the whole grid of the host pane. "fit" in the options sets
    /// the size of the stdin text, as cells, with the border.
    std::optional<Extent> width;
    std::optional<Extent> height;
    /// The most that width and height take in a host grid. Unset: no limit
    /// but the grid.
    std::optional<Extent> maxWidth;
    std::optional<Extent> maxHeight;
    /// A height of "fit": the cells of each line of the text, of the first
    /// MaxCells lines. place() counts the rows that they take when they wrap
    /// at the width of the popup.
    std::optional<QList<int>> fitLines;
    Position position = Position::Center;
    /// Unset: a border for a popup, none for a full-pane overlay.
    std::optional<bool> border;

    /// A width or a height makes the overlay a popup over its host pane.
    bool sized() const
    {
        return width || height;
    }
    bool framed() const
    {
        return border.value_or(sized());
    }
    /// The host pane shows around it, and its border if it has one.
    bool popup() const
    {
        return sized() || framed();
    }

    /// Where the overlay goes in a host grid of @p cols by @p rows: its
    /// program's grid, in the host's cells, and whether a border (one cell
    /// on each side) goes around it. The whole popup stays in the host grid.
    /// The program gets at least 2 columns by 1 row, or the whole host when
    /// it is smaller, and the border goes when the host has fewer than 4
    /// columns or 3 rows.
    struct Placement
    {
        QRect grid;
        bool border = false;
        bool operator==(const Placement&) const = default;
    };
    Placement place(int cols, int rows) const;
    /// The fields that place() reads, and no others: what an overlay keeps
    /// to place its popup again, without its input and its command.
    OverlaySpec shape() const
    {
        OverlaySpec only;
        only.width = width;
        only.height = height;
        only.maxWidth = maxWidth;
        only.maxHeight = maxHeight;
        only.fitLines = fitLines;
        only.position = position;
        only.border = border;
        return only;
    }

    /// Arguments, as for exec.
    static constexpr qsizetype MaxArguments = 64;
    static constexpr qsizetype MaxArgument = 4096;
    /// UTF-8 bytes. A script builds the text in its VM of 16 MiB, beside the
    /// list that it joins: 4 MiB stays well within that.
    static constexpr qsizetype MaxInput = 4 * 1024 * 1024;
    /// Of the captured answer, as for exec.
    static constexpr qsizetype MaxOutput = 1024 * 1024;
    static constexpr qsizetype MaxTitle = 512;
    /// Of a width or a height in cells.
    static constexpr int MaxCells = 10000;
    /// The cells of a border beside its title or its footer: a corner, a
    /// line and a space on each side, as the renderer draws them.
    static constexpr int EdgeTextMargin = 6;

    /// The cells that @p text takes in a terminal: its widest line and its
    /// count of lines. Escape sequences take no cells, a tab goes to the
    /// next multiple of 8 columns, and a line break at the end starts no
    /// new line. With @p lines, the cells of each of the first MaxCells
    /// lines go there too.
    static QSize textSize(QStringView text, QList<int>* lines = nullptr);
    /// The cells of a title or a footer in the edge of a border, by the
    /// rules of the renderer, which differ from those of the grid: VS15
    /// narrows nothing there.
    static int edgeTextCells(QStringView text);

    /// @p argv with @p options (stdin, capture, cwd, env, title, footer,
    /// width, height, max_width, max_height, position, border), or nothing
    /// with @p error set when one breaks a rule. An option that is not
    /// listed is refused, not dropped.
    static std::optional<OverlaySpec> read(const QStringList& argv, const QVariantMap& options, QString* error);
};

/// The answer to an overlay: an error and its code (canceled), or the
/// result {exit_code, stdout, truncated}. Called once.
using OverlayReply = std::function<void(const QString& error, const QString& code, const QVariantMap& result)>;

} // namespace Afterglow

// ScriptHost hands the spec that it read to ScriptControl inside the effect.
Q_DECLARE_METATYPE(Afterglow::OverlaySpec)
