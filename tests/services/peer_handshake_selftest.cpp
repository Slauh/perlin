#include "network/nethernet/PeerChannel.hpp"
#include "../support/PeerLink.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <utility>
#include <variant>
#include <vector>

using namespace perlin::test;

namespace {
    std::string CaseName(const testing::TestParamInfo<std::tuple<Side, int>>& info) {
        const auto [loser, index] = info.param;
        return (loser == Side::Offerer ? "Offerer" : "Answerer") + std::to_string(index);
    }
}

class PeerHandshake : public testing::TestWithParam<std::tuple<Side, int>> {};

INSTANTIATE_TEST_SUITE_P(LostDatagram, PeerHandshake,
                         testing::Combine(testing::Values(Side::Offerer, Side::Answerer),
                                          testing::Range(0, 8)),
                         CaseName);

// Loses one datagram of the handshake. Route checks always pass.
TEST_P(PeerHandshake, OpensWithinASecond) {
    rtc::SetSctpSettings(perlin::nethernet::PeerSctpSettings());
    const auto [loser, index] = GetParam();
    int sent = 0;
    bool lost = false;
    int elapsed = 0;
    {
        PeerLink link([&](Side sender, const Datagram& datagram) -> std::vector<Datagram> {
            if (!IsRouteCheck(datagram) && sender == loser && sent++ == index) {
                lost = true;
                return {};
            }
            return {datagram};
        });
        elapsed = link.Connect();
    }
    EXPECT_GE(elapsed, 0) << (lost ? "lost" : "not sent");
    EXPECT_LT(elapsed, 900);
}

TEST(PeerReceive, DeliversEveryRecordWithoutWaitingForAnotherDatagram) {
    using namespace std::chrono_literals;
    rtc::SetSctpSettings(perlin::nethernet::PeerSctpSettings());
    const std::vector<rtc::binary> sent{rtc::binary(256, std::byte{1}), rtc::binary(256, std::byte{2})};
    struct Inbox {
        std::mutex mutex;
        std::condition_variable changed;
        std::vector<rtc::binary> messages;
    };
    const auto inbox = std::make_shared<Inbox>();
    std::atomic<bool> collecting{false};
    Datagram first;
    bool forwarded = false;
    {
        PeerLink link([&](Side sender, const Datagram& datagram) -> std::vector<Datagram> {
            if (sender != Side::Offerer || !collecting || IsRouteCheck(datagram))
                return {datagram};
            // Hold back any further traffic, including retransmissions that
            // would otherwise wake a reader that stopped after one record.
            if (forwarded)
                return {};
            // Only combine DTLS application records large enough to hold our messages.
            constexpr auto applicationData = 23;
            if (datagram.size() < sent.front().size() || datagram.front() != applicationData)
                return {datagram};
            if (first.empty()) {
                first = datagram;
                return {};
            }
            first.insert(first.end(), datagram.begin(), datagram.end());
            forwarded = true;
            return {first};
        });
        const auto exchange = [&](rtc::DataChannel& source, rtc::DataChannel& target) {
            target.onMessage([inbox](rtc::message_variant message) {
                if (auto* bytes = std::get_if<rtc::binary>(&message)) {
                    std::lock_guard lock(inbox->mutex);
                    inbox->messages.push_back(std::move(*bytes));
                    inbox->changed.notify_one();
                }
            });
            collecting = true;
            for (const auto& message : sent)
                source.send(message);
            std::unique_lock lock(inbox->mutex);
            inbox->changed.wait_for(lock, 2s, [&] {
                return inbox->messages.size() >= sent.size();
            });
            EXPECT_EQ(inbox->messages, sent);
        };
        ASSERT_GE(link.Connect({}, {}, exchange), 0);
    }
    EXPECT_TRUE(forwarded);
}
