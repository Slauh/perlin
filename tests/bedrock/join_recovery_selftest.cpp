#include "client/systems/multiplayer/SessionPolicy.hpp"

#include <gtest/gtest.h>

using namespace perlin::session;
TEST(JoinRecovery, RetriesOnlyTheRightFailures) {
    constexpr auto failure = "\xc2\xa7"
                             "cError handling login";
    for (bool transfer : {false, true}) {
        EXPECT_EQ(RecoverJoin(true, false, transfer, false, 0, failure, true, false),
                  JoinRecovery::UncachedLogin);
        EXPECT_EQ(RecoverJoin(true, false, transfer, true, -1, "timed out", false, false),
                  JoinRecovery::Transport);
        for (auto msg :
             {"Please keep your CPS under 20", "Error handling login: banned", "Outdated client", ""})
            EXPECT_EQ(RecoverJoin(true, false, transfer, false, 0, msg, true, false), JoinRecovery::None);
        EXPECT_EQ(RecoverJoin(true, false, transfer, false, 0, failure, false, false), JoinRecovery::None);
        EXPECT_EQ(RecoverJoin(true, false, transfer, false, 0, failure, true, true), JoinRecovery::None);
        EXPECT_EQ(RecoverJoin(true, false, transfer, false, 46, failure, true, false), JoinRecovery::None);
        EXPECT_EQ(RecoverJoin(false, false, transfer, true, -1, "", false, false), JoinRecovery::None);
        EXPECT_EQ(RecoverJoin(false, true, transfer, false, 0, failure, true, false), JoinRecovery::None);
        EXPECT_EQ(RecoverJoin(false, true, transfer, true, -1, "", false, false),
                  (transfer ? JoinRecovery::None : JoinRecovery::Transport));
    }
}

TEST(JoinRecovery, FreshPeerCanRejectTheAdvertisedVersion) {
    using namespace perlin::nethernet;
    perlin::NetherNetServerInfo hive;
    hive.protocol = 944;
    hive.version = "1.26.14.1";
    ASSERT_EQ(RecoverJoin(true, false, false, true, -1, "transport closed", false, false),
              JoinRecovery::Transport);
    ASSERT_TRUE(ApplyJoinProfile(hive, {}));
    EXPECT_EQ(hive.protocol, 944);
    const auto status = DecidePlayStatus(PlayStatusKind::FailedClient, 1, Phase::WaitingPlayStatus, false);
    const auto retry = SelectLoginRetry(hive, 0, status.loginRejection, true);
    ASSERT_TRUE(retry);
    ASSERT_TRUE(ApplyJoinProfile(hive, *retry));
    EXPECT_EQ(hive.protocol, perlin::kBedrockProtocol);
    EXPECT_EQ(hive.version, perlin::kBedrockVersion);
    EXPECT_FALSE(SelectLoginRetry(hive, 0, status.loginRejection, true));
}
