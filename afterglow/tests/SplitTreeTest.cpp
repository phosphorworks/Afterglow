// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CloseConfirm.h"
#include "PaneDropTarget.h"
#include "SplitTree.h"
#include "app/LaunchCli.h"

#include <QJsonObject>
#include <QString>

#include <gtest/gtest.h>

using Afterglow::Pane;
using Afterglow::SplitTree;

namespace {
// The tree never dereferences panes; distinct addresses are enough.
Pane* fake(std::uintptr_t n)
{
    return reinterpret_cast<Pane*>(n * 16);
}
} // namespace

TEST(SplitTree, SplitAndRemove)
{
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.layout(QRect(0, 0, 201, 100), 1);
    EXPECT_EQ(t.paneCount(), 2);
    EXPECT_EQ(t.rectOf(fake(1)), QRect(0, 0, 100, 100));
    EXPECT_EQ(t.rectOf(fake(2)), QRect(101, 0, 100, 100));
    ASSERT_EQ(t.dividers().size(), 1u);
    EXPECT_EQ(t.dividers()[0].rect, QRect(100, 0, 1, 100));

    EXPECT_TRUE(t.remove(fake(1)));
    t.layout(QRect(0, 0, 201, 100), 1);
    EXPECT_EQ(t.rectOf(fake(2)), QRect(0, 0, 201, 100));
    EXPECT_FALSE(t.remove(fake(2))); // the last pane stays
}

TEST(SplitTree, DragDividerRespectsMinimum)
{
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.layout(QRect(0, 0, 201, 100), 1);
    const auto d = t.dividerAt(QPoint(101, 50), 3);
    ASSERT_TRUE(d.has_value());
    EXPECT_FALSE(d->vertical);

    t.dragDivider(*d, QPoint(150, 50), 1, QSize(40, 20));
    t.layout(QRect(0, 0, 201, 100), 1);
    EXPECT_EQ(t.rectOf(fake(1)).width(), 150);

    t.dragDivider(*d, QPoint(195, 50), 1, QSize(40, 20)); // too far: clamped
    t.layout(QRect(0, 0, 201, 100), 1);
    EXPECT_EQ(t.rectOf(fake(2)).width(), 40);

    EXPECT_FALSE(t.dividerAt(QPoint(20, 50), 3).has_value());
}

TEST(SplitTree, NeighborAndEqualize)
{
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.split(fake(2), fake(3), SplitTree::Direction::Down);
    t.split(fake(1), fake(4), SplitTree::Direction::Right);
    t.layout(QRect(0, 0, 300, 100), 0);
    EXPECT_EQ(t.neighbor(fake(1), SplitTree::Neighbor::Right), fake(4));
    EXPECT_EQ(t.neighbor(fake(3), SplitTree::Neighbor::Up), fake(2));
    EXPECT_EQ(t.neighbor(fake(1), SplitTree::Neighbor::Left), nullptr);

    // Three columns side by side get a third of the width each.
    t.equalize();
    t.layout(QRect(0, 0, 300, 100), 0);
    EXPECT_EQ(t.rectOf(fake(1)).width(), 100);
    EXPECT_EQ(t.rectOf(fake(4)).width(), 100);
    EXPECT_EQ(t.rectOf(fake(2)).width(), 100);
}

TEST(SplitTree, SplitLeftAndUpPutTheNewPaneFirst)
{
    Pane* a = fake(1);
    Pane* b = fake(2);
    Pane* c = fake(3);
    SplitTree t(a);
    t.split(a, b, SplitTree::Direction::Left);
    t.layout(QRect(0, 0, 201, 100), 1);
    EXPECT_LT(t.rectOf(b).x(), t.rectOf(a).x());
    EXPECT_EQ(t.rectOf(a).y(), t.rectOf(b).y());
    t.split(a, c, SplitTree::Direction::Up);
    t.layout(QRect(0, 0, 201, 101), 1);
    EXPECT_LT(t.rectOf(c).y(), t.rectOf(a).y());
    EXPECT_EQ(t.rectOf(c).x(), t.rectOf(a).x());
}

TEST(SplitTree, ZoomPreservesTopologyRatiosAndNavigation)
{
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.split(fake(2), fake(3), SplitTree::Direction::Down);
    t.layout(QRect(0, 0, 401, 201), 1);
    ASSERT_TRUE(t.resizePane(fake(1), SplitTree::Neighbor::Right, 40, 1, QSize(40, 20)));
    t.layout(QRect(0, 0, 401, 201), 1);
    const QRect original = t.rectOf(fake(1));
    Pane* neighbor = t.neighbor(fake(1), SplitTree::Neighbor::Right);
    t.setZoomedPane(fake(1));
    EXPECT_EQ(t.paneCount(), 3);
    EXPECT_EQ(t.rectOf(fake(1)), QRect(0, 0, 401, 201));
    EXPECT_TRUE(t.rectOf(fake(2)).isEmpty());
    EXPECT_EQ(t.paneAt(QPoint(350, 150)), fake(1));
    EXPECT_TRUE(t.dividers().empty());
    EXPECT_EQ(t.neighbor(fake(1), SplitTree::Neighbor::Right), neighbor);
    EXPECT_FALSE(t.resizePane(fake(1), SplitTree::Neighbor::Right, 20, 1, QSize(40, 20)));
    t.setZoomedPane(nullptr);
    t.layout(QRect(0, 0, 401, 201), 1);
    EXPECT_EQ(t.rectOf(fake(1)), original);
    EXPECT_EQ(t.dividers().size(), 2u);
    t.setZoomedPane(fake(3));
    t.layout(QRect(0, 0, 801, 401), 1);
    EXPECT_EQ(t.rectOf(fake(3)), QRect(0, 0, 801, 401));
    t.setZoomedPane(nullptr);
    t.layout(QRect(0, 0, 801, 401), 1);
    EXPECT_EQ(t.rectOf(fake(1)).width(), 2 * original.width());
    t.setZoomedPane(fake(3));
    EXPECT_TRUE(t.remove(fake(3)));
    EXPECT_EQ(t.zoomedPane(), nullptr);
}

TEST(SplitTree, KeyboardResizeClampsNestedMinimumSizes)
{
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.split(fake(2), fake(3), SplitTree::Direction::Right);
    t.layout(QRect(0, 0, 401, 201), 1);
    EXPECT_TRUE(t.resizePane(fake(1), SplitTree::Neighbor::Right, 1000, 1, QSize(40, 20)));
    t.layout(QRect(0, 0, 401, 201), 1);
    EXPECT_GE(t.rectOf(fake(2)).width(), 40);
    EXPECT_GE(t.rectOf(fake(3)).width(), 40);
    EXPECT_FALSE(t.resizePane(fake(1), SplitTree::Neighbor::Right, 1000, 1, QSize(40, 20)));
    EXPECT_TRUE(t.resizePane(fake(1), SplitTree::Neighbor::Left, 1000, 1, QSize(40, 20)));
    t.layout(QRect(0, 0, 401, 201), 1);
    EXPECT_EQ(t.rectOf(fake(1)).width(), 40);
    t.split(fake(1), fake(4), SplitTree::Direction::Down);
    t.layout(QRect(0, 0, 401, 201), 1);
    EXPECT_TRUE(t.resizePane(fake(4), SplitTree::Neighbor::Up, 30, 1, QSize(40, 20)));
    t.layout(QRect(0, 0, 401, 201), 1);
    EXPECT_EQ(t.rectOf(fake(4)).height(), 130);
    EXPECT_TRUE(t.resizePane(fake(1), SplitTree::Neighbor::Down, 1000, 1, QSize(40, 20)));
    t.layout(QRect(0, 0, 401, 201), 1);
    EXPECT_EQ(t.rectOf(fake(4)).height(), 20);
}

TEST(SplitTree, SwapPreservesTopologyAndClearsZoom)
{
    SplitTree tree(fake(1));
    tree.split(fake(1), fake(2), SplitTree::Direction::Right);
    tree.split(fake(2), fake(3), SplitTree::Direction::Down);
    tree.layout(QRect(0, 0, 301, 201), 1);
    const auto first = tree.rectOf(fake(1)), second = tree.rectOf(fake(3));
    tree.setZoomedPane(fake(1));
    ASSERT_TRUE(tree.swap(fake(1), fake(3)));
    tree.layout(QRect(0, 0, 301, 201), 1);
    EXPECT_EQ(tree.rectOf(fake(3)), first);
    EXPECT_EQ(tree.rectOf(fake(1)), second);
    EXPECT_EQ(tree.zoomedPane(), nullptr);
    EXPECT_EQ(tree.paneCount(), 3);
    EXPECT_FALSE(tree.swap(fake(1), fake(9)));
    EXPECT_FALSE(tree.swap(fake(1), fake(1)));
}

TEST(SplitTree, RotationCyclesPanesThroughAnUnchangedLayout)
{
    SplitTree single(fake(1));
    EXPECT_FALSE(single.rotate(true));
    SplitTree tree(fake(1));
    tree.split(fake(1), fake(2), SplitTree::Direction::Right, 0.3);
    tree.split(fake(2), fake(3), SplitTree::Direction::Down);
    const QRect area(0, 0, 301, 201);
    tree.layout(area, 1);
    const QRect slots[] = {tree.rectOf(fake(1)), tree.rectOf(fake(2)), tree.rectOf(fake(3))};
    tree.setZoomedPane(fake(2));
    ASSERT_TRUE(tree.rotate(true));
    tree.layout(area, 1);
    // Each pane takes the next slot in reading order; the last wraps to the first.
    EXPECT_EQ(tree.rectOf(fake(3)), slots[0]);
    EXPECT_EQ(tree.rectOf(fake(1)), slots[1]);
    EXPECT_EQ(tree.rectOf(fake(2)), slots[2]);
    EXPECT_EQ(tree.zoomedPane(), nullptr);
    ASSERT_TRUE(tree.rotate(false));
    tree.layout(area, 1);
    EXPECT_EQ(tree.rectOf(fake(1)), slots[0]);
    EXPECT_EQ(tree.rectOf(fake(2)), slots[1]);
    EXPECT_EQ(tree.rectOf(fake(3)), slots[2]);
    EXPECT_EQ(tree.paneCount(), 3);
}

TEST(SplitTree, LayoutRoundTripRetainsNestedRatios)
{
    SplitTree original(fake(1));
    original.split(fake(1), fake(2), SplitTree::Direction::Right);
    original.split(fake(2), fake(3), SplitTree::Direction::Down);
    original.layout(QRect(0, 0, 1200, 800), 2);
    ASSERT_TRUE(original.resizePane(fake(1), SplitTree::Neighbor::Right, 100, 2, QSize(40, 20)));
    original.layout(QRect(0, 0, 1200, 800), 2);
    const auto encode = [](Pane* p) {
        return QJsonObject{{QStringLiteral("id"), QString::number(reinterpret_cast<quintptr>(p))}};
    };
    const auto saved = original.snapshot(encode);
    auto restored = SplitTree::restore(saved, [](const QJsonObject& p) {
        return reinterpret_cast<Pane*>(p[QStringLiteral("id")].toString().toULongLong());
    });
    ASSERT_NE(restored, nullptr);
    restored->layout(QRect(0, 0, 1200, 800), 2);
    EXPECT_EQ(restored->snapshot(encode), saved);
    for (std::uintptr_t n : {1, 2, 3})
        EXPECT_EQ(restored->rectOf(fake(n)), original.rectOf(fake(n)));
    EXPECT_EQ(restored->paneCount(), 3);
}

TEST(SplitTree, NullIsNeverAPane)
{
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.layout(QRect(0, 0, 201, 100), 1);
    // Inner nodes hold no pane: null must not match the root split.
    EXPECT_FALSE(t.contains(nullptr));
    EXPECT_TRUE(t.rectOf(nullptr).isNull());
    EXPECT_FALSE(t.resizePane(nullptr, SplitTree::Neighbor::Right, 10, 1, QSize(10, 10)));
    t.split(nullptr, fake(3), SplitTree::Direction::Down);
    EXPECT_EQ(t.paneCount(), 2);
}

TEST(SplitTree, DividerDragStopsWhenAnotherSplitTakesItsPlace)
{
    // 1 | (2 / 3): the right side is a vertical split.
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.split(fake(2), fake(3), SplitTree::Direction::Down);
    t.layout(QRect(0, 0, 201, 101), 1);
    const auto d = t.dividerAt(QPoint(100, 50), 0);
    ASSERT_TRUE(d.has_value());
    ASSERT_FALSE(d->vertical);
    // Closing pane 1 moves the (2 / 3) split into the root node's place.
    ASSERT_TRUE(t.remove(fake(1)));
    t.layout(QRect(0, 0, 201, 101), 1);
    const QRect before = t.rectOf(fake(2));
    t.dragDivider(*d, QPoint(150, 80), 1, QSize(10, 10));
    t.layout(QRect(0, 0, 201, 101), 1);
    EXPECT_EQ(t.rectOf(fake(2)), before);
}

TEST(SplitTree, SplitKeepsBothSidesAtTheMinimum)
{
    SplitTree t(fake(1));
    t.layout(QRect(0, 0, 201, 100), 1);
    t.split(fake(1), fake(2), SplitTree::Direction::Right, 0.0004, 1, QSize(40, 20));
    t.layout(QRect(0, 0, 201, 100), 1);
    EXPECT_EQ(t.rectOf(fake(2)).width(), 40);
    // Without a minimum, a fraction too small to keep still saves as a ratio below 1.
    SplitTree u(fake(1));
    u.split(fake(1), fake(2), SplitTree::Direction::Down, 1e-17);
    const auto ratio = u.snapshot([](Pane*) {
                            return QJsonObject{};
                        })[QStringLiteral("ratio")]
                           .toDouble();
    EXPECT_GT(ratio, 0.0);
    EXPECT_LT(ratio, 1.0);
}

TEST(SplitTree, PreorderGoesBothWays)
{
    // 1 | (2 over 3), as a mux session's layout keeps it.
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right, 0.25);
    t.split(fake(2), fake(3), SplitTree::Direction::Down);
    const auto nodes = t.preorder();
    ASSERT_EQ(nodes.size(), 5u);
    EXPECT_EQ(nodes[0].pane, nullptr);
    EXPECT_FALSE(nodes[0].vertical);
    EXPECT_DOUBLE_EQ(nodes[0].ratio, 0.75);
    EXPECT_EQ(nodes[1].pane, fake(1));
    EXPECT_EQ(nodes[2].pane, nullptr);
    EXPECT_TRUE(nodes[2].vertical);
    EXPECT_EQ(nodes[3].pane, fake(2));
    EXPECT_EQ(nodes[4].pane, fake(3));
    const auto back = SplitTree::fromPreorder(nodes);
    ASSERT_TRUE(back);
    back->layout(QRect(0, 0, 401, 201), 1);
    t.layout(QRect(0, 0, 401, 201), 1);
    for (std::uintptr_t n = 1; n <= 3; ++n)
        EXPECT_EQ(back->rectOf(fake(n)), t.rectOf(fake(n)));

    // A tree as deep as a session's pane limit: each split is the first half
    // of the one before.
    std::vector<SplitTree::PreorderNode> deep;
    for (std::uintptr_t n = 1; n < 256; ++n)
        deep.push_back({nullptr, n % 2 == 0, 0.5});
    for (std::uintptr_t n = 1; n <= 256; ++n)
        deep.push_back({fake(n), false, 0.5});
    const auto chain = SplitTree::fromPreorder(deep);
    ASSERT_TRUE(chain);
    EXPECT_EQ(chain->paneCount(), 256);
    EXPECT_EQ(chain->preorder().size(), deep.size());

    // What is no single whole tree.
    EXPECT_FALSE(SplitTree::fromPreorder({}));
    EXPECT_FALSE(SplitTree::fromPreorder({{nullptr, false, 0.5}, {fake(1), false, 0.5}}));
    EXPECT_FALSE(SplitTree::fromPreorder({{fake(1), false, 0.5}, {fake(2), false, 0.5}}));
    EXPECT_FALSE(SplitTree::fromPreorder({{nullptr, false, 1.0}, {fake(1), false, 0.5}, {fake(2), false, 0.5}}));
}

namespace {
QJsonObject leaf(const QString& id)
{
    return {{QStringLiteral("pane"), QJsonObject{{QStringLiteral("id"), id}}}};
}

QJsonObject splitOf(const QString& direction, double ratio, const QJsonObject& first, const QJsonObject& second)
{
    return {{QStringLiteral("direction"), direction},
            {QStringLiteral("ratio"), ratio},
            {QStringLiteral("first"), first},
            {QStringLiteral("second"), second}};
}

/// The pane of a leaf by its number, none for "gone".
Pane* paneOf(const QJsonObject& pane)
{
    const QString id = pane.value(QStringLiteral("id")).toString();
    return id == QLatin1String("gone") ? nullptr : fake(id.toULongLong());
}

QJsonObject idOf(Pane* pane)
{
    return {{QStringLiteral("id"), QString::number(reinterpret_cast<std::uintptr_t>(pane) / 16)}};
}
} // namespace

// A leaf that the factory gives no pane goes: the other side of its split
// takes the split's place, also inside another split.
TEST(SplitTree, ARestoredLeafWithoutAPaneGoes)
{
    const QRect area(0, 0, 200, 100);
    for (const QJsonObject& tree :
         {splitOf(QStringLiteral("right"), 0.3, leaf(QStringLiteral("gone")), leaf(QStringLiteral("2"))),
          splitOf(QStringLiteral("right"), 0.3, leaf(QStringLiteral("2")), leaf(QStringLiteral("gone")))}) {
        const auto t = SplitTree::restore(tree, paneOf);
        ASSERT_NE(t, nullptr);
        EXPECT_EQ(t->paneCount(), 1);
        t->layout(area, 2);
        EXPECT_EQ(t->rectOf(fake(2)), area);
        EXPECT_EQ(t->snapshot(idOf), leaf(QStringLiteral("2")));
    }
    // 1 / (gone | 3): the split of 1 and 3 keeps its direction and ratio.
    const auto nested = SplitTree::restore(
        splitOf(QStringLiteral("down"), 0.25, leaf(QStringLiteral("1")),
                splitOf(QStringLiteral("right"), 0.5, leaf(QStringLiteral("gone")), leaf(QStringLiteral("3")))),
        paneOf);
    ASSERT_NE(nested, nullptr);
    EXPECT_EQ(nested->paneCount(), 2);
    EXPECT_EQ(nested->snapshot(idOf),
              splitOf(QStringLiteral("down"), 0.25, leaf(QStringLiteral("1")), leaf(QStringLiteral("3"))));
}

// A tree whose leaves all have no pane is empty, and safe to use.
TEST(SplitTree, AnEmptyRestoredTreeIsSafe)
{
    const auto t = SplitTree::restore(
        splitOf(QStringLiteral("right"), 0.5, leaf(QStringLiteral("gone")), leaf(QStringLiteral("gone"))),
        [](const QJsonObject&) -> Pane* {
            return nullptr;
        });
    ASSERT_NE(t, nullptr);
    EXPECT_EQ(t->paneCount(), 0);
    t->layout(QRect(0, 0, 100, 100), 2);
    t->equalize();
    EXPECT_FALSE(t->rotate(true));
    EXPECT_TRUE(t->snapshot([](Pane*) {
                     return QJsonObject{};
                 }).isEmpty());
}

// A ratio from a file or a session keeps the bounds of split(): each side
// has a pixel.
TEST(SplitTree, RestoredRatiosKeepTheBoundsOfSplit)
{
    const auto t = SplitTree::restore(
        splitOf(QStringLiteral("right"), 1e-9, leaf(QStringLiteral("1")), leaf(QStringLiteral("2"))), paneOf);
    ASSERT_NE(t, nullptr);
    EXPECT_DOUBLE_EQ(t->snapshot(idOf).value(QStringLiteral("ratio")).toDouble(), 0.001);
    const auto fromNodes =
        SplitTree::fromPreorder({{nullptr, false, 1e-9}, {fake(1), false, 0.5}, {fake(2), false, 0.5}});
    ASSERT_NE(fromNodes, nullptr);
    ASSERT_EQ(fromNodes->preorder().size(), 3u);
    EXPECT_DOUBLE_EQ(fromNodes->preorder()[0].ratio, 0.001);
    fromNodes->layout(QRect(0, 0, 1000, 100), 0);
    EXPECT_GE(fromNodes->rectOf(fake(1)).width(), 1);
}

TEST(SplitTree, AutoSplitDirectionPrefersLongerAxis)
{
    SplitTree t(fake(1));
    // Unlaid-out tree and absent/null panes give no direction.
    EXPECT_EQ(t.autoSplitDirection(fake(1)), std::nullopt);
    EXPECT_EQ(t.autoSplitDirection(fake(9)), std::nullopt);
    EXPECT_EQ(t.autoSplitDirection(nullptr), std::nullopt);

    // Wide rectangle splits right.
    t.layout(QRect(0, 0, 800, 400), 2);
    EXPECT_EQ(t.autoSplitDirection(fake(1)), SplitTree::Direction::Right);

    // Square rectangle splits right (width >= height).
    t.layout(QRect(0, 0, 400, 400), 2);
    EXPECT_EQ(t.autoSplitDirection(fake(1)), SplitTree::Direction::Right);

    // Tall rectangle splits down.
    t.layout(QRect(0, 0, 300, 600), 2);
    EXPECT_EQ(t.autoSplitDirection(fake(1)), SplitTree::Direction::Down);

    // After splitting a wide area into two tall halves, each half splits down,
    // even while one pane is zoomed to fill the wide window.
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.layout(QRect(0, 0, 600, 500), 0);
    EXPECT_EQ(t.autoSplitDirection(fake(1)), SplitTree::Direction::Down);
    t.setZoomedPane(fake(1));
    t.layout(QRect(0, 0, 600, 500), 0);
    EXPECT_EQ(t.autoSplitDirection(fake(1)), SplitTree::Direction::Down);
}

TEST(SplitTree, ConsecutiveAutoSplitsAndZoomedAutoSplit)
{
    // Consecutive auto splits alternate axes as each new leaf is laid out.
    SplitTree t(fake(1));
    const QRect area(0, 0, 800, 500);
    t.layout(area, 0);
    const auto firstDir = t.autoSplitDirection(fake(1));
    ASSERT_EQ(firstDir, SplitTree::Direction::Right);
    t.split(fake(1), fake(2), *firstDir);
    // Before a fresh layout, the newly inserted leaf has no rectangle.
    EXPECT_EQ(t.autoSplitDirection(fake(2)), std::nullopt);
    // After re-layout (as laidOutTree performs), fake(2) is 400x500 (tall) -> Down.
    t.layout(area, 0);
    const auto secondDir = t.autoSplitDirection(fake(2));
    ASSERT_EQ(secondDir, SplitTree::Direction::Down);
    t.split(fake(2), fake(3), *secondDir);
    // After re-layout, fake(3) is 400x250 (wide) -> Right.
    t.layout(area, 0);
    EXPECT_EQ(t.autoSplitDirection(fake(3)), SplitTree::Direction::Right);

    // Zooming a pane and resizing the window still computes its unzoomed leaf
    // dimensions when layout() runs, so autoSplitDirection uses the unzoomed rect.
    t.setZoomedPane(fake(3));
    t.layout(QRect(0, 0, 500, 800), 0);
    // Unzoomed fake(3) is 250x400 (tall) -> Down, even though zoomed rect is 500x800.
    EXPECT_EQ(t.autoSplitDirection(fake(3)), SplitTree::Direction::Down);
    t.layout(QRect(0, 0, 900, 400), 0);
    // Unzoomed fake(3) is 450x200 (wide) -> Right.
    EXPECT_EQ(t.autoSplitDirection(fake(3)), SplitTree::Direction::Right);
}

TEST(CloseConfirm, ScopedHeadingsBodiesAndAcceptLabels)
{
    using Afterglow::CloseConfirmScope;
    using Afterglow::formatCloseConfirm;

    // Single pane inside a 2-pane tab.
    {
        CloseConfirmScope scope;
        scope.kind = CloseConfirmScope::Kind::PaneInMultiPaneTab;
        scope.paneCount = 2;
        const auto prompt = formatCloseConfirm({QStringLiteral("cmake")}, scope);
        EXPECT_EQ(prompt.heading, QStringLiteral("Close this pane?"));
        EXPECT_EQ(prompt.body,
                  QStringLiteral("cmake is still running in this pane. The other pane in this tab stays open."));
        EXPECT_EQ(prompt.accept, QStringLiteral("Close pane"));
    }

    // Single pane inside a 3-pane tab with multiple jobs.
    {
        CloseConfirmScope scope;
        scope.kind = CloseConfirmScope::Kind::PaneInMultiPaneTab;
        scope.paneCount = 3;
        const auto prompt = formatCloseConfirm({QStringLiteral("cmake"), QStringLiteral("ssh")}, scope);
        EXPECT_EQ(prompt.heading, QStringLiteral("Close this pane?"));
        EXPECT_EQ(
            prompt.body,
            QStringLiteral("cmake and ssh are still running in this pane. The other 2 panes in this tab stay open."));
        EXPECT_EQ(prompt.accept, QStringLiteral("Close pane"));
    }

    // Current or untitled multi-pane tab.
    {
        CloseConfirmScope scope;
        scope.kind = CloseConfirmScope::Kind::MultiPaneTab;
        scope.paneCount = 3;
        const auto prompt = formatCloseConfirm({QStringLiteral("cmake"), QStringLiteral("ssh")}, scope);
        EXPECT_EQ(prompt.heading, QStringLiteral("Close tab (3 panes)?"));
        EXPECT_EQ(prompt.body,
                  QStringLiteral("cmake and ssh are still running in this tab. Closing the tab stops all 3 panes."));
        EXPECT_EQ(prompt.accept, QStringLiteral("Close tab"));
    }

    // Non-current titled multi-pane tab.
    {
        CloseConfirmScope scope;
        scope.kind = CloseConfirmScope::Kind::MultiPaneTab;
        scope.paneCount = 4;
        scope.tabTitle = QStringLiteral("build");
        const auto prompt = formatCloseConfirm({QStringLiteral("ninja")}, scope);
        EXPECT_EQ(prompt.heading, QStringLiteral("Close tab “build” (4 panes)?"));
        EXPECT_EQ(prompt.body,
                  QStringLiteral("ninja is still running in this tab. Closing the tab stops all 4 panes."));
        EXPECT_EQ(prompt.accept, QStringLiteral("Close tab"));
    }

    // Single-pane tab and window close stay concise and unchanged.
    {
        const auto tabPrompt =
            formatCloseConfirm({QStringLiteral("cat")}, CloseConfirmScope{.what = QStringLiteral("this tab")});
        EXPECT_EQ(tabPrompt.heading, QStringLiteral("Close this tab?"));
        EXPECT_EQ(tabPrompt.body, QStringLiteral("cat is still running, and closing ends it."));
        EXPECT_EQ(tabPrompt.accept, QStringLiteral("Close"));

        const auto winPrompt =
            formatCloseConfirm({QStringLiteral("cat")}, CloseConfirmScope{.what = QStringLiteral("this window")});
        EXPECT_EQ(winPrompt.heading, QStringLiteral("Close this window?"));
        EXPECT_EQ(winPrompt.body, QStringLiteral("cat is still running, and closing ends it."));
        EXPECT_EQ(winPrompt.accept, QStringLiteral("Close"));
    }
}

TEST(CloseConfirm, PrioritizesActiveRowsOverIdleWhenOverLimit)
{
    using Afterglow::MaxCloseConfirmProcesses;
    using Afterglow::prioritizeCloseConfirmProcesses;

    QVariantList active;
    QVariantList idle;
    for (int i = 0; i < 6; ++i)
        idle.append(QVariantMap{{QStringLiteral("command"), QStringLiteral("idle-%1").arg(i)},
                                {QStringLiteral("active"), false}});
    for (int i = 0; i < 4; ++i)
        active.append(QVariantMap{{QStringLiteral("command"), QStringLiteral("job-%1").arg(i)},
                                  {QStringLiteral("active"), true}});

    // 4 active + 6 idle -> all 4 active rows come first, followed by 2 idle rows.
    const QVariantList merged = prioritizeCloseConfirmProcesses(active, idle);
    ASSERT_EQ(merged.size(), MaxCloseConfirmProcesses);
    for (int i = 0; i < 4; ++i) {
        const QVariantMap row = merged[i].toMap();
        EXPECT_TRUE(row.value(QStringLiteral("active")).toBool()) << i;
        EXPECT_EQ(row.value(QStringLiteral("command")).toString(), QStringLiteral("job-%1").arg(i));
    }
    for (int i = 4; i < MaxCloseConfirmProcesses; ++i) {
        const QVariantMap row = merged[i].toMap();
        EXPECT_FALSE(row.value(QStringLiteral("active")).toBool()) << i;
        EXPECT_EQ(row.value(QStringLiteral("command")).toString(), QStringLiteral("idle-%1").arg(i - 4));
    }

    // When more than 6 active rows exist, all 6 slots hold active rows.
    for (int i = 4; i < 8; ++i)
        active.append(QVariantMap{{QStringLiteral("command"), QStringLiteral("job-%1").arg(i)},
                                  {QStringLiteral("active"), true}});
    const QVariantList allActive = prioritizeCloseConfirmProcesses(active, idle);
    ASSERT_EQ(allActive.size(), MaxCloseConfirmProcesses);
    for (int i = 0; i < MaxCloseConfirmProcesses; ++i) {
        const QVariantMap row = allActive[i].toMap();
        EXPECT_TRUE(row.value(QStringLiteral("active")).toBool()) << i;
        EXPECT_EQ(row.value(QStringLiteral("command")).toString(), QStringLiteral("job-%1").arg(i));
    }
}

TEST(LaunchCli, ParsesSplitDirectionAndPaneId)
{
    using Afterglow::LaunchCli::parsePaneId;
    using Afterglow::LaunchCli::parseSplitDirection;

    EXPECT_EQ(parseSplitDirection(QStringLiteral("left")), QStringLiteral("left"));
    EXPECT_EQ(parseSplitDirection(QStringLiteral("RIGHT")), QStringLiteral("right"));
    EXPECT_EQ(parseSplitDirection(QStringLiteral(" Up ")), QStringLiteral("up"));
    EXPECT_EQ(parseSplitDirection(QStringLiteral("Down")), QStringLiteral("down"));
    EXPECT_EQ(parseSplitDirection(QStringLiteral("Auto")), QStringLiteral("auto"));
    EXPECT_EQ(parseSplitDirection(QString()), std::nullopt);
    EXPECT_EQ(parseSplitDirection(QStringLiteral("diagonal")), std::nullopt);

    EXPECT_EQ(parsePaneId(QStringLiteral("1")), 1u);
    EXPECT_EQ(parsePaneId(QStringLiteral("42")), 42u);
    EXPECT_EQ(parsePaneId(QStringLiteral("4294967295")), 4294967295u);
    EXPECT_EQ(parsePaneId(QString()), std::nullopt);
    EXPECT_EQ(parsePaneId(QStringLiteral("0")), std::nullopt);
    EXPECT_EQ(parsePaneId(QStringLiteral("-1")), std::nullopt);
    EXPECT_EQ(parsePaneId(QStringLiteral("+1")), std::nullopt);
    EXPECT_EQ(parsePaneId(QStringLiteral("4294967296")), std::nullopt);
    EXPECT_EQ(parsePaneId(QStringLiteral("1a")), std::nullopt);
    EXPECT_EQ(parsePaneId(QStringLiteral(" 1")), std::nullopt);
}

TEST(LaunchCli, InheritedSplitTargetGuardsEnvironment)
{
    using Afterglow::LaunchCli::inheritedSplitTarget;
    const QString shared = QStringLiteral("/run/user/1000/afterglow-wayland-0.sock");

    // Inherits AFTERGLOW_PANE_ID only when socket matches and neither mux nor tmux is active.
    EXPECT_EQ(inheritedSplitTarget(QStringLiteral("12"), shared, QString(), QString(), shared), 12u);

    // Rejects when inside a mux session or tmux.
    EXPECT_EQ(inheritedSplitTarget(QStringLiteral("12"), shared, QStringLiteral("work"), QString(), shared),
              std::nullopt);
    EXPECT_EQ(
        inheritedSplitTarget(QStringLiteral("12"), shared, QString(), QStringLiteral("/tmp/tmux-1000/default"), shared),
        std::nullopt);

    // Rejects when AFTERGLOW_SOCKET is empty, points to another instance, or sharedSocket is empty.
    EXPECT_EQ(inheritedSplitTarget(QStringLiteral("12"), QString(), QString(), QString(), shared), std::nullopt);
    EXPECT_EQ(inheritedSplitTarget(QStringLiteral("12"), QStringLiteral("/run/user/1000/afterglow-wayland-0-99.sock"),
                                   QString(), QString(), shared),
              std::nullopt);
    EXPECT_EQ(inheritedSplitTarget(QStringLiteral("12"), shared, QString(), QString(), QString()), std::nullopt);

    // Rejects invalid pane IDs even with matching socket.
    EXPECT_EQ(inheritedSplitTarget(QStringLiteral("0"), shared, QString(), QString(), shared), std::nullopt);
    EXPECT_EQ(inheritedSplitTarget(QString(), shared, QString(), QString(), shared), std::nullopt);
}

TEST(PaneDropTarget, ClassifiesEdgesAndCenterSwapForPaneDrags)
{
    using Afterglow::classifyPaneDrop;
    using Afterglow::PaneDropZone;

    const QRectF rect(100.0, 50.0, 400.0, 200.0);
    // Center 50% (nx in [0.25, 0.75], ny in [0.25, 0.75]) -> Swap when allowed.
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(300.0, 150.0), true), PaneDropZone::Swap);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(200.0, 100.0), true), PaneDropZone::Swap);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(400.0, 200.0), true), PaneDropZone::Swap);

    // Outer strips classify to the nearest normalized edge.
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(120.0, 150.0), true), PaneDropZone::Left);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(480.0, 150.0), true), PaneDropZone::Right);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(300.0, 60.0), true), PaneDropZone::Up);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(300.0, 240.0), true), PaneDropZone::Down);

    // Boundary points right on the rectangle edges still classify cleanly.
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(100.0, 150.0), true), PaneDropZone::Left);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(500.0, 150.0), true), PaneDropZone::Right);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(300.0, 50.0), true), PaneDropZone::Up);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(300.0, 250.0), true), PaneDropZone::Down);
}

TEST(PaneDropTarget, ClassifiesQuadrantsForTabDockingWithoutSwap)
{
    using Afterglow::classifyPaneDrop;
    using Afterglow::PaneDropZone;

    const QRectF rect(0.0, 0.0, 400.0, 200.0);
    // Without allowSwap, points inside the center box resolve to a quadrant split, never Swap.
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(160.0, 100.0), false), PaneDropZone::Left);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(240.0, 100.0), false), PaneDropZone::Right);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(200.0, 80.0), false), PaneDropZone::Up);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(200.0, 120.0), false), PaneDropZone::Down);
    // Exact center resolves deterministically to a directional zone, never Swap or None.
    const PaneDropZone center = classifyPaneDrop(rect, QPointF(200.0, 100.0), false);
    EXPECT_NE(center, PaneDropZone::Swap);
    EXPECT_NE(center, PaneDropZone::None);
}

TEST(PaneDropTarget, HandlesEmptyNarrowAndOutOfBoundsRects)
{
    using Afterglow::classifyPaneDrop;
    using Afterglow::paneDropPreviewRect;
    using Afterglow::PaneDropZone;

    EXPECT_EQ(classifyPaneDrop(QRectF(0, 0, 0, 100), QPointF(0, 50), true), PaneDropZone::None);
    EXPECT_EQ(classifyPaneDrop(QRectF(0, 0, 100, 0), QPointF(50, 0), false), PaneDropZone::None);
    EXPECT_EQ(classifyPaneDrop(QRectF(0, 0, -10, 100), QPointF(-5, 50), true), PaneDropZone::None);

    const QRectF rect(10.0, 20.0, 100.0, 80.0);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(9.9, 50.0), true), PaneDropZone::None);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(110.1, 50.0), true), PaneDropZone::None);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(50.0, 19.9), false), PaneDropZone::None);
    EXPECT_EQ(classifyPaneDrop(rect, QPointF(50.0, 100.1), false), PaneDropZone::None);

    // Very narrow rectangle still classifies cleanly without division issues.
    const QRectF narrow(0.0, 0.0, 4.0, 200.0);
    EXPECT_EQ(classifyPaneDrop(narrow, QPointF(2.0, 100.0), true), PaneDropZone::Swap);
    EXPECT_EQ(classifyPaneDrop(narrow, QPointF(0.5, 100.0), true), PaneDropZone::Left);
    EXPECT_EQ(classifyPaneDrop(narrow, QPointF(3.5, 100.0), true), PaneDropZone::Right);
    EXPECT_TRUE(paneDropPreviewRect(QRectF(0, 0, 0, 10), PaneDropZone::Left).isEmpty());
    EXPECT_TRUE(paneDropPreviewRect(rect, PaneDropZone::None).isEmpty());
}

TEST(PaneDropTarget, PreviewRectsDirectionsIconsAndLabels)
{
    using Afterglow::paneDropDirection;
    using Afterglow::paneDropIconName;
    using Afterglow::paneDropLabel;
    using Afterglow::paneDropPreviewRect;
    using Afterglow::PaneDropZone;
    using Afterglow::paneDropZoneName;

    const QRectF rect(20.0, 40.0, 200.0, 100.0);
    EXPECT_EQ(paneDropPreviewRect(rect, PaneDropZone::Left), QRectF(20.0, 40.0, 100.0, 100.0));
    EXPECT_EQ(paneDropPreviewRect(rect, PaneDropZone::Right), QRectF(120.0, 40.0, 100.0, 100.0));
    EXPECT_EQ(paneDropPreviewRect(rect, PaneDropZone::Up), QRectF(20.0, 40.0, 200.0, 50.0));
    EXPECT_EQ(paneDropPreviewRect(rect, PaneDropZone::Down), QRectF(20.0, 90.0, 200.0, 50.0));
    EXPECT_EQ(paneDropPreviewRect(rect, PaneDropZone::Swap), rect);

    EXPECT_EQ(paneDropDirection(PaneDropZone::Left), SplitTree::Direction::Left);
    EXPECT_EQ(paneDropDirection(PaneDropZone::Right), SplitTree::Direction::Right);
    EXPECT_EQ(paneDropDirection(PaneDropZone::Up), SplitTree::Direction::Up);
    EXPECT_EQ(paneDropDirection(PaneDropZone::Down), SplitTree::Direction::Down);
    EXPECT_EQ(paneDropDirection(PaneDropZone::Swap), std::nullopt);
    EXPECT_EQ(paneDropDirection(PaneDropZone::None), std::nullopt);

    EXPECT_EQ(paneDropZoneName(PaneDropZone::Right), QStringLiteral("right"));
    EXPECT_EQ(paneDropZoneName(PaneDropZone::Swap), QStringLiteral("swap"));
    EXPECT_EQ(paneDropIconName(PaneDropZone::Left), QStringLiteral("paneLeft"));
    EXPECT_EQ(paneDropIconName(PaneDropZone::Swap), QStringLiteral("swap"));
    EXPECT_EQ(paneDropLabel(PaneDropZone::Right, false), QStringLiteral("Split right"));
    EXPECT_EQ(paneDropLabel(PaneDropZone::Right, true), QStringLiteral("Dock right"));
    EXPECT_EQ(paneDropLabel(PaneDropZone::Swap, false), QStringLiteral("Swap panes"));
}

TEST(SplitTree, SwapArbitraryNonAdjacentPanesPreservesGeometry)
{
    SplitTree t(fake(1));
    t.split(fake(1), fake(2), SplitTree::Direction::Right);
    t.split(fake(2), fake(3), SplitTree::Direction::Down);
    t.layout(QRect(0, 0, 200, 100), 0);
    const QRect r1 = t.rectOf(fake(1));
    const QRect r2 = t.rectOf(fake(2));
    const QRect r3 = t.rectOf(fake(3));

    ASSERT_TRUE(t.swap(fake(1), fake(3)));
    t.layout(QRect(0, 0, 200, 100), 0);
    EXPECT_EQ(t.rectOf(fake(3)), r1);
    EXPECT_EQ(t.rectOf(fake(2)), r2);
    EXPECT_EQ(t.rectOf(fake(1)), r3);
    EXPECT_FALSE(t.swap(fake(1), fake(1)));
}
