#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace perlin::audio {
    // What is done to all sounds of one category together. Zero leaves a step out.
    struct DspSettings {
        float lowpassHz = 0, highpassHz = 0;
        float reverbWet = 0, reverbSeconds = 0; // until the echo of the room is 60 dB lower
        float echoMs = 0, echoFeedback = 0;
        float pitch = 0; // the factor of every frequency; one also leaves it out
    };

    // Runs on the audio thread: it takes all of its memory when it is made.
    class BusDsp {
    public:
        static constexpr float kLongestEchoMs = 2000.0f, kStrongestEcho = 0.95f;

        BusDsp(int sampleRate, const DspSettings& settings)
            : rate(std::max(sampleRate, 8000)), echo(Frames(kLongestEchoMs / 1000.0f) + 1),
              shift(Frames(kShiftSeconds) + 2) {
            // Lengths without a common factor, a little longer on the right for width.
            constexpr float kCombs[] = {0.0297f, 0.0371f, 0.0411f, 0.0437f};
            constexpr float kPasses[] = {0.005f, 0.0017f};
            for (size_t side = 0; side < 2; ++side) {
                const float wider = side ? 1.023f : 1.0f;
                for (size_t i = 0; i < 4; ++i)
                    rooms[side].combs[i].samples.assign(Frames(kCombs[i] * wider) + 1, 0.0f);
                for (size_t i = 0; i < 2; ++i)
                    rooms[side].passes[i].samples.assign(Frames(kPasses[i] * wider) + 1, 0.0f);
            }
            Set(settings);
        }

        // What still sounds goes on with the new settings.
        void Set(const DspSettings& next) {
            set = next;
            const float highest = static_cast<float>(rate) * 0.45f;
            low.on = set.lowpassHz > 0 && set.lowpassHz < highest;
            high.on = set.highpassHz > 0;
            if (low.on)
                low.Tune(set.lowpassHz / static_cast<float>(rate), false);
            if (high.on)
                high.Tune(std::min(set.highpassHz, highest) / static_cast<float>(rate), true);
            set.echoFeedback = std::clamp(set.echoFeedback, 0.0f, kStrongestEcho);
            echoFrames = std::clamp<size_t>(Frames(set.echoMs / 1000.0f), 1, echo.size() - 1);
            const float seconds = set.reverbSeconds > 0 ? set.reverbSeconds : 1.0f;
            for (Room& room : rooms)
                for (Line& comb : room.combs)
                    comb.gain = std::pow(10.0f, -3.0f * static_cast<float>(comb.samples.size()) /
                                                    (seconds * static_cast<float>(rate)));
        }

        void Process(float* stereo, int frames) {
            const bool shifts = set.pitch > 0 && set.pitch != 1.0f;
            const bool echoes = set.echoMs > 0 && set.echoFeedback > 0;
            const bool rooming = set.reverbWet > 0;
            for (int i = 0; i < frames; ++i) {
                Frame at{stereo[i * 2], stereo[i * 2 + 1]};
                if (shifts)
                    at = Shift(at);
                for (size_t side = 0; side < 2; ++side) {
                    if (low.on)
                        at[side] = low.Run(at[side], side);
                    if (high.on)
                        at[side] = high.Run(at[side], side);
                }
                if (echoes)
                    at = Echo(at);
                if (rooming) {
                    const float middle = (at[0] + at[1]) * 0.5f;
                    for (size_t side = 0; side < 2; ++side)
                        at[side] += (rooms[side].Run(middle) - at[side]) * set.reverbWet;
                }
                stereo[i * 2] = at[0];
                stereo[i * 2 + 1] = at[1];
            }
        }

    private:
        using Frame = std::array<float, 2>;
        static constexpr float kShiftSeconds = 0.06f;
        // Too quiet to hear. Without it the tail ends in numbers that are slow to add.
        static constexpr float kFloor = 1e-15f;

        size_t Frames(float seconds) const {
            return static_cast<size_t>(std::max(seconds, 0.0f) * static_cast<float>(rate));
        }

        struct Filter {
            bool on = false;
            float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            std::array<Frame, 2> kept{};

            void Tune(float turns, bool highpass) {
                const float w = 2.0f * std::numbers::pi_v<float> * turns, c = std::cos(w);
                const float alpha = std::sin(w) / std::numbers::sqrt2_v<float>, a0 = 1.0f + alpha;
                const float edge = highpass ? 1.0f + c : 1.0f - c;
                b0 = b2 = edge / 2.0f / a0;
                b1 = (highpass ? -edge : edge) / a0;
                a1 = -2.0f * c / a0;
                a2 = (1.0f - alpha) / a0;
            }
            float Run(float in, size_t side) {
                auto& [z1, z2] = kept[side];
                const float out = b0 * in + z1;
                z1 = b1 * in - a1 * out + z2 + kFloor;
                z2 = b2 * in - a2 * out;
                return out;
            }
        };

        struct Line {
            std::vector<float> samples;
            size_t at = 0;
            float gain = 0.5f;

            float Comb(float in) {
                float& cell = samples[at];
                const float out = cell;
                cell = in + out * gain + kFloor;
                at = (at + 1) % samples.size();
                return out;
            }
            float AllPass(float in) {
                float& cell = samples[at];
                const float late = cell, out = late - in * 0.7f;
                cell = in + out * 0.7f + kFloor;
                at = (at + 1) % samples.size();
                return out;
            }
        };
        struct Room {
            std::array<Line, 4> combs;
            std::array<Line, 2> passes;

            float Run(float in) {
                float sum = 0;
                for (Line& comb : combs)
                    sum += comb.Comb(in);
                sum *= 0.25f;
                for (Line& pass : passes)
                    sum = pass.AllPass(sum);
                return sum;
            }
        };

        Frame Echo(const Frame& in) {
            const Frame late = echo[(echoAt + echo.size() - echoFrames) % echo.size()];
            const Frame out{in[0] + late[0] * set.echoFeedback + kFloor,
                            in[1] + late[1] * set.echoFeedback + kFloor};
            echo[echoAt] = out;
            echoAt = (echoAt + 1) % echo.size();
            return out;
        }

        // Two readers run through the last moments faster or slower than they were written. Each is
        // silent when it jumps back.
        Frame Shift(const Frame& in) {
            shift[shiftAt] = in;
            const float window = static_cast<float>(shift.size() - 2);
            Frame out{};
            for (const float half : {0.0f, 0.5f}) {
                const float place = std::fmod(shiftPlace + half, 1.0f);
                const float back = place * window, whole = std::floor(back), part = back - whole;
                const size_t newer = (shiftAt + shift.size() - static_cast<size_t>(whole)) % shift.size();
                const size_t older = (newer + shift.size() - 1) % shift.size();
                const float loud = std::sin(std::numbers::pi_v<float> * place);
                for (size_t side = 0; side < 2; ++side)
                    out[side] +=
                        (shift[newer][side] + (shift[older][side] - shift[newer][side]) * part) * loud * loud;
            }
            shiftAt = (shiftAt + 1) % shift.size();
            shiftPlace += (1.0f - set.pitch) / window;
            shiftPlace -= std::floor(shiftPlace);
            return out;
        }

        int rate;
        DspSettings set;
        Filter low, high;
        std::vector<Frame> echo, shift;
        size_t echoAt = 0, echoFrames = 1, shiftAt = 0;
        float shiftPlace = 0;
        std::array<Room, 2> rooms;
    };
}
