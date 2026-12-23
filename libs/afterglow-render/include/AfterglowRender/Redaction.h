// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <AfterglowRender/afterglowrender_export.h>

#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace AfterglowRender {

struct PaneSnapshot;

/// How matched cells are hidden during rendering and captures.
enum class RedactionMode : std::uint8_t {
    Block = 0, ///< solid redaction bar over matched cells
    Blur = 1, ///< frosted mosaic blur over matched cells
    Mask = 2, ///< replacement mask character over matched cells
};

/// Environment values used to resolve dynamic presets ("username", "home").
/// Tests pass explicit values so results do not depend on the running user.
struct AFTERGLOWRENDER_EXPORT RedactionPresetContext
{
    QString username;
    QString homeDir;

    static RedactionPresetContext fromEnvironment();

    bool operator==(const RedactionPresetContext&) const = default;
};

/// Uncompiled redaction rules and visual style.
struct AFTERGLOWRENDER_EXPORT RedactionConfig
{
    bool enabled = false;
    RedactionMode mode = RedactionMode::Block;
    QString maskChar = QStringLiteral("\u2022");
    QStringList patterns;
    QStringList presets;

    bool operator==(const RedactionConfig&) const = default;
};

/// Maximum number of user regular expressions accepted in Privacy.patterns.
inline constexpr qsizetype MaxRedactionPatterns = 256;

/// Built-in preset names accepted in Privacy.presets.
AFTERGLOWRENDER_EXPORT const QStringList& knownRedactionPresets();
AFTERGLOWRENDER_EXPORT bool isKnownRedactionPreset(const QString& name);
/// True when @p text is a single printable, non-whitespace, non-control,
/// non-format Unicode scalar with display width >= 1 (valid Privacy.maskChar).
AFTERGLOWRENDER_EXPORT bool isValidRedactionMaskChar(const QString& text);

/// Immutable, pre-compiled redaction rule table shared across panes and frames.
/// Regexes are compiled and JIT-optimized once on configuration change.
class AFTERGLOWRENDER_EXPORT CompiledRedaction
{
public:
    /// Compiles presets and user patterns from @p config. Invalid user regexes
    /// and unknown preset names are skipped, logged, and optionally recorded
    /// in @p warnings.
    static std::shared_ptr<const CompiledRedaction>
    compile(const RedactionConfig& config,
            const RedactionPresetContext& context = RedactionPresetContext::fromEnvironment(),
            QStringList* warnings = nullptr);

    /// Monotonic non-zero identifier for cache invalidation.
    std::uint64_t revision() const noexcept
    {
        return m_revision;
    }
    RedactionMode mode() const noexcept
    {
        return m_mode;
    }
    char32_t maskCodepoint() const noexcept
    {
        return m_maskCodepoint;
    }
    int maskWidth() const noexcept
    {
        return m_maskWidth;
    }
    const QString& maskString() const noexcept
    {
        return m_maskString;
    }
    std::size_t ruleCount() const noexcept
    {
        return m_rules.size();
    }
    bool hasRules() const noexcept
    {
        return !m_rules.empty();
    }
    const std::vector<QRegularExpression>& rules() const noexcept
    {
        return m_rules;
    }

    /// Redacts matched spans in plain text (window titles, tab labels, split
    /// titles, popup borders) without mutating source state.
    QString redactText(const QString& text) const;

private:
    std::uint64_t m_revision = 0;
    RedactionMode m_mode = RedactionMode::Block;
    char32_t m_maskCodepoint = U'\u2022';
    int m_maskWidth = 1;
    QString m_maskString = QStringLiteral("\u2022");
    std::vector<QRegularExpression> m_rules;
};

/// Per-pane dirty-line cache of redacted visual cells.
///
/// Tracks PaneSnapshot::rowStamp() per logical line (including soft-wrapped
/// rows). Unchanged and scrolled lines reuse their cached cell masks without
/// re-running regular expressions or allocating in the steady state.
class AFTERGLOWRENDER_EXPORT RedactionCache
{
public:
    /// Recomputes redacted cell masks for dirty logical lines in @p snap.
    /// Passing null or a rule set with no compiled rules disables redaction.
    void update(const PaneSnapshot& snap, const CompiledRedaction* redaction);

    void clear() noexcept;

    bool active() const noexcept
    {
        return m_active;
    }
    std::uint64_t revision() const noexcept
    {
        return m_revision;
    }
    bool isRedacted(int row, int visualCol) const noexcept
    {
        if (!m_active || row < 0 || visualCol < 0 || row >= int(m_rows.size()) || visualCol >= m_cols)
            return false;
        return m_mask[std::size_t(row) * std::size_t(m_cols) + std::size_t(visualCol)] != 0;
    }
    bool rowHasRedaction(int row) const noexcept
    {
        return m_active && row >= 0 && row < int(m_rows.size()) && m_rows[std::size_t(row)].hasRedaction;
    }
    std::uint64_t rowMaskHash(int row) const noexcept
    {
        return m_active && row >= 0 && row < int(m_rows.size()) ? m_rows[std::size_t(row)].maskHash : 0;
    }

    /// Logical lines regex-scanned during the last update() call.
    std::uint64_t lastLinesScanned() const noexcept
    {
        return m_lastLinesScanned;
    }
    /// Logical lines reused from cache during the last update() call.
    std::uint64_t lastLinesReused() const noexcept
    {
        return m_lastLinesReused;
    }
    /// Cumulative logical lines regex-scanned since construction or clear().
    std::uint64_t totalLinesScanned() const noexcept
    {
        return m_totalLinesScanned;
    }
    /// Cumulative logical lines reused from cache since construction or clear().
    std::uint64_t totalLinesReused() const noexcept
    {
        return m_totalLinesReused;
    }

private:
    struct CachedRow
    {
        std::uint64_t stamp = 0;
        std::uint64_t groupHash = 0;
        std::uint64_t maskHash = 0;
        bool hasRedaction = false;
    };
    struct CellRef
    {
        int row = -1;
        int visualCol = -1;
        std::uint8_t width = 1;
        std::uint8_t mcScale = 0;
        std::uint8_t mcWidth = 0;
        std::uint8_t mcDy = 0;
    };

    bool m_active = false;
    std::uint64_t m_revision = 0;
    int m_cols = 0;
    std::vector<CachedRow> m_rows;
    std::vector<CachedRow> m_prevRows;
    std::vector<std::uint8_t> m_mask;
    std::vector<std::uint8_t> m_prevMask;
    /// Rows modified by a multi-row OSC 66 multicell anchored on an earlier row.
    std::vector<std::uint8_t> m_multicellTouched;
    /// Reusable scratch buffers to keep steady-state frame updates allocation-free.
    std::vector<std::pair<std::uint64_t, int>> m_stampIndex;
    QString m_lineText;
    std::vector<CellRef> m_charCells;
    std::uint64_t m_lastLinesScanned = 0;
    std::uint64_t m_lastLinesReused = 0;
    std::uint64_t m_totalLinesScanned = 0;
    std::uint64_t m_totalLinesReused = 0;
};

} // namespace AfterglowRender
