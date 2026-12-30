// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: LGPL-2.1-or-later

#include <AfterglowRender/Redaction.h>
#include <AfterglowRender/Snapshot.h>
#include <AfterglowVt/Terminal.h>

#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <string_view>

using namespace AfterglowRender;

namespace {

class RedactionNullHost : public AfterglowVt::ITerminalHost
{
public:
    void writeToPty(std::string_view) override
    {
    }
};

std::string maskRow(const RedactionCache& cache, int row, int cols)
{
    std::string out(std::size_t(cols), '.');
    for (int x = 0; x < cols; ++x) {
        if (cache.isRedacted(row, x))
            out[std::size_t(x)] = '#';
    }
    return out;
}

} // namespace

TEST(Redaction, InvalidPatternsAreSkippedWhileValidSiblingsApply)
{
    RedactionConfig cfg;
    cfg.enabled = true;
    cfg.mode = RedactionMode::Mask;
    cfg.maskChar = QStringLiteral("*");
    cfg.patterns = {QStringLiteral("[unclosed"), QStringLiteral("SECRET-[0-9]+"), QStringLiteral("(?P<bad"),
                    QStringLiteral("TOKEN_[A-Z]+")};

    QStringList warnings;
    const auto compiled = CompiledRedaction::compile(cfg, {}, &warnings);
    ASSERT_NE(compiled, nullptr);
    EXPECT_EQ(compiled->ruleCount(), 2u);
    EXPECT_EQ(warnings.size(), 2);

    EXPECT_EQ(compiled->redactText(QStringLiteral("keep SECRET-42 and TOKEN_ABC safe")),
              QStringLiteral("keep ********* and ********* safe"));
}

TEST(Redaction, ZeroLengthPatternsNeverHangOrRedact)
{
    RedactionConfig cfg;
    cfg.enabled = true;
    cfg.mode = RedactionMode::Block;
    cfg.patterns = {QStringLiteral("^"), QStringLiteral("(?=a)"), QStringLiteral("")};

    const auto compiled = CompiledRedaction::compile(cfg, {});
    ASSERT_NE(compiled, nullptr);
    EXPECT_EQ(compiled->redactText(QStringLiteral("abc")), QStringLiteral("abc"));

    RedactionNullHost host;
    AfterglowVt::Terminal term(16, 2, host);
    term.feed("abc");
    PaneSnapshot snap;
    snap.capture(term);

    RedactionCache cache;
    cache.update(snap, compiled.get());
    EXPECT_FALSE(cache.rowHasRedaction(0));
    EXPECT_FALSE(cache.rowHasRedaction(1));
}

TEST(Redaction, PresetsEscapeSpecialRegexCharactersAndAvoidFalsePositives)
{
    RedactionPresetContext ctx;
    ctx.username = QStringLiteral("alice.dev+1");
    ctx.homeDir = QStringLiteral("/home/alice.dev+1/");

    RedactionConfig cfg;
    cfg.enabled = true;
    cfg.mode = RedactionMode::Mask;
    cfg.maskChar = QStringLiteral("#");
    cfg.presets = {QStringLiteral("username"), QStringLiteral("home"),   QStringLiteral("email"),
                   QStringLiteral("ip"),       QStringLiteral("tokens"), QStringLiteral("no_such_preset")};

    QStringList warnings;
    const auto compiled = CompiledRedaction::compile(cfg, ctx, &warnings);
    ASSERT_NE(compiled, nullptr);
    EXPECT_EQ(warnings.size(), 1);

    // Special regex characters in username and home are treated literally.
    EXPECT_EQ(compiled->redactText(QStringLiteral("user=alice.dev+1 not aliceXdev1")),
              QStringLiteral("user=########### not aliceXdev1"));
    EXPECT_EQ(compiled->redactText(QStringLiteral("path=/home/alice.dev+1/work")),
              QStringLiteral("path=#################/work"));

    // Email matches real addresses but skips package versions like pkg@1.2.3.
    EXPECT_EQ(compiled->redactText(QStringLiteral("mail ops+prod@example.co.uk and pkg@1.2.3")),
              QStringLiteral("mail ###################### and pkg@1.2.3"));

    // IPv4 & IPv6 match valid addresses while ignoring invalid octets and C++ scopes.
    EXPECT_EQ(compiled->redactText(QStringLiteral("host 192.168.1.42 and 2001:db8::1 not 999.0.0.1 std::vector")),
              QStringLiteral("host ############ and ########### not 999.0.0.1 std::vector"));

    // Tokens redact Bearer, JWT, GitHub, AWS, API keys, and env values, while leaving git SHAs alone.
    const QString sha = QStringLiteral("deadbeef0123456789abcdef0123456789abcdef");
    EXPECT_EQ(compiled->redactText(QStringLiteral("commit ") + sha), QStringLiteral("commit ") + sha);
    EXPECT_EQ(compiled->redactText(QStringLiteral("Authorization: Bearer abcdef0123456789xyz")),
              QStringLiteral("Authorization: Bearer ###################"));
    EXPECT_EQ(compiled->redactText(QStringLiteral("API_KEY=supersecretvalue99")),
              QStringLiteral("API_KEY=##################"));
    EXPECT_EQ(compiled->redactText(QStringLiteral(R"({"api_key": "supersecretvalue99"})")),
              QStringLiteral(R"({"api_key": "##################"})"));
    EXPECT_EQ(compiled->redactText(QStringLiteral("password: 'mysecretpass123'")),
              QStringLiteral("password: '###############'"));
    EXPECT_EQ(compiled->redactText(QStringLiteral("ghp_1234567890abcdefghij123456")),
              QStringLiteral("##############################"));
    EXPECT_EQ(compiled->redactText(QStringLiteral("AKIAIOSFODNN7EXAMPLE")), QStringLiteral("####################"));

    // Empty username and root home are skipped safely without redacting everything.
    RedactionPresetContext emptyCtx;
    emptyCtx.username = QString();
    emptyCtx.homeDir = QStringLiteral("/");
    RedactionConfig emptyCfg;
    emptyCfg.presets = {QStringLiteral("username"), QStringLiteral("home")};
    const auto emptyCompiled = CompiledRedaction::compile(emptyCfg, emptyCtx);
    EXPECT_EQ(emptyCompiled->ruleCount(), 0u);
    EXPECT_EQ(emptyCompiled->redactText(QStringLiteral("/usr/bin/env")), QStringLiteral("/usr/bin/env"));
}

TEST(Redaction, TitleRedactionUsesModeCharactersAndHandlesSurrogatePairs)
{
    RedactionConfig cfg;
    cfg.patterns = {QStringLiteral("🔑secret")};

    cfg.mode = RedactionMode::Block;
    auto block = CompiledRedaction::compile(cfg, {});
    EXPECT_EQ(block->redactText(QStringLiteral("title: 🔑secret ok")),
              QStringLiteral("title: \u2588\u2588\u2588\u2588\u2588\u2588\u2588 ok"));

    cfg.mode = RedactionMode::Blur;
    auto blur = CompiledRedaction::compile(cfg, {});
    EXPECT_EQ(blur->redactText(QStringLiteral("title: 🔑secret ok")),
              QStringLiteral("title: \u2592\u2592\u2592\u2592\u2592\u2592\u2592 ok"));

    cfg.mode = RedactionMode::Mask;
    cfg.maskChar = QStringLiteral("\n"); // control char falls back to U+2022
    auto mask = CompiledRedaction::compile(cfg, {});
    EXPECT_EQ(mask->maskCodepoint(), U'\u2022');
    EXPECT_EQ(mask->redactText(QStringLiteral("title: 🔑secret ok")),
              QStringLiteral("title: \u2022\u2022\u2022\u2022\u2022\u2022\u2022 ok"));

    // Unpaired UTF-16 surrogates are rejected and fall back to U+2022.
    const QString loneHigh(1, QChar(0xD800));
    const QString loneLow(1, QChar(0xDC00));
    EXPECT_FALSE(isValidRedactionMaskChar(loneHigh));
    EXPECT_FALSE(isValidRedactionMaskChar(loneLow));
    EXPECT_TRUE(isValidRedactionMaskChar(QStringLiteral("\U0001F512")));
    cfg.maskChar = loneHigh;
    EXPECT_EQ(CompiledRedaction::compile(cfg, {})->maskCodepoint(), U'\u2022');
    cfg.maskChar = loneLow;
    EXPECT_EQ(CompiledRedaction::compile(cfg, {})->maskCodepoint(), U'\u2022');
}

TEST(Redaction, WideCharactersAndSoftWrappedLinesRedactAcrossAllSpanningRows)
{
    RedactionNullHost host;
    // Narrow 12-column terminal so an email and CJK secret soft-wrap across rows.
    AfterglowVt::Terminal term(12, 5, host);
    // Row 0..1: "id:alice@example.com" -> row 0 "id:alice@exa", row 1 "mple.com"
    term.feed("id:alice@example.com\r\n");
    // Row 2..3: wide CJK "a漢字secret" with wrap boundary hitting a wide char spacer head.
    // "0123456789a" (11 cols) + wide '漢' wraps to next row leaving spacer head at col 11!
    term.feed("0123456789a\xe6\xbc\xa2\xe5\xad\x97!");

    PaneSnapshot snap;
    snap.capture(term);
    ASSERT_TRUE(snap.isRowWrapped(0));
    ASSERT_FALSE(snap.isRowWrapped(1));
    ASSERT_TRUE(snap.isRowWrapped(2));
    ASSERT_FALSE(snap.isRowWrapped(3));
    EXPECT_TRUE(snap.at(11, 2).spacerHead);

    RedactionConfig cfg;
    cfg.patterns = {QStringLiteral("a\u6f22\u5b57")};
    cfg.presets = {QStringLiteral("email")};
    const auto compiled = CompiledRedaction::compile(cfg, {});

    RedactionCache cache;
    cache.update(snap, compiled.get());

    // "id:" (cols 0..2) unredacted; "alice@exa" (cols 3..11) redacted on row 0.
    EXPECT_EQ(maskRow(cache, 0, 12), "...#########");
    // "mple.com" (cols 0..7) redacted on row 1; trailing blanks unredacted.
    EXPECT_EQ(maskRow(cache, 1, 12), "########....");
    // "a" at col 10 on row 2 redacted; spacer head at col 11 skipped; "漢字" occupies cols 0..3 (2 wide chars) on
    // row 3.
    EXPECT_EQ(maskRow(cache, 2, 12), "..........#.");
    EXPECT_EQ(maskRow(cache, 3, 12), "####........");

    // Underlying VT terminal buffer remains completely untouched.
    EXPECT_EQ(term.text(AfterglowVt::Terminal::TextScope::Screen),
              "id:alice@example.com\n0123456789a\xe6\xbc\xa2\xe5\xad\x97!");
}

TEST(Redaction, ViewportBoundaryWrappedSecretStillRedactsVisiblePart)
{
    RedactionNullHost host;
    AfterglowVt::TerminalOptions opts;
    opts.maxScrollback = 100;
    AfterglowVt::Terminal term(10, 3, host, opts);
    // Write a wrapped email across 2 rows, then scroll it halfway off the top of the viewport.
    term.feed("user@example.org\r\n");
    term.feed("line2\r\n");
    term.feed("line3");
    // Viewport now shows: row 0 = "le.org" (continuation of scrolled-off "user@examp"), row 1 = "line2", row 2 =
    // "line3".

    PaneSnapshot snap;
    snap.capture(term);
    EXPECT_FALSE(snap.wrappedPrefix.empty());

    RedactionConfig cfg;
    cfg.presets = {QStringLiteral("email")};
    const auto compiled = CompiledRedaction::compile(cfg, {});

    RedactionCache cache;
    cache.update(snap, compiled.get());
    EXPECT_EQ(maskRow(cache, 0, 10), "######....");
    EXPECT_EQ(maskRow(cache, 1, 10), "..........");
    EXPECT_EQ(maskRow(cache, 2, 10), "..........");
}

TEST(Redaction, DirtyLineCacheSkipsUnchangedLinesAndInvalidatesOnEditScrollOrConfigChange)
{
    RedactionNullHost host;
    AfterglowVt::Terminal term(24, 4, host);
    term.feed("row0 safe\r\n");
    term.feed("row1 alice@example.com\r\n");
    term.feed("row2 safe\r\n");
    term.feed("row3 10.0.0.1");

    PaneSnapshot snap;
    snap.capture(term);

    RedactionConfig cfg;
    cfg.presets = {QStringLiteral("email"), QStringLiteral("ip")};
    const auto rules1 = CompiledRedaction::compile(cfg, {});

    RedactionCache cache;
    // Frame 1: cold cache scans all 4 lines.
    cache.update(snap, rules1.get());
    EXPECT_EQ(cache.lastLinesScanned(), 4u);
    EXPECT_EQ(cache.lastLinesReused(), 0u);
    EXPECT_TRUE(cache.rowHasRedaction(1));
    EXPECT_TRUE(cache.rowHasRedaction(3));

    // Frame 2: identical snapshot reuses all 4 lines with 0 scans.
    snap.capture(term);
    cache.update(snap, rules1.get());
    EXPECT_EQ(cache.lastLinesScanned(), 0u);
    EXPECT_EQ(cache.lastLinesReused(), 4u);

    // Frame 3: edit only row 2 -> scans only 1 dirty line, reuses 3.
    term.feed("\x1b[3;1Hrow2 bob@example.com");
    snap.capture(term);
    cache.update(snap, rules1.get());
    EXPECT_EQ(cache.lastLinesScanned(), 1u);
    EXPECT_EQ(cache.lastLinesReused(), 3u);
    EXPECT_TRUE(cache.rowHasRedaction(2));

    // Frame 4: scroll up by 1 line (append new line at bottom) -> reuses 3 shifted lines, scans only the 1 new line!
    term.feed("\x1b[4;1H\r\nrow4 clean");
    snap.capture(term);
    cache.update(snap, rules1.get());
    EXPECT_EQ(cache.lastLinesScanned(), 1u);
    EXPECT_EQ(cache.lastLinesReused(), 3u);
    EXPECT_TRUE(cache.rowHasRedaction(0)); // former row 1 (alice@example.com)
    EXPECT_TRUE(cache.rowHasRedaction(1)); // former row 2 (bob@example.com)
    EXPECT_TRUE(cache.rowHasRedaction(2)); // former row 3 (10.0.0.1)
    EXPECT_FALSE(cache.rowHasRedaction(3)); // new row 4

    // Frame 5: config revision change invalidates all cached rows.
    cfg.mode = RedactionMode::Blur;
    const auto rules2 = CompiledRedaction::compile(cfg, {});
    cache.update(snap, rules2.get());
    EXPECT_EQ(cache.lastLinesScanned(), 4u);
    EXPECT_EQ(cache.lastLinesReused(), 0u);

    // Frame 6: turning redaction off clears active mask cleanly.
    cache.update(snap, nullptr);
    EXPECT_FALSE(cache.active());
    EXPECT_FALSE(cache.rowHasRedaction(0));
}

TEST(Redaction, BottomViewportWrappedSuffixRedactsVisiblePrefix)
{
    RedactionNullHost host;
    AfterglowVt::TerminalOptions opts;
    opts.maxScrollback = 100;
    AfterglowVt::Terminal term(10, 3, host, opts);
    // Row 0: "top1", Row 1: "top2", Rows 2..3: wrapped "user@example.org" ("user@examp" + "le.org").
    // After feeding row 3, scroll up by 1 line so the viewport shows rows 0..2:
    // row 2 has "user@examp" with "le.org" off-screen below (wrappedSuffix).
    term.feed("top1\r\n");
    term.feed("top2\r\n");
    term.feed("user@example.org");
    term.scrollViewport(1);

    PaneSnapshot snap;
    snap.capture(term);
    ASSERT_TRUE(snap.isRowWrapped(2));
    EXPECT_FALSE(snap.wrappedSuffix.empty());

    RedactionConfig cfg;
    cfg.presets = {QStringLiteral("email")};
    const auto compiled = CompiledRedaction::compile(cfg, {});

    RedactionCache cache;
    cache.update(snap, compiled.get());
    EXPECT_EQ(maskRow(cache, 0, 10), "..........");
    EXPECT_EQ(maskRow(cache, 1, 10), "..........");
    EXPECT_EQ(maskRow(cache, 2, 10), "##########");
}

TEST(Redaction, BidiReorderedRowsRedactMatchingVisualColumns)
{
    RedactionNullHost host;
    AfterglowVt::TerminalOptions opts;
    opts.bidi = AfterglowVt::BidiMode::Auto;
    AfterglowVt::Terminal term(24, 2, host, opts);
    // Hebrew RTL prefix followed by an LTR secret: visual order puts the LTR run on the left.
    // "שלום SECRET-42"
    term.feed("\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d SECRET-42");

    PaneSnapshot snap;
    snap.capture(term);

    RedactionConfig cfg;
    cfg.patterns = {QStringLiteral("SECRET-[0-9]+")};
    const auto compiled = CompiledRedaction::compile(cfg, {});

    RedactionCache cache;
    cache.update(snap, compiled.get());
    ASSERT_TRUE(cache.rowHasRedaction(0));

    // Verify every visual cell whose character belongs to "SECRET-42" is redacted
    // and every visual cell holding Hebrew characters is NOT redacted.
    int redactedCount = 0;
    int hebrewVisibleCount = 0;
    for (int col = 0; col < snap.cols; ++col) {
        const SnapshotCell& cell = snap.at(col, 0);
        if (cell.cp >= 0x05D0 && cell.cp <= 0x05EA) {
            EXPECT_FALSE(cache.isRedacted(0, col)) << "Hebrew cell at visual col " << col;
            ++hebrewVisibleCount;
        } else if ((cell.cp >= 'A' && cell.cp <= 'Z') || cell.cp == '-' || (cell.cp >= '0' && cell.cp <= '9')) {
            EXPECT_TRUE(cache.isRedacted(0, col)) << "Secret cell at visual col " << col;
            ++redactedCount;
        }
    }
    EXPECT_EQ(hebrewVisibleCount, 4);
    EXPECT_EQ(redactedCount, 9);
}

TEST(Redaction, MulticellPartialTopRowDoesNotOverRedactBelowAndInvalidatesCache)
{
    RedactionNullHost host;
    AfterglowVt::TerminalOptions opts;
    opts.maxScrollback = 100;
    AfterglowVt::Terminal term(20, 4, host, opts);
    // Emit a scale-2 OSC 66 multicell "KEY" (2 rows x 6 cols) followed by safe text on row 2.
    term.feed("\x1b]66;s=2;KEY\x07\r\n\r\nsafe-below\r\nline4");

    PaneSnapshot snap;
    snap.capture(term);

    RedactionConfig cfg;
    cfg.patterns = {QStringLiteral("KEY")};
    const auto compiled = CompiledRedaction::compile(cfg, {});

    RedactionCache cache;
    cache.update(snap, compiled.get());
    // Full scale-2 multicell spans rows 0 and 1, cols 0..5, and leaves row 2 ("safe-below") intact.
    EXPECT_EQ(maskRow(cache, 0, 10), "######....");
    EXPECT_EQ(maskRow(cache, 1, 10), "######....");
    EXPECT_EQ(maskRow(cache, 2, 10), "..........");

    // Push the top half of the multicell into scrollback so row 0 holds only the mcDy == 1 bottom half,
    // and row 1 holds "safe-below". Redacting the visible bottom half must NOT bleed into row 1!
    term.feed("\r\nline5");
    snap.capture(term);
    ASSERT_GT(snap.at(0, 0).mcScale, 1u);
    ASSERT_EQ(snap.at(0, 0).mcDy, 1u);

    cache.update(snap, compiled.get());
    EXPECT_EQ(maskRow(cache, 0, 10), "######....");
    EXPECT_EQ(maskRow(cache, 1, 10), "..........");

    // Erase row 0 (CSI 2K) and replace with non-matching text: rows previously touched by a
    // multi-row multicell must not reuse stale cached masks.
    term.feed("\x1b[1;1H\x1b[2Kclear");
    snap.capture(term);
    cache.update(snap, compiled.get());
    EXPECT_FALSE(cache.rowHasRedaction(0));
    EXPECT_FALSE(cache.rowHasRedaction(1));

    // Also test a live multi-row multicell at row 0..1 being overwritten on row 0:
    // row 1's cached mask from row 0's previous multicell must clear completely.
    AfterglowVt::Terminal term2(20, 4, host, opts);
    term2.feed("\x1b]66;s=2;KEY\x07\r\n\r\nsafe");
    snap.capture(term2);
    cache.update(snap, compiled.get());
    EXPECT_EQ(maskRow(cache, 0, 10), "######....");
    EXPECT_EQ(maskRow(cache, 1, 10), "######....");

    term2.feed("\x1b[1;1Hclear");
    snap.capture(term2);
    cache.update(snap, compiled.get());
    EXPECT_FALSE(cache.rowHasRedaction(0));
    EXPECT_FALSE(cache.rowHasRedaction(1));
}

TEST(Redaction, PathologicalBacktrackingPatternTerminatesQuickly)
{
    RedactionConfig cfg;
    cfg.patterns = {QStringLiteral("(a+)+b")};
    const auto compiled = CompiledRedaction::compile(cfg, {});
    ASSERT_NE(compiled, nullptr);
    ASSERT_EQ(compiled->ruleCount(), 1u);

    const QString hostile = QString(500, QLatin1Char('a')) + QLatin1Char('c');
    const auto start = std::chrono::steady_clock::now();
    const QString result = compiled->redactText(hostile);
    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    EXPECT_EQ(result, hostile);
    EXPECT_LT(elapsedMs, 500);
}

TEST(Redaction, ValidatePatternReportsOffsetsAndValidatesPcre2Syntax)
{
    const RedactionPatternValidation empty = validateRedactionPattern(QString());
    EXPECT_FALSE(empty.valid);
    EXPECT_FALSE(empty.message.isEmpty());

    const RedactionPatternValidation valid = validateRedactionPattern(QStringLiteral(R"(PROJ-\d{4})"));
    EXPECT_TRUE(valid.valid);
    EXPECT_TRUE(valid.errorString.isEmpty());
    EXPECT_TRUE(valid.message.isEmpty());

    const RedactionPatternValidation invalid = validateRedactionPattern(QStringLiteral("(?P<secret>[0-9"));
    EXPECT_FALSE(invalid.valid);
    EXPECT_GE(invalid.errorOffset, 0);
    EXPECT_FALSE(invalid.errorString.isEmpty());
    EXPECT_TRUE(invalid.message.contains(QStringLiteral("Invalid regular expression at character")));

    EXPECT_TRUE(isValidRedactionMaskScalar(QStringLiteral("*")));
    EXPECT_TRUE(isValidRedactionMaskScalar(QStringLiteral("\u2022")));
    EXPECT_FALSE(isValidRedactionMaskScalar(QString()));
    EXPECT_FALSE(isValidRedactionMaskScalar(QStringLiteral(" ")));
    EXPECT_FALSE(isValidRedactionMaskScalar(QStringLiteral("**")));
    EXPECT_FALSE(isValidRedactionMaskScalar(QStringLiteral("\u0301")));
}

TEST(Redaction, TemporaryPatternsCombineWithPersistentPatternsAndPresets)
{
    RedactionConfig cfg;
    cfg.enabled = true;
    cfg.mode = RedactionMode::Mask;
    cfg.maskChar = QStringLiteral("*");
    cfg.presets = {QStringLiteral("email")};
    for (int i = 0; i < MaxRedactionPatterns; ++i)
        cfg.patterns.append(QStringLiteral("SAVED-%1\\b").arg(i));
    cfg.temporaryPatterns = {QStringLiteral("PROJ-[0-9]{4}"), QStringLiteral("staging\\.internal")};

    QStringList warnings;
    const auto compiled = CompiledRedaction::compile(cfg, {}, &warnings);
    ASSERT_NE(compiled, nullptr);
    EXPECT_TRUE(warnings.isEmpty());
    EXPECT_EQ(compiled->ruleCount(), std::size_t(1 + MaxRedactionPatterns + 2));

    EXPECT_EQ(compiled->redactText(QStringLiteral("mail a@b.co SAVED-0 PROJ-4821 staging.internal")),
              QStringLiteral("mail ****** ******* ********* ****************"));
}
