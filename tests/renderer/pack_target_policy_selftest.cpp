#include "client/systems/renderer/gpu/pack/PackTargetPolicy.hpp"

#include <gtest/gtest.h>

using conduit::format_use;
using perlin::gpu::ChoosePackTarget;
TEST(PackTargetPolicy, FallsBackByFormatUse) {
    constexpr auto render = format_use::sampled | format_use::color_target | format_use::blendable;
    constexpr auto linear = render | format_use::sampled_linear;
    using perlin::gpu::ChooseExactPackTarget;
    constexpr auto noBlend = format_use::sampled | format_use::color_target;
    static_assert(ChooseExactPackTarget(noBlend, true, false).valid);
    static_assert(!ChooseExactPackTarget(noBlend, true, false).linear);
    static_assert(!ChooseExactPackTarget(noBlend, true, true).valid);
    static_assert(!ChooseExactPackTarget(format_use::none, true, false).valid);
    static_assert(!ChooseExactPackTarget(linear, true, true).fallback);
    auto a = ChoosePackTarget(linear, linear, true, true);
    EXPECT_TRUE(a.valid);
    EXPECT_FALSE(a.fallback);
    EXPECT_TRUE(a.linear);
    a = ChoosePackTarget(format_use::none, linear, true, true);
    EXPECT_TRUE(a.valid);
    EXPECT_TRUE(a.fallback);
    EXPECT_TRUE(a.linear);
    a = ChoosePackTarget(render, linear, true, true);
    EXPECT_TRUE(a.valid);
    EXPECT_TRUE(a.fallback);
    EXPECT_TRUE(a.linear);
    a = ChoosePackTarget(render, linear, false, true);
    EXPECT_TRUE(a.valid);
    EXPECT_FALSE(a.fallback);
    EXPECT_FALSE(a.linear);
    a = ChoosePackTarget(render, render, true, true);
    EXPECT_TRUE(a.valid);
    EXPECT_FALSE(a.fallback);
    EXPECT_FALSE(a.linear);
    a = ChoosePackTarget(format_use::none, render, true, true);
    EXPECT_TRUE(a.valid);
    EXPECT_TRUE(a.fallback);
    EXPECT_FALSE(a.linear);
    EXPECT_FALSE(ChoosePackTarget(format_use::none, format_use::none, true, true).valid);
    a = ChoosePackTarget(render, linear, true, false);
    EXPECT_TRUE(a.valid);
    EXPECT_FALSE(a.fallback);
    EXPECT_TRUE(a.linear);
    constexpr auto mipmapped = linear | format_use::mip_blit;
    a = ChoosePackTarget(linear, mipmapped, true, false, true);
    EXPECT_TRUE(a.valid);
    EXPECT_TRUE(a.fallback);
    EXPECT_TRUE(a.linear);
    a = ChoosePackTarget(mipmapped, mipmapped, true, false, true);
    EXPECT_TRUE(a.valid);
    EXPECT_FALSE(a.fallback);
    EXPECT_TRUE(a.linear);
    EXPECT_FALSE(ChoosePackTarget(linear, linear, true, false, true).valid);
}

TEST(PackTargetPolicy, PendingClearsHappenOnceWithTheirLastColor) {
    const conduit::texture_handle first{1}, second{2};
    perlin::gpu::PackPendingClears clears;
    clears.add({first, {1, 0, 0, 1}, 4, 4});
    clears.add({second, {}, 4, 4, true});
    clears.add({first, {0, 1, 0, 1}, 4, 4});
    EXPECT_TRUE(clears.contains(first));
    const auto taken = clears.take(first);
    ASSERT_TRUE(taken.has_value());
    EXPECT_EQ(taken->color, (std::array<float, 4>{0, 1, 0, 1}));
    EXPECT_FALSE(clears.take(first).has_value());
    EXPECT_TRUE(clears.contains(second));
    clears.clear();
    EXPECT_FALSE(clears.contains(second));
}

TEST(PackTargetPolicy, UntouchedClearedTargetsStayCleared) {
    const conduit::texture_handle texture{1};
    const perlin::gpu::PackClear black{texture, {0, 0, 0, 1}, 4, 4}, white{texture, {1, 1, 1, 1}, 4, 4};
    perlin::gpu::PackPendingClears clears;
    clears.add(black);
    EXPECT_TRUE(clears.settle(texture).has_value());
    EXPECT_FALSE(clears.settle(texture).has_value());
    clears.add(black);
    EXPECT_FALSE(clears.contains(texture));
    clears.add(white);
    EXPECT_TRUE(clears.contains(texture));
    EXPECT_TRUE(clears.settle(texture).has_value());
    EXPECT_FALSE(clears.take(texture).has_value());
    clears.add(white);
    EXPECT_TRUE(clears.contains(texture));
}

TEST(PackTargetPolicy, FeedbackKeepsOriginalClearUntilTheAttachmentLoads) {
    const conduit::texture_handle source{1}, copy{2};
    perlin::gpu::PackPendingClears clears;
    for (bool depth : {false, true}) {
        clears.add({source, {0.25f, 0, 0, 1}, 1920, 1080, depth});
        const auto snapshot = clears.snapshot(source, copy);
        ASSERT_TRUE(snapshot);
        EXPECT_EQ(snapshot->texture, copy);
        EXPECT_EQ(snapshot->width, 1920u);
        EXPECT_EQ(snapshot->height, 1080u);
        EXPECT_EQ(snapshot->depth, depth);
        EXPECT_FALSE(clears.contains(copy));
        const auto load = clears.take(source);
        ASSERT_TRUE(load);
        EXPECT_EQ(load->texture, source);
        EXPECT_EQ(load->color, snapshot->color);
        EXPECT_FALSE(clears.snapshot(source, copy));
    }
}

TEST(PackTargetPolicy, AttachmentSnapshotsKeepTheOriginalClearUntilRead) {
    using conduit::texture_usage;
    using perlin::gpu::PackCanCopyClear;
    const conduit::texture_handle source{1}, target{2};
    for (bool depth : {false, true}) {
        perlin::gpu::PackPendingClears clears;
        clears.add({source, {0.25f, 0, 0, 1}, 1919, 1079, depth});
        const auto copy = clears.snapshot(source, target);
        ASSERT_TRUE(copy);
        conduit::texture_desc src;
        src.width = 1919;
        src.height = 1079;
        src.format = depth ? conduit::format::d32_float : conduit::format::rgba8_unorm;
        src.usage = depth ? texture_usage::depth_target : texture_usage::color_target;
        auto dst = src;
        EXPECT_TRUE(PackCanCopyClear(*copy, &src, &dst));
        clears.add(*copy);
        clears.take(source);
        clears.add({source, {1, 0, 0, 1}, 1919, 1079, depth});
        const auto read = clears.settle(target);
        ASSERT_TRUE(read);
        EXPECT_EQ(read->color, copy->color);
        EXPECT_EQ(read->depth, depth);
        EXPECT_TRUE(clears.contains(source));
        EXPECT_FALSE(PackCanCopyClear(*copy, nullptr, &dst));
        dst.width++;
        EXPECT_FALSE(PackCanCopyClear(*copy, &src, &dst));
        dst = src;
        dst.format = conduit::format::unknown;
        EXPECT_FALSE(PackCanCopyClear(*copy, &src, &dst));
        dst = src;
        dst.usage = src.usage | texture_usage::storage;
        EXPECT_FALSE(PackCanCopyClear(*copy, &src, &dst));
        dst.usage = texture_usage::copy_dst;
        EXPECT_FALSE(PackCanCopyClear(*copy, &src, &dst));
    }
}

TEST(PackTargetPolicy, BatchOnlySettlesFirstReadsAndPreservesOutstandingClears) {
    struct Read {
        conduit::texture_handle texture;
    };
    const conduit::texture_handle color{1}, depth{2}, feedback{3}, unused{4};
    perlin::gpu::PackPendingClears clears;
    clears.add({color, {0, 1, 0, 1}, 1920, 1080});
    clears.add({depth, {}, 1920, 1080, true});
    clears.add({feedback, {}, 960, 540});
    clears.add({unused, {}, 16, 16});
    ASSERT_TRUE(clears.settle(feedback));
    const std::vector<Read> reads{{depth}, {feedback}, {color}, {depth}};
    const auto batch = clears.settleReads(reads);
    ASSERT_EQ(batch.size(), 2u);
    EXPECT_EQ(batch[0].texture, depth);
    EXPECT_TRUE(batch[0].depth);
    EXPECT_EQ(batch[1].texture, color);
    EXPECT_EQ(batch[1].color[1], 1.0f);
    EXPECT_TRUE(clears.settleReads(reads).empty());
    EXPECT_TRUE(clears.contains(unused));
    EXPECT_FALSE(clears.take(color));
    clears.add({color, {0, 1, 0, 1}, 1920, 1080});
    EXPECT_EQ(clears.settleReads(reads).size(), 1u);
    EXPECT_TRUE(clears.take(unused));
}

TEST(PackTargetPolicy, OnlyWholeWritesOverwriteTargets) {
    using perlin::gpu::PackOverwritesTargets;
    static_assert(PackOverwritesTargets(2, 0b111, 0, 0));
    static_assert(!PackOverwritesTargets(3, 0b101, 0, 0));
    static_assert(!PackOverwritesTargets(2, 0b11, 0b10, 0));
    static_assert(!PackOverwritesTargets(1, 0b1, 0, 0b1));
    static_assert(!PackOverwritesTargets(1, 0, 0, 0));
}

TEST(PackTargetPolicy, OnlyLoadedEqualTargetsContinueAPass) {
    using conduit::load_op;
    conduit::rendering_desc open;
    open.color_count = 2;
    open.colors[0].texture = conduit::texture_handle{1};
    open.colors[1].texture = conduit::texture_handle{2};
    open.depth.texture = conduit::texture_handle{3};
    auto next = open;
    next.colors[0].load = next.colors[1].load = next.depth.load = load_op::load;
    using perlin::gpu::PackContinuesPass;
    EXPECT_TRUE(PackContinuesPass(open, next));
    for (int change = 0; change < 6; ++change) {
        auto other = next;
        if (change == 0)
            other.colors[1].load = load_op::clear;
        else if (change == 1)
            other.depth.load = load_op::dont_care;
        else if (change == 2)
            other.color_count = 1;
        else if (change == 3)
            other.colors[1].texture = conduit::texture_handle{4};
        else if (change == 4)
            other.depth.texture = {};
        else
            other.depth.read_only = true;
        EXPECT_FALSE(PackContinuesPass(open, other)) << change;
    }
}
