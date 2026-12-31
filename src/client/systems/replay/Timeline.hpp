#pragma once
#include <string>
#include <vector>

namespace perlin::replay {
    inline constexpr int kTrackCount = 3;
    enum Track : int { kCameraTrack = 0, kSpeedTrack = 1, kTimeOfDayTrack = 2 };

    // A key set closer than this to another one replaces it, so the editor can adjust keys in place.
    inline constexpr double kKeyMergeMs = 50.0;
    // Names the first two keys that would merge, for callers whose keys must all survive.
    std::string CloseKeyError(const char* track, std::vector<double> timesMs);

    enum class Interp { Smooth = 0, Linear = 1, Hold = 2, EaseIn = 3, EaseOut = 4, EaseInOut = 5 };
    const char* InterpName(Interp i);
    double Ease(Interp i, double fraction);

    enum class Shot { Fly = 0, Circle = 1, Follow = 2, Still = 3, Player = 4 };
    inline constexpr int kShotCount = 5;
    const char* ShotName(Shot shot);

    // A camera key begins a shot, which lasts until the next key.
    struct CamKey {
        double tMs = 0;
        double x = 0, y = 0, z = 0;
        float yaw = 0, pitch = 0, roll = 0, fov = 70;
        Interp interp = Interp::Smooth;
        Shot shot = Shot::Fly;
        bool facesPlayer = false; // a Circle goes around the player then, and around its own spot otherwise
        bool cut = false;
        float distance = 8, height = 3, turn = 180;
        bool operator==(const CamKey&) const = default;
        bool CutsToNext() const {
            return cut || interp == Interp::Hold;
        }
    };
    struct ValueKey {
        double tMs = 0;
        float value = 1;
        Interp interp = Interp::Linear;
        bool operator==(const ValueKey&) const = default;
    };
    struct CamPose {
        double x = 0, y = 0, z = 0;
        float yaw = 0, pitch = 0, roll = 0, fov = 70;
        bool throughEyes = false; // of the recorded player
    };

    enum class MediaKind { Image, Video, Audio };
    struct MediaClip {
        MediaKind kind = MediaKind::Image;
        std::string file, label;
        double startMs = 0, endMs = 5000, offsetMs = 0;
        float x = 0.05f, y = 0.05f, width = 0.3f, height = 0.3f, volume = 1.0f;
        bool operator==(const MediaClip&) const = default;
    };
    struct TextClip {
        std::string text;
        double startMs = 0, endMs = 4000;
        float y = 0.85f, size = 0.08f; // of the height of the picture
        int color = 0;
        bool operator==(const TextClip&) const = default;
    };
    inline constexpr size_t kMaxTextClips = 128, kMaxTextBytes = 160;
    inline constexpr int kTextColorCount = 6;
    struct SceneSettings {
        bool hideHud = true, showPlayers = true, showEntities = true, showNametags = true;
        int fog = 0, fogColor = 0, weather = 0; // recorded, custom; recorded, clear, rain, storm
        float fogDistance = 96.0f;
        bool operator==(const SceneSettings&) const = default;
    };
    bool SafeMediaName(const std::string& name);
    bool ClassifyMedia(const std::string& extension, MediaKind& kind);
    struct Timeline {
        std::vector<CamKey> camera;
        std::vector<ValueKey> speed;
        std::vector<ValueKey> timeOfDay;
        bool freezeTimeOfDay = false;
        SceneSettings scene;
        std::vector<MediaClip> media;
        std::vector<TextClip> texts;
        double inMs = -1, outMs = -1;
        bool operator==(const Timeline&) const = default;

        bool Empty() const {
            return camera.empty() && speed.empty() && timeOfDay.empty() && media.empty() && texts.empty() &&
                   scene == SceneSettings{} && !freezeTimeOfDay && inMs < 0 && outMs < 0;
        }
        // `player` is the view of the recorded player at this time. Without it the shots that need it stand
        // still at their key. The last shot ends at `durationMs`.
        bool EvaluateCamera(double tMs, CamPose& out, const CamPose* player = nullptr,
                            double durationMs = 0) const;
        float SpeedAt(double tMs, float fallback = 1.0f) const;
        bool TimeOfDayAt(double tMs, float& ticks) const;

        void SetCamera(const CamKey& k);
        void SetSpeed(const ValueKey& k);
        void SetTimeOfDay(const ValueKey& k);
        // Plays the time between `startMs` and `endMs` at one speed and leaves the rest as it was.
        void SetSpeedBetween(double startMs, double endMs, float value, double durationMs);
        bool RemoveNear(int track, double tMs, double toleranceMs = 150);
        void Clear();

        std::string ToJson() const;
        static bool FromJson(const std::string& text, Timeline& out);
    };

    // Map sorted replay-time boundaries onto the exact exported frame clock.
    // Returned seconds are relative to the selected export range.
    std::vector<double> ExportTimes(const Timeline& tl, double startMs, double endMs, double fps,
                                    const std::vector<double>& boundaries);
    long long CountExportFrames(const Timeline& tl, double startMs, double endMs, double fps);
}
