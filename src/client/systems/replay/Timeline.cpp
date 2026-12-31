#include "client/systems/replay/Timeline.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <iterator>

namespace perlin::replay {
    bool SafeMediaName(const std::string& name) {
        if (name.empty() || name.size() > 180 || name == "." || name == "..")
            return false;
        return std::ranges::all_of(name, [](unsigned char c) {
            return std::isalnum(c) || c == '_' || c == '-' || c == '.';
        });
    }
    bool ClassifyMedia(const std::string& ext, MediaKind& kind) {
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".webp")
            kind = MediaKind::Image;
        else if (ext == ".mp4" || ext == ".mkv" || ext == ".mov" || ext == ".webm" || ext == ".avi" ||
                 ext == ".gif")
            kind = MediaKind::Video;
        else if (ext == ".mp3" || ext == ".wav" || ext == ".ogg" || ext == ".flac" || ext == ".m4a" ||
                 ext == ".aac" || ext == ".opus")
            kind = MediaKind::Audio;
        else
            return false;
        return true;
    }
    const char* InterpName(Interp i) {
        switch (i) {
        case Interp::Smooth:
            return "Smooth";
        case Interp::Linear:
            return "Linear";
        case Interp::Hold:
            return "Hold";
        case Interp::EaseIn:
            return "Ease In";
        case Interp::EaseOut:
            return "Ease Out";
        case Interp::EaseInOut:
            return "Ease In/Out";
        }
        return "?";
    }

    double Ease(Interp i, double u) {
        u = std::clamp(u, 0.0, 1.0);
        switch (i) {
        case Interp::Hold:
            return 0.0;
        case Interp::EaseIn:
            return u * u;
        case Interp::EaseOut:
            return 1.0 - (1.0 - u) * (1.0 - u);
        case Interp::EaseInOut:
            return u * u * (3.0 - 2.0 * u);
        default:
            return u;
        }
    }

    const char* ShotName(Shot shot) {
        switch (shot) {
        case Shot::Fly:
            return "Fly";
        case Shot::Circle:
            return "Circle";
        case Shot::Follow:
            return "Follow";
        case Shot::Still:
            return "Still";
        case Shot::Player:
            return "Player";
        }
        return "?";
    }

    namespace {
        constexpr double kExportBoundaryToleranceMs = 0.01;
        constexpr long long kMaxExportFrames = 100'000'000;

        template <class K> size_t Upper(const std::vector<K>& v, double t) {
            return static_cast<size_t>(std::upper_bound(v.begin(), v.end(), t,
                                                        [](double value, const K& key) {
                                                            return value < key.tMs;
                                                        }) -
                                       v.begin());
        }
    }

    namespace {
        float EvalValue(const std::vector<ValueKey>& v, double t, float fallback, bool wrapDay) {
            if (v.empty())
                return fallback;
            const size_t hi = Upper(v, t);
            if (hi == 0)
                return v.front().value;
            if (hi >= v.size())
                return v.back().value;
            const ValueKey& a = v[hi - 1];
            const ValueKey& b = v[hi];
            if (a.interp == Interp::Hold)
                return a.value;
            const double u = Ease(a.interp == Interp::Smooth ? Interp::EaseInOut : a.interp,
                                  (t - a.tMs) / std::max(1.0, b.tMs - a.tMs));
            double bv = b.value;
            if (wrapDay) {
                while (bv < a.value)
                    bv += 24000.0;
            }
            return static_cast<float>(a.value + (bv - a.value) * u);
        }
    }

    float Timeline::SpeedAt(double t, float fallback) const {
        return std::clamp(EvalValue(speed, t, fallback, false), 0.001f, 1000.0f);
    }

    bool Timeline::TimeOfDayAt(double t, float& ticks) const {
        if (timeOfDay.empty())
            return false;
        ticks = freezeTimeOfDay ? timeOfDay.front().value : EvalValue(timeOfDay, t, 0.0f, true);
        ticks = std::fmod(std::fmod(ticks, 24000.0f) + 24000.0f, 24000.0f);
        return true;
    }

    namespace {
        template <class K> void Put(std::vector<K>& v, const K& k) {
            for (K& e : v) {
                if (std::fabs(e.tMs - k.tMs) < kKeyMergeMs) {
                    e = k;
                    return;
                }
            }
            v.push_back(k);
            std::ranges::sort(v, [](const K& a, const K& b) {
                return a.tMs < b.tMs;
            });
        }
        template <class K> bool Drop(std::vector<K>& v, double t, double tol) {
            size_t best = v.size();
            double bd = tol;
            for (size_t i = 0; i < v.size(); i++) {
                const double d = std::fabs(v[i].tMs - t);
                if (d <= bd) {
                    bd = d;
                    best = i;
                }
            }
            if (best == v.size())
                return false;
            v.erase(v.begin() + static_cast<long>(best));
            return true;
        }
    }

    std::string CloseKeyError(const char* track, std::vector<double> timesMs) {
        std::ranges::sort(timesMs);
        const auto close = std::ranges::adjacent_find(timesMs, [](double a, double b) {
            return b - a < kKeyMergeMs;
        });
        if (close == timesMs.end())
            return {};
        char text[160];
        std::snprintf(text, sizeof text,
                      "%s keys at %.0f and %.0f ms are less than %.0f ms apart; for a cut, make the key "
                      "before it a hold",
                      track, *close, *std::next(close), kKeyMergeMs);
        return text;
    }

    void Timeline::SetCamera(const CamKey& k) {
        Put(camera, k);
    }
    void Timeline::SetSpeed(const ValueKey& k) {
        Put(speed, k);
    }
    void Timeline::SetTimeOfDay(const ValueKey& k) {
        Put(timeOfDay, k);
    }
    void Timeline::SetSpeedBetween(double startMs, double endMs, float value, double durationMs) {
        if (startMs < kKeyMergeMs)
            startMs = 0;
        if (endMs - startMs < kKeyMergeMs)
            return;
        const std::vector<ValueKey> old = std::move(speed);
        speed.clear();
        const auto at = [&](double t) {
            return EvalValue(old, t, 1.0f, false);
        };
        const size_t covering = Upper(old, startMs);
        for (size_t i = 0; i < covering && old[i].tMs <= startMs - kKeyMergeMs; ++i)
            speed.push_back(old[i]);
        if (startMs > 0 && speed.empty())
            speed.push_back({0, at(0), Interp::Hold});
        // What came before must not begin to change towards the new speed.
        const double edge = startMs - kKeyMergeMs;
        if (!speed.empty() && speed.back().interp != Interp::Hold) {
            if (edge - speed.back().tMs >= kKeyMergeMs)
                speed.push_back({edge, at(edge), Interp::Hold});
            else
                speed.back().interp = Interp::Hold;
        }
        speed.push_back({startMs, value, Interp::Hold});
        const auto next = std::ranges::find_if(old, [&](const ValueKey& key) {
            return key.tMs >= endMs;
        });
        if (endMs <= durationMs - kKeyMergeMs && (next == old.end() || next->tMs >= endMs + kKeyMergeMs))
            speed.push_back({endMs, at(endMs), next == old.begin() ? Interp::Hold : std::prev(next)->interp});
        speed.insert(speed.end(), next, old.end());
        const auto same = std::ranges::unique(speed, [](const ValueKey& a, const ValueKey& b) {
            return a.interp == Interp::Hold && b.interp == Interp::Hold && a.value == b.value;
        });
        speed.erase(same.begin(), same.end());
        if (speed.size() == 1 && speed.front().value == 1.0f)
            speed.clear();
    }

    bool Timeline::RemoveNear(int track, double t, double tol) {
        if (track == kCameraTrack)
            return Drop(camera, t, tol);
        if (track == kSpeedTrack)
            return Drop(speed, t, tol);
        return Drop(timeOfDay, t, tol);
    }
    void Timeline::Clear() {
        camera.clear();
        speed.clear();
        timeOfDay.clear();
        freezeTimeOfDay = false;
    }

    namespace {
        void AdvanceExportFrames(const Timeline& timeline, double targetMs, double stepMs, double& timeMs,
                                 long long& frame) {
            while (timeMs < targetMs - kExportBoundaryToleranceMs && frame < kMaxExportFrames) {
                timeMs += stepMs * timeline.SpeedAt(timeMs);
                ++frame;
            }
        }
    }

    std::vector<double> ExportTimes(const Timeline& tl, double startMs, double endMs, double fps,
                                    const std::vector<double>& boundaries) {
        std::vector<double> out(boundaries.size());
        if (!std::isfinite(fps) || fps <= 0 || endMs <= startMs)
            return out;
        std::vector<size_t> order(boundaries.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::ranges::sort(order, [&](size_t a, size_t b) {
            return boundaries[a] < boundaries[b];
        });
        if (tl.speed.empty()) {
            for (size_t i = 0; i < boundaries.size(); ++i)
                out[i] = std::clamp(boundaries[i] - startMs, 0.0, endMs - startMs) / 1000.0;
            return out;
        }
        double t = startMs;
        long long frame = 0;
        const double step = 1000.0 / fps;
        for (size_t i : order) {
            const double target = std::clamp(boundaries[i], startMs, endMs);
            AdvanceExportFrames(tl, target, step, t, frame);
            out[i] = static_cast<double>(frame) / fps;
        }
        return out;
    }

    long long CountExportFrames(const Timeline& tl, double startMs, double endMs, double fps) {
        if (!(fps > 0) || endMs <= startMs)
            return 0;
        const double stepBase = 1000.0 / fps;
        if (tl.speed.empty())
            return static_cast<long long>(
                std::clamp(std::ceil((endMs - startMs - kExportBoundaryToleranceMs) / stepBase), 0.0,
                           static_cast<double>(kMaxExportFrames)));
        double t = startMs;
        long long n = 0;
        AdvanceExportFrames(tl, endMs, stepBase, t, n);
        return n;
    }
}
