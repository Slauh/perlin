#include <gtest/gtest.h>
#include <cmath>
#include <string>
#include <vector>
#include "client/systems/replay/Timeline.hpp"
using namespace perlin::replay;
namespace {
    TEST(Timeline, KeyBoundaries) {
        Timeline timeline;
        timeline.SetSpeed({0, 1});
        timeline.SetSpeed({49.99, 2});
        ASSERT_EQ(timeline.speed.size(), 1);
        EXPECT_EQ(timeline.speed.front().value, 2);
        timeline.SetTimeOfDay({0, 1000});
        timeline.SetTimeOfDay({50, 2000});
        ASSERT_EQ(timeline.timeOfDay.size(), 2);
        // Equal distances select the later key, including at the tolerance boundary.
        EXPECT_TRUE(timeline.RemoveNear(kTimeOfDayTrack, 25, 25));
        ASSERT_EQ(timeline.timeOfDay.size(), 1);
        EXPECT_EQ(timeline.timeOfDay.front().value, 1000);
        EXPECT_FALSE(timeline.RemoveNear(kSpeedTrack, 200, 150));

        EXPECT_TRUE(CloseKeyError("Camera", {}).empty());
        EXPECT_TRUE(CloseKeyError("Camera", {1000, 0, 50}).empty());
        const std::string error = CloseKeyError("Camera", {2000, 1040, 0, 1000});
        EXPECT_TRUE(error.starts_with("Camera keys at 1000 and 1040 ms"));
    }

    TEST(Timeline, ExportBoundaries) {
        Timeline timeline;
        timeline.SetSpeed({0, 2, Interp::Hold});
        timeline.SetSpeed({100, 1});
        EXPECT_EQ(CountExportFrames(timeline, 0, 100.01, 20), 1);
        EXPECT_EQ(CountExportFrames(timeline, 0, 100.02, 20), 2);
        const auto times = ExportTimes(timeline, 0, 200, 20, {200, -1, 100, 100.01, 100.02, 100});
        EXPECT_EQ(times, (std::vector<double>{0.15, 0, 0.05, 0.05, 0.10, 0.05}));
    }
}

TEST(Timeline, InterpolatesKeys) {
    Timeline t;
    CamKey a;
    a.tMs = 0;
    a.x = 0;
    a.yaw = 350;
    a.fov = 70;
    a.interp = Interp::Linear;
    CamKey b;
    b.tMs = 1000;
    b.x = 10;
    b.yaw = 10;
    b.fov = 90;
    t.SetCamera(b);
    t.SetCamera(a);
    ASSERT_EQ(t.camera.size(), 2);
    EXPECT_EQ(t.camera[0].tMs, 0);
    CamPose p;
    EXPECT_TRUE(t.EvaluateCamera(500, p));
    EXPECT_NEAR(p.x, 5, 1e-6);
    EXPECT_TRUE(std::fabs(p.yaw - 360) < 1e-3 || std::fabs(p.yaw) < 1e-3);
    EXPECT_NEAR(p.fov, 80, 1e-3);
    EXPECT_TRUE(t.EvaluateCamera(-5, p));
    EXPECT_EQ(p.x, 0);
    EXPECT_TRUE(t.EvaluateCamera(5000, p));
    EXPECT_EQ(p.x, 10);
    t.SetSpeed({0, 1, Interp::Linear});
    t.SetSpeed({1000, 3, Interp::Linear});
    EXPECT_NEAR(t.SpeedAt(500), 2, 1e-4);
    t.SetTimeOfDay({0, 23000, Interp::Linear});
    t.SetTimeOfDay({1000, 1000, Interp::Linear});
    float tod;
    EXPECT_TRUE(t.TimeOfDayAt(500, tod));
    EXPECT_NEAR(tod, 0, 1.0);
    Timeline u;
    EXPECT_TRUE(Timeline::FromJson(t.ToJson(), u));
    EXPECT_EQ(u.camera.size(), 2);
    EXPECT_EQ(u.speed.size(), 2);
    EXPECT_EQ(u.timeOfDay.size(), 2);
    EXPECT_EQ(CountExportFrames(Timeline{}, 0, 2000, 30), 60);
    EXPECT_TRUE(t.RemoveNear(kCameraTrack, 20));
    EXPECT_EQ(t.camera.size(), 1);
}

TEST(Timeline, ShotsFollowTheRecordedPlayer) {
    Timeline t;
    CamPose player{10, 70, 5, 90, 15}, pose;
    t.SetCamera({.x = 42,
                 .roll = 10,
                 .fov = 80,
                 .shot = Shot::Circle,
                 .facesPlayer = true,
                 .distance = 4,
                 .height = 4,
                 .turn = 180});
    ASSERT_TRUE(t.EvaluateCamera(500, pose, &player, 1000));
    EXPECT_NEAR(pose.x, 10, 1e-6);
    EXPECT_NEAR(pose.z, 1, 1e-6);
    EXPECT_DOUBLE_EQ(pose.y, 74);
    EXPECT_FLOAT_EQ(pose.yaw, 90);
    EXPECT_FLOAT_EQ(pose.pitch, -45);
    EXPECT_FALSE(pose.throughEyes);
    ASSERT_TRUE(t.EvaluateCamera(500, pose));
    EXPECT_DOUBLE_EQ(pose.x, 42) << "without the player the camera stays at its key";

    t.camera.front().shot = Shot::Follow;
    player.x = -10;
    ASSERT_TRUE(t.EvaluateCamera(150, pose, &player));
    EXPECT_NEAR(pose.x, -10, 1e-6);
    EXPECT_NEAR(pose.z, 1, 1e-6);

    t.camera.front().shot = Shot::Player;
    ASSERT_TRUE(t.EvaluateCamera(150, pose, &player));
    EXPECT_TRUE(pose.throughEyes);
    EXPECT_DOUBLE_EQ(pose.z, player.z);
    EXPECT_FLOAT_EQ(pose.pitch, player.pitch);
    EXPECT_FLOAT_EQ(pose.fov, 80);
    EXPECT_FLOAT_EQ(pose.roll, 10);
}

TEST(Timeline, ACircleAroundASpotBeginsAtItsKey) {
    Timeline t;
    t.SetCamera({.x = 3, .y = 64, .z = 7, .yaw = 30, .shot = Shot::Circle, .distance = 5, .height = 2});
    CamPose pose;
    ASSERT_TRUE(t.EvaluateCamera(0, pose, nullptr, 1000));
    EXPECT_NEAR(pose.x, 3, 1e-6);
    EXPECT_NEAR(pose.y, 64, 1e-6);
    EXPECT_NEAR(pose.z, 7, 1e-6);
    ASSERT_TRUE(t.EvaluateCamera(1000, pose, nullptr, 1000));
    EXPECT_NEAR(std::hypot(pose.x - 3, pose.z - 7), 10, 1e-6) << "half a turn ends on the other side";
}

TEST(Timeline, StandingCamerasCanLookAtThePlayer) {
    Timeline t;
    t.SetCamera({.y = 70, .yaw = 200, .shot = Shot::Still, .facesPlayer = true});
    const CamPose player{0, 80, 10};
    CamPose pose;
    ASSERT_TRUE(t.EvaluateCamera(0, pose, &player));
    EXPECT_NEAR(std::remainder(pose.yaw - 90, 360), 0, 1e-3);
    EXPECT_NEAR(pose.pitch, 45, 1e-3);
}

TEST(Timeline, CutsAndSmoothChanges) {
    Timeline t;
    t.SetCamera({.x = 10, .shot = Shot::Still, .cut = true});
    t.SetCamera({.tMs = 4000, .x = 20, .shot = Shot::Still});
    CamPose pose;
    ASSERT_TRUE(t.EvaluateCamera(3999, pose));
    EXPECT_DOUBLE_EQ(pose.x, 10);
    t.EvaluateCamera(4000, pose);
    EXPECT_DOUBLE_EQ(pose.x, 20);
    t.camera[0].cut = false;
    t.EvaluateCamera(3000, pose);
    EXPECT_DOUBLE_EQ(pose.x, 10) << "a still camera leaves its place only for the last second";
    t.EvaluateCamera(3500, pose);
    EXPECT_DOUBLE_EQ(pose.x, 15);
    t.camera[0].shot = Shot::Fly;
    t.EvaluateCamera(2000, pose);
    EXPECT_DOUBLE_EQ(pose.x, 15) << "a flying camera takes the whole shot";
}

TEST(Timeline, OldCameraPathsKeepTheirCurveAndTheirFile) {
    Timeline t;
    t.SetCamera({.x = 0});
    t.SetCamera({.tMs = 1000, .x = 10});
    t.SetCamera({.tMs = 2000, .x = 40});
    CamPose pose;
    ASSERT_TRUE(t.EvaluateCamera(500, pose));
    EXPECT_DOUBLE_EQ(pose.x, 3.125);
    for (const char* added : {"shot", "facesPlayer", "cut", "texts"})
        EXPECT_EQ(t.ToJson().find(added), std::string::npos) << added;
}

TEST(Timeline, ShotsAndTextsSurviveTheFile) {
    Timeline t;
    t.SetCamera({.shot = Shot::Circle, .facesPlayer = true, .cut = true, .distance = 3, .turn = -360});
    t.SetCamera({.tMs = 900, .shot = Shot::Player});
    t.texts.push_back(
        {.text = "\"1v1\" win", .startMs = 100, .endMs = 800, .y = 0.5f, .size = 0.25f, .color = 3});
    Timeline loaded;
    ASSERT_TRUE(Timeline::FromJson(t.ToJson(), loaded));
    EXPECT_EQ(loaded, t);
    ASSERT_TRUE(Timeline::FromJson(
        R"({"camera":[{"t":0,"shot":99,"distance":-4}],"texts":[{"text":""},{"text":"a","start":9,"end":3}]})",
        loaded));
    EXPECT_EQ(loaded.camera.front().shot, Shot::Player) << "an unknown shot becomes a known one";
    EXPECT_GT(loaded.camera.front().distance, 0);
    EXPECT_TRUE(loaded.texts.empty());
}

TEST(Timeline, OnePartPlaysAtItsOwnSpeed) {
    Timeline t;
    t.SetSpeedBetween(5000, 8000, 0.5f, 20000);
    EXPECT_FLOAT_EQ(t.SpeedAt(4999), 1);
    EXPECT_FLOAT_EQ(t.SpeedAt(5000), 0.5f);
    EXPECT_FLOAT_EQ(t.SpeedAt(7999), 0.5f);
    EXPECT_FLOAT_EQ(t.SpeedAt(8000), 1);
    EXPECT_EQ(t.speed.size(), 3u);
    t.SetSpeedBetween(8000, 20000, 2, 20000);
    EXPECT_FLOAT_EQ(t.SpeedAt(7999), 0.5f);
    EXPECT_FLOAT_EQ(t.SpeedAt(19000), 2);
    t.SetSpeedBetween(5000, 8000, 1, 20000);
    t.SetSpeedBetween(8000, 20000, 1, 20000);
    EXPECT_TRUE(t.speed.empty()) << "the usual speed everywhere needs no key";
    t.SetSpeedBetween(0, 1000, 4, 1000);
    EXPECT_EQ(t.speed.size(), 1u);
    EXPECT_FLOAT_EQ(t.SpeedAt(500), 4);
}

TEST(Timeline, ANewSpeedLeavesOldRampsAroundIt) {
    Timeline t;
    t.SetSpeed({0, 1, Interp::Linear});
    t.SetSpeed({10000, 2, Interp::Linear});
    t.SetSpeedBetween(4000, 6000, 0.25f, 20000);
    EXPECT_NEAR(t.SpeedAt(2000), 1.2f, 1e-3f);
    EXPECT_FLOAT_EQ(t.SpeedAt(5000), 0.25f);
    EXPECT_FLOAT_EQ(t.SpeedAt(6000), 1.6f);
    EXPECT_FLOAT_EQ(t.SpeedAt(8000), 1.8f);
    EXPECT_FLOAT_EQ(t.SpeedAt(12000), 2);
}
