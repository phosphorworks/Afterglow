// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowRender/Redaction.h>

#include <AfterglowRender/Snapshot.h>

#include <AfterglowVt/Unicode.h>

#include <QDir>
#include <QLoggingCategory>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <pwd.h>
#include <unistd.h>

Q_DECLARE_LOGGING_CATEGORY(lcRender)

namespace AfterglowRender {

namespace {

constexpr char32_t DefaultMaskCodepoint = U'\u2022';
/// Bounds against oversized wrapped lines stalling the GUI thread.
constexpr qsizetype MaxScannedLineLength = 65536;
/// PCRE2 inline backtracking limits (prepended after validating the raw pattern).
const QString PcreLimitsPrefix = QStringLiteral("(*LIMIT_MATCH=10000)(*LIMIT_DEPTH=256)");

std::uint64_t nextRevision() noexcept
{
    static std::atomic<std::uint64_t> counter{0};
    return ++counter;
}

constexpr std::uint64_t FnvOffset = 14695981039346656037ull;
constexpr std::uint64_t FnvPrime = 1099511628211ull;

std::uint64_t fnvMix(std::uint64_t hash, std::uint64_t value) noexcept
{
    for (int i = 0; i < 8; ++i) {
        hash ^= (value >> (i * 8)) & 0xFFu;
        hash *= FnvPrime;
    }
    return hash;
}

std::uint64_t hashBytes(const std::uint8_t* data, std::size_t size) noexcept
{
    std::uint64_t hash = FnvOffset;
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= FnvPrime;
    }
    return hash;
}

std::uint64_t hashU32(const std::u32string& text) noexcept
{
    if (text.empty())
        return 0;
    std::uint64_t hash = FnvOffset;
    for (char32_t cp : text)
        hash = fnvMix(hash, std::uint64_t(cp));
    return hash | 1u;
}

bool isValidMaskCodepoint(char32_t cp) noexcept
{
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return false;
    if (QChar::isSpace(cp))
        return false;
    switch (QChar::category(cp)) {
    case QChar::Other_Control:
    case QChar::Other_Format:
    case QChar::Other_Surrogate:
    case QChar::Other_NotAssigned:
    case QChar::Separator_Space:
    case QChar::Separator_Line:
    case QChar::Separator_Paragraph:
        return false;
    default:
        break;
    }
    return AfterglowVt::Unicode::props(cp).width >= 1;
}

bool isSingleUtf16Scalar(const QString& text) noexcept
{
    return (text.size() == 1 && !text[0].isSurrogate())
        || (text.size() == 2 && text[0].isHighSurrogate() && text[1].isLowSurrogate());
}

char32_t parseMaskCodepoint(const QString& text)
{
    if (!isSingleUtf16Scalar(text))
        return DefaultMaskCodepoint;
    const QList<uint> scalars = text.toUcs4();
    if (scalars.size() == 1 && isValidMaskCodepoint(char32_t(scalars.first())))
        return char32_t(scalars.first());
    return DefaultMaskCodepoint;
}

void appendCodepoint(QString& out, char32_t cp)
{
    if (cp <= 0xFFFF) {
        out.append(QChar(char16_t(cp)));
    } else {
        const char32_t v = cp - 0x10000;
        out.append(QChar(char16_t(0xD800 + (v >> 10))));
        out.append(QChar(char16_t(0xDC00 + (v & 0x3FF))));
    }
}

void addRule(std::vector<QRegularExpression>& rules, const QString& pattern, const QString& label,
             QStringList* warnings)
{
    if (pattern.isEmpty())
        return;
    // Validate the raw pattern first so patternErrorOffset() reports exact user offsets.
    const QRegularExpression raw(pattern, QRegularExpression::UseUnicodePropertiesOption);
    if (!raw.isValid()) {
        const QString msg = QStringLiteral("invalid redaction pattern %1: %2 (offset %3)")
                                .arg(label, raw.errorString())
                                .arg(raw.patternErrorOffset());
        qCWarning(lcRender).noquote() << msg;
        if (warnings)
            warnings->append(msg);
        return;
    }
    QRegularExpression bounded(PcreLimitsPrefix + pattern, QRegularExpression::UseUnicodePropertiesOption);
    if (!bounded.isValid()) {
        const QString msg = QStringLiteral("invalid redaction pattern %1: %2").arg(label, bounded.errorString());
        qCWarning(lcRender).noquote() << msg;
        if (warnings)
            warnings->append(msg);
        return;
    }
    bounded.optimize();
    rules.push_back(std::move(bounded));
}

void addPresetRules(const QString& name, const RedactionPresetContext& context, std::vector<QRegularExpression>& rules,
                    QStringList* warnings)
{
    if (name == QLatin1String("username")) {
        const QString user = context.username.trimmed();
        if (!user.isEmpty()) {
            const QString escaped = QRegularExpression::escape(user);
            addRule(rules, QStringLiteral("(?<![A-Za-z0-9_])") + escaped + QStringLiteral("(?![A-Za-z0-9_])"),
                    QStringLiteral("preset 'username'"), warnings);
        }
        return;
    }
    if (name == QLatin1String("home")) {
        QString home = context.homeDir.trimmed();
        while (home.size() > 1 && home.endsWith(QLatin1Char('/')))
            home.chop(1);
        if (!home.isEmpty() && home != QLatin1String("/")) {
            addRule(rules, QRegularExpression::escape(home), QStringLiteral("preset 'home'"), warnings);
        }
        return;
    }
    if (name == QLatin1String("email")) {
        addRule(rules,
                QStringLiteral(R"((?<![A-Za-z0-9._%+-])[A-Za-z0-9._%+-]{1,64}@(?:[A-Za-z0-9-]+\.)+[A-Za-z]{2,24}\b)"),
                QStringLiteral("preset 'email'"), warnings);
        return;
    }
    if (name == QLatin1String("ip")) {
        // IPv4 (valid octets 0-255, excluding longer dotted version numbers).
        addRule(
            rules,
            QStringLiteral(
                R"((?<![0-9.])(?:(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9])\.){3}(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9])(?![0-9.]))"),
            QStringLiteral("preset 'ip' (IPv4)"), warnings);
        // IPv6 (full, compressed, and IPv4-mapped forms; avoids C++ :: tokens).
        addRule(
            rules,
            QStringLiteral(
                R"((?<![0-9A-Za-z:])(?:(?:::ffff:(?:(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9])\.){3}(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9]))|(?:(?:[0-9A-Fa-f]{1,4}:){7}[0-9A-Fa-f]{1,4})|(?:(?:[0-9A-Fa-f]{1,4}:){1,7}:)|(?:(?:[0-9A-Fa-f]{1,4}:){1,6}:[0-9A-Fa-f]{1,4})|(?:(?:[0-9A-Fa-f]{1,4}:){1,5}(?::[0-9A-Fa-f]{1,4}){1,2})|(?:(?:[0-9A-Fa-f]{1,4}:){1,4}(?::[0-9A-Fa-f]{1,4}){1,3})|(?:(?:[0-9A-Fa-f]{1,4}:){1,3}(?::[0-9A-Fa-f]{1,4}){1,4})|(?:(?:[0-9A-Fa-f]{1,4}:){1,2}(?::[0-9A-Fa-f]{1,4}){1,5})|(?:[0-9A-Fa-f]{1,4}:(?::[0-9A-Fa-f]{1,4}){1,6})|(?::(?::[0-9A-Fa-f]{1,4}){1,7}))(?![0-9A-Za-z:]))"),
            QStringLiteral("preset 'ip' (IPv6)"), warnings);
        return;
    }
    if (name == QLatin1String("tokens")) {
        // Authorization header credentials (keeps "Bearer " / "Basic " visible via \K).
        addRule(rules, QStringLiteral(R"(\b(?:Bearer|Basic)\s+\K[A-Za-z0-9._~+/=-]{16,})"),
                QStringLiteral("preset 'tokens' (auth)"), warnings);
        // JSON Web Tokens (three base64url segments).
        addRule(rules, QStringLiteral(R"(\beyJ[A-Za-z0-9_-]{10,}\.eyJ[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}\b)"),
                QStringLiteral("preset 'tokens' (jwt)"), warnings);
        // GitHub tokens (classic and fine-grained).
        addRule(rules, QStringLiteral(R"(\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,})\b)"),
                QStringLiteral("preset 'tokens' (github)"), warnings);
        // AWS access key IDs.
        addRule(rules, QStringLiteral(R"(\b(?:AKIA|ASIA|AGPA|AIDA|AROA|AIPA|ANPA|ANVA)[0-9A-Z]{16}\b)"),
                QStringLiteral("preset 'tokens' (aws)"), warnings);
        // Provider-prefixed API keys (OpenAI, Anthropic, Stripe, Slack, GitLab, Google, npm, PyPI).
        addRule(
            rules,
            QStringLiteral(
                R"(\b(?:sk-(?:proj-|ant-|live-|test-)?[A-Za-z0-9_-]{20,}|xox[baprs]-[A-Za-z0-9-]{10,}|glpat-[A-Za-z0-9_-]{20,}|AIza[0-9A-Za-z_-]{35}|npm_[A-Za-z0-9]{36}|pypi-[A-Za-z0-9_-]{20,})\b)"),
            QStringLiteral("preset 'tokens' (api)"), warnings);
        // Environment, JSON and YAML key-value secret assignments (keeps key name via \K).
        addRule(
            rules,
            QStringLiteral(
                R"((?i)\b[A-Z0-9_]*(?:API_KEY|API_SECRET|ACCESS_TOKEN|AUTH_TOKEN|SECRET_KEY|PRIVATE_KEY|PASSWORD|PASSWD)["']?\s*[=:]\s*["']?\K[^\s"']{8,})"),
            QStringLiteral("preset 'tokens' (env)"), warnings);
        return;
    }
    const QString msg = QStringLiteral("unknown redaction preset '%1'").arg(name);
    qCWarning(lcRender).noquote() << msg;
    if (warnings)
        warnings->append(msg);
}

} // namespace

RedactionPresetContext RedactionPresetContext::fromEnvironment()
{
    RedactionPresetContext ctx;
    ctx.username = qEnvironmentVariable("USER");
    if (ctx.username.isEmpty())
        ctx.username = qEnvironmentVariable("LOGNAME");
    if (ctx.username.isEmpty()) {
        const long suggested = ::sysconf(_SC_GETPW_R_SIZE_MAX);
        std::size_t bufSize = suggested > 0 ? std::size_t(suggested) : std::size_t(16384);
        std::vector<char> buf(bufSize);
        passwd pw{};
        passwd* result = nullptr;
        int rc = ::getpwuid_r(::getuid(), &pw, buf.data(), buf.size(), &result);
        while (rc == ERANGE && bufSize < (std::size_t(1) << 20)) {
            bufSize *= 2;
            buf.resize(bufSize);
            rc = ::getpwuid_r(::getuid(), &pw, buf.data(), buf.size(), &result);
        }
        if (rc == 0 && result && result->pw_name)
            ctx.username = QString::fromLocal8Bit(result->pw_name);
    }
    ctx.homeDir = qEnvironmentVariable("HOME");
    if (ctx.homeDir.isEmpty())
        ctx.homeDir = QDir::homePath();
    return ctx;
}

const QStringList& knownRedactionPresets()
{
    static const QStringList Presets{QStringLiteral("username"), QStringLiteral("home"), QStringLiteral("email"),
                                     QStringLiteral("ip"), QStringLiteral("tokens")};
    return Presets;
}

bool isKnownRedactionPreset(const QString& name)
{
    return knownRedactionPresets().contains(name);
}

bool isValidRedactionMaskChar(const QString& text)
{
    if (!isSingleUtf16Scalar(text))
        return false;
    const QList<uint> scalars = text.toUcs4();
    return scalars.size() == 1 && isValidMaskCodepoint(char32_t(scalars.first()));
}

std::shared_ptr<const CompiledRedaction>
CompiledRedaction::compile(const RedactionConfig& config, const RedactionPresetContext& context, QStringList* warnings)
{
    auto compiled = std::make_shared<CompiledRedaction>();
    compiled->m_revision = nextRevision();
    compiled->m_mode = config.mode;
    compiled->m_maskCodepoint = parseMaskCodepoint(config.maskChar);
    const int w = AfterglowVt::Unicode::props(compiled->m_maskCodepoint).width;
    compiled->m_maskWidth = std::clamp(w, 1, 2);
    compiled->m_maskString = QString::fromUcs4(&compiled->m_maskCodepoint, 1);

    const qsizetype patternCount = std::min(config.patterns.size(), MaxRedactionPatterns);
    if (config.patterns.size() > MaxRedactionPatterns) {
        const QString msg = QStringLiteral("redaction patterns truncated to %1 entries").arg(MaxRedactionPatterns);
        qCWarning(lcRender).noquote() << msg;
        if (warnings)
            warnings->append(msg);
    }
    compiled->m_rules.reserve(std::size_t(patternCount) + std::size_t(config.presets.size()) * 2);
    QStringList seenPresets;
    for (const QString& raw : config.presets) {
        const QString preset = raw.trimmed().toLower();
        if (preset.isEmpty() || seenPresets.contains(preset))
            continue;
        seenPresets.append(preset);
        addPresetRules(preset, context, compiled->m_rules, warnings);
    }
    for (qsizetype i = 0; i < patternCount; ++i) {
        addRule(compiled->m_rules, config.patterns.at(i), QStringLiteral("#%1").arg(i + 1), warnings);
    }
    return compiled;
}

QString CompiledRedaction::redactText(const QString& text) const
{
    if (text.isEmpty() || m_rules.empty())
        return text;
    // Bound scanned length so pathological untrusted strings cannot stall the GUI thread.
    const QStringView scanned =
        text.size() > MaxScannedLineLength ? QStringView(text).first(MaxScannedLineLength) : QStringView(text);
    std::vector<std::pair<qsizetype, qsizetype>> spans;
    for (const QRegularExpression& rule : m_rules) {
        QRegularExpressionMatchIterator it = rule.globalMatchView(scanned);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const qsizetype start = m.capturedStart();
            const qsizetype len = m.capturedLength();
            if (start >= 0 && len > 0)
                spans.emplace_back(start, start + len);
        }
    }
    if (spans.empty())
        return text;
    std::sort(spans.begin(), spans.end());
    std::vector<std::pair<qsizetype, qsizetype>> merged;
    merged.reserve(spans.size());
    for (const auto& [start, end] : spans) {
        if (!merged.empty() && start <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, end);
        } else {
            merged.emplace_back(start, end);
        }
    }

    const QString unit = m_mode == RedactionMode::Block ? QStringLiteral("\u2588")
        : m_mode == RedactionMode::Blur                 ? QStringLiteral("\u2592")
                                                        : m_maskString;
    QString out;
    out.reserve(text.size());
    qsizetype pos = 0;
    for (const auto& [start, end] : merged) {
        if (start > pos)
            out.append(QStringView(text).sliced(pos, start - pos));
        // Count Unicode scalar values so surrogate pairs become one replacement unit.
        qsizetype scalars = 0;
        for (qsizetype i = start; i < end; ++i) {
            ++scalars;
            if (text.at(i).isHighSurrogate() && i + 1 < end && text.at(i + 1).isLowSurrogate())
                ++i;
        }
        for (qsizetype k = 0; k < scalars; ++k)
            out.append(unit);
        pos = end;
    }
    if (pos < text.size())
        out.append(QStringView(text).sliced(pos));
    return out;
}

void RedactionCache::clear() noexcept
{
    m_active = false;
    m_revision = 0;
    m_cols = 0;
    m_rows.clear();
    m_prevRows.clear();
    m_mask.clear();
    m_prevMask.clear();
    m_multicellTouched.clear();
    m_lastLinesScanned = 0;
    m_lastLinesReused = 0;
    m_totalLinesScanned = 0;
    m_totalLinesReused = 0;
}

void RedactionCache::update(const PaneSnapshot& snap, const CompiledRedaction* redaction)
{
    m_lastLinesScanned = 0;
    m_lastLinesReused = 0;
    const int drawRows = snap.rows + snap.extraRows;
    const int cols = snap.cols;
    if (!redaction || !redaction->hasRules() || drawRows <= 0 || cols <= 0
        || snap.cells.size() < std::size_t(drawRows) * std::size_t(cols)) {
        m_active = false;
        m_revision = 0;
        m_cols = 0;
        m_rows.clear();
        m_mask.clear();
        m_multicellTouched.clear();
        return;
    }

    m_prevRows.swap(m_rows);
    m_prevMask.swap(m_mask);
    const int prevRowCount = int(m_prevRows.size());
    const bool canReuse = m_revision == redaction->revision() && m_cols == cols && prevRowCount > 0;
    m_revision = redaction->revision();
    m_cols = cols;
    m_active = true;
    m_rows.resize(std::size_t(drawRows));
    m_mask.assign(std::size_t(drawRows) * std::size_t(cols), 0);
    m_multicellTouched.assign(std::size_t(drawRows), 0);

    const std::uint64_t prefixHash = hashU32(snap.wrappedPrefix);
    const std::uint64_t suffixHash = hashU32(snap.wrappedSuffix);

    bool indexed = false;
    int lastShift = 0;

    auto findCachedGroup = [&](int r0, int len, std::uint64_t groupHash) -> int {
        const std::uint64_t firstStamp = snap.rowStamp(r0);
        auto matchesAt = [&](int s0) -> bool {
            if (s0 < 0 || s0 + len > prevRowCount)
                return false;
            for (int k = 0; k < len; ++k) {
                const CachedRow& prev = m_prevRows[std::size_t(s0 + k)];
                if (prev.stamp != snap.rowStamp(r0 + k) || prev.groupHash != groupHash)
                    return false;
            }
            return true;
        };
        if (matchesAt(r0))
            return r0;
        if (lastShift != 0 && matchesAt(r0 + lastShift))
            return r0 + lastShift;
        if (!indexed) {
            m_stampIndex.clear();
            for (int i = 0; i < prevRowCount; ++i) {
                if (m_prevRows[std::size_t(i)].stamp != 0)
                    m_stampIndex.emplace_back(m_prevRows[std::size_t(i)].stamp, i);
            }
            std::sort(m_stampIndex.begin(), m_stampIndex.end());
            indexed = true;
        }
        auto it = std::lower_bound(m_stampIndex.begin(), m_stampIndex.end(), std::pair{firstStamp, 0});
        for (; it != m_stampIndex.end() && it->first == firstStamp; ++it) {
            if (matchesAt(it->second))
                return it->second;
        }
        return -1;
    };

    auto finalizeRow = [&](int y, bool cacheable, std::uint64_t groupHash) {
        const std::uint8_t* rowMask = &m_mask[std::size_t(y) * std::size_t(cols)];
        bool any = false;
        for (int x = 0; x < cols; ++x) {
            if (rowMask[x] != 0) {
                any = true;
                break;
            }
        }
        CachedRow& entry = m_rows[std::size_t(y)];
        entry.stamp = cacheable ? snap.rowStamp(y) : 0;
        entry.groupHash = cacheable ? groupHash : 0;
        entry.hasRedaction = any;
        entry.maskHash = any ? hashBytes(rowMask, std::size_t(cols)) : 0;
    };

    int r = 0;
    while (r < drawRows) {
        const int r0 = r;
        while (r + 1 < drawRows && snap.isRowWrapped(r))
            ++r;
        const int r1 = r;
        ++r;
        const int len = r1 - r0 + 1;

        bool allStamped = true;
        bool touchedByMulticell = false;
        std::uint64_t groupHash = FnvOffset;
        groupHash = fnvMix(groupHash, std::uint64_t(len));
        if (r0 == 0 && prefixHash != 0)
            groupHash = fnvMix(groupHash, prefixHash);
        for (int y = r0; y <= r1; ++y) {
            const std::uint64_t stamp = snap.rowStamp(y);
            if (stamp == 0)
                allStamped = false;
            if (m_multicellTouched[std::size_t(y)] != 0)
                touchedByMulticell = true;
            groupHash = fnvMix(groupHash, stamp);
        }
        if (r1 == drawRows - 1 && suffixHash != 0)
            groupHash = fnvMix(groupHash, suffixHash);
        groupHash |= 1u;

        // Note: rows with OSC 66 multicell blocks have rowStamp() == 0 when captured
        // cleanly, and any row touched by an earlier multi-row multicell also skips reuse
        // so cross-row redactions cannot be overwritten by stale cached masks.
        if (canReuse && allStamped && !touchedByMulticell) {
            const int src = findCachedGroup(r0, len, groupHash);
            if (src >= 0) {
                const std::size_t bytes = std::size_t(len) * std::size_t(cols);
                std::memcpy(&m_mask[std::size_t(r0) * std::size_t(cols)],
                            &m_prevMask[std::size_t(src) * std::size_t(cols)], bytes);
                for (int k = 0; k < len; ++k) {
                    m_rows[std::size_t(r0 + k)] = m_prevRows[std::size_t(src + k)];
                }
                lastShift = src - r0;
                ++m_lastLinesReused;
                ++m_totalLinesReused;
                continue;
            }
        }

        // Dirty logical line: assemble logical UTF-16 text and cell map while
        // keeping scratch buffer capacities (truncate(0) does not free QString memory).
        ++m_lastLinesScanned;
        ++m_totalLinesScanned;
        m_lineText.truncate(0);
        m_charCells.clear();
        bool hasMultiRowMulticell = false;

        auto pushMappedCp = [&](char32_t cp, const CellRef& ref) {
            if (m_lineText.size() >= MaxScannedLineLength)
                return;
            const qsizetype before = m_lineText.size();
            appendCodepoint(m_lineText, cp);
            for (qsizetype u = before; u < m_lineText.size(); ++u)
                m_charCells.push_back(ref);
        };

        if (r0 == 0 && !snap.wrappedPrefix.empty()) {
            const CellRef offscreen{};
            for (char32_t cp : snap.wrappedPrefix)
                pushMappedCp(cp, offscreen);
        }

        for (int y = r0; y <= r1; ++y) {
            const bool wraps = y < r1 || snap.isRowWrapped(y);
            int limit = cols;
            if (!wraps) {
                limit = 0;
                for (int lx = cols - 1; lx >= 0; --lx) {
                    const SnapshotCell& c = snap.logicalAt(lx, y);
                    if (c.cp != 0 || c.grapheme != 0 || c.width == 0 || c.mcScale != 0) {
                        limit = lx + 1;
                        break;
                    }
                }
            }
            for (int lx = 0; lx < limit; ++lx) {
                const int vx = snap.visualColumn(lx, y);
                const SnapshotCell& cell = snap.at(vx, y);
                if (cell.width == 0 || cell.spacerHead)
                    continue;
                if (cell.mcScale != 0) {
                    if (cell.mcScale > 1)
                        hasMultiRowMulticell = true;
                    if (!(cell.mcDx == 0 && (cell.mcDy == 0 || y == 0)))
                        continue;
                }
                const char32_t cp = cell.cp != 0 ? cell.cp : U' ';
                const CellRef ref{y, vx, cell.width, cell.mcScale, cell.mcWidth, cell.mcDy};
                pushMappedCp(cp, ref);
                if (cell.grapheme != 0 && cell.grapheme <= snap.graphemes.size()) {
                    for (char32_t extra : snap.graphemes[cell.grapheme - 1])
                        pushMappedCp(extra, ref);
                }
            }
        }

        if (r1 == drawRows - 1 && !snap.wrappedSuffix.empty()) {
            const CellRef offscreen{};
            for (char32_t cp : snap.wrappedSuffix)
                pushMappedCp(cp, offscreen);
        }

        if (!m_lineText.isEmpty()) {
            for (const QRegularExpression& rule : redaction->rules()) {
                QRegularExpressionMatchIterator it = rule.globalMatchView(QStringView(m_lineText));
                while (it.hasNext()) {
                    const QRegularExpressionMatch match = it.next();
                    const qsizetype start = match.capturedStart();
                    const qsizetype mlen = match.capturedLength();
                    if (start < 0 || mlen <= 0)
                        continue;
                    const qsizetype end = std::min(start + mlen, qsizetype(m_charCells.size()));
                    for (qsizetype u = start; u < end; ++u) {
                        const CellRef& ref = m_charCells[std::size_t(u)];
                        if (ref.row < 0 || ref.visualCol < 0)
                            continue;
                        if (ref.mcScale != 0) {
                            const int blockCols = std::max(1, int(ref.mcScale) * std::max(1, int(ref.mcWidth)));
                            const int remainingRows = std::max(1, int(ref.mcScale) - int(ref.mcDy));
                            const int maxRow = std::min(drawRows, ref.row + remainingRows);
                            const int maxCol = std::min(cols, ref.visualCol + blockCols);
                            for (int by = ref.row; by < maxRow; ++by) {
                                if (by > r1)
                                    m_multicellTouched[std::size_t(by)] = 1;
                                for (int bx = ref.visualCol; bx < maxCol; ++bx)
                                    m_mask[std::size_t(by) * std::size_t(cols) + std::size_t(bx)] = 1;
                            }
                        } else {
                            m_mask[std::size_t(ref.row) * std::size_t(cols) + std::size_t(ref.visualCol)] = 1;
                            if (ref.width == 2 && ref.visualCol + 1 < cols) {
                                m_mask[std::size_t(ref.row) * std::size_t(cols) + std::size_t(ref.visualCol + 1)] = 1;
                            }
                        }
                    }
                }
            }
        }

        const bool cacheable = allStamped && !touchedByMulticell && !hasMultiRowMulticell;
        for (int y = r0; y <= r1; ++y)
            finalizeRow(y, cacheable, groupHash);
    }
}

} // namespace AfterglowRender
