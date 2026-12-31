#include "client/systems/replay/Timeline.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "util/JsonValue.hpp"

namespace perlin::replay {
    namespace {
        constexpr double kMaxTimestampMs = std::numeric_limits<std::uint32_t>::max();
    }

    std::string Timeline::ToJson() const {
        json::Value root = json::Value::MakeObject();
        json::Value cams = json::Value::MakeArray();
        for (const CamKey& k : camera) {
            json::Value o = json::Value::MakeObject();
            o.Set("t", json::Value(static_cast<double>(k.tMs)));
            o.Set("x", json::Value(static_cast<double>(k.x)));
            o.Set("y", json::Value(static_cast<double>(k.y)));
            o.Set("z", json::Value(static_cast<double>(k.z)));
            o.Set("yaw", json::Value(static_cast<double>(k.yaw)));
            o.Set("pitch", json::Value(static_cast<double>(k.pitch)));
            o.Set("roll", json::Value(static_cast<double>(k.roll)));
            o.Set("fov", json::Value(static_cast<double>(k.fov)));
            o.Set("i", json::Value(static_cast<double>(static_cast<int>(k.interp))));
            if (k.shot != Shot::Fly) {
                o.Set("shot", json::Value(static_cast<int>(k.shot)));
                o.Set("distance", json::Value(static_cast<double>(k.distance)));
                o.Set("height", json::Value(static_cast<double>(k.height)));
                o.Set("turn", json::Value(static_cast<double>(k.turn)));
            }
            if (k.facesPlayer)
                o.Set("facesPlayer", json::Value(true));
            if (k.cut)
                o.Set("cut", json::Value(true));
            cams.Push(o);
        }
        root.Set("camera", cams);
        const auto vals = [](const std::vector<ValueKey>& v) {
            json::Value a = json::Value::MakeArray();
            for (const ValueKey& k : v) {
                json::Value o = json::Value::MakeObject();
                o.Set("t", json::Value(static_cast<double>(k.tMs)));
                o.Set("v", json::Value(static_cast<double>(k.value)));
                o.Set("i", json::Value(static_cast<double>(static_cast<int>(k.interp))));
                a.Push(o);
            }
            return a;
        };
        root.Set("speed", vals(speed));
        root.Set("timeOfDay", vals(timeOfDay));
        root.Set("freezeTime", json::Value(freezeTimeOfDay));
        root.Set("in", json::Value(inMs));
        root.Set("out", json::Value(outMs));
        json::Value visual = json::Value::MakeObject();
        visual.Set("hideHud", json::Value(scene.hideHud));
        visual.Set("players", json::Value(scene.showPlayers));
        visual.Set("entities", json::Value(scene.showEntities));
        visual.Set("nametags", json::Value(scene.showNametags));
        visual.Set("fog", json::Value(scene.fog));
        visual.Set("fogColor", json::Value(scene.fogColor));
        visual.Set("fogDistance", json::Value(static_cast<double>(scene.fogDistance)));
        visual.Set("weather", json::Value(scene.weather));
        root.Set("scene", visual);
        json::Value clips = json::Value::MakeArray();
        for (const auto& c : media) {
            json::Value o = json::Value::MakeObject();
            o.Set("kind", json::Value(static_cast<int>(c.kind)));
            o.Set("file", json::Value(c.file));
            o.Set("label", json::Value(c.label));
            o.Set("start", json::Value(c.startMs));
            o.Set("end", json::Value(c.endMs));
            o.Set("offset", json::Value(c.offsetMs));
            o.Set("x", json::Value(static_cast<double>(c.x)));
            o.Set("y", json::Value(static_cast<double>(c.y)));
            o.Set("width", json::Value(static_cast<double>(c.width)));
            o.Set("height", json::Value(static_cast<double>(c.height)));
            o.Set("volume", json::Value(static_cast<double>(c.volume)));
            clips.Push(o);
        }
        root.Set("media", clips);
        if (!texts.empty()) {
            json::Value list = json::Value::MakeArray();
            for (const TextClip& c : texts) {
                json::Value o = json::Value::MakeObject();
                o.Set("text", json::Value(c.text));
                o.Set("start", json::Value(c.startMs));
                o.Set("end", json::Value(c.endMs));
                o.Set("y", json::Value(static_cast<double>(c.y)));
                o.Set("size", json::Value(static_cast<double>(c.size)));
                o.Set("color", json::Value(c.color));
                list.Push(o);
            }
            root.Set("texts", list);
        }
        return root.Dump();
    }

    bool Timeline::FromJson(const std::string& text, Timeline& out) {
        json::Value root;
        std::string err;
        if (!json::Value::Parse(text, root, err))
            return false;
        Timeline tl;
        const auto num = [](const json::Value& o, const char* k, double d) {
            const json::Value* f = o.Find(k);
            return f ? f->NumberOr(d) : d;
        };
        const auto interpolation = [&](const json::Value& key, Interp fallback) {
            const int value = static_cast<int>(num(key, "i", static_cast<int>(fallback)));
            return static_cast<Interp>(
                std::clamp(value, static_cast<int>(Interp::Smooth), static_cast<int>(Interp::EaseInOut)));
        };
        const auto bounded = [&](const json::Value& o, const char* key, double fallback, double lo,
                                 double hi) {
            const double n = num(o, key, fallback);
            return std::isfinite(n) ? std::clamp(n, lo, hi) : fallback;
        };
        const auto isOn = [](const json::Value& o, const char* key) {
            const auto* f = o.Find(key);
            return f && f->BoolOr(false);
        };
        if (const json::Value* a = root.Find("camera"); a && a->IsArray())
            for (const json::Value& o : a->ArrayOrEmpty()) {
                CamKey k;
                k.tMs = num(o, "t", 0);
                k.x = num(o, "x", 0);
                k.y = num(o, "y", 0);
                k.z = num(o, "z", 0);
                k.yaw = static_cast<float>(num(o, "yaw", 0));
                k.pitch = static_cast<float>(num(o, "pitch", 0));
                k.roll = static_cast<float>(num(o, "roll", 0));
                k.fov = static_cast<float>(num(o, "fov", 70));
                k.interp = interpolation(o, Interp::Smooth);
                k.shot = static_cast<Shot>(static_cast<int>(bounded(o, "shot", 0, 0, kShotCount - 1)));
                k.facesPlayer = isOn(o, "facesPlayer");
                k.cut = isOn(o, "cut");
                k.distance = static_cast<float>(bounded(o, "distance", 8, 0.5, 128));
                k.height = static_cast<float>(bounded(o, "height", 3, -64, 64));
                k.turn = static_cast<float>(bounded(o, "turn", 180, -3600, 3600));
                tl.camera.push_back(k);
            }
        const auto readVals = [&](const char* name, std::vector<ValueKey>& v) {
            if (const json::Value* a = root.Find(name); a && a->IsArray())
                for (const json::Value& o : a->ArrayOrEmpty()) {
                    ValueKey k;
                    k.tMs = num(o, "t", 0);
                    k.value = static_cast<float>(num(o, "v", 1));
                    k.interp = interpolation(o, Interp::Linear);
                    v.push_back(k);
                }
        };
        readVals("speed", tl.speed);
        readVals("timeOfDay", tl.timeOfDay);
        if (const json::Value* f = root.Find("freezeTime"))
            tl.freezeTimeOfDay = f->BoolOr(false);
        tl.inMs = bounded(root, "in", -1, -1, kMaxTimestampMs);
        tl.outMs = bounded(root, "out", -1, -1, kMaxTimestampMs);
        if (tl.inMs >= 0 && tl.outMs >= 0 && tl.inMs >= tl.outMs)
            tl.outMs = -1;
        const auto string = [](const json::Value& o, const char* key) {
            const auto* p = o.Find(key);
            return p ? p->StringOr("") : std::string();
        };
        if (const auto* v = root.Find("scene"); v && v->IsObject()) {
            const auto flag = [&](const char* key) {
                const auto* f = v->Find(key);
                return !f || f->BoolOr(true);
            };
            tl.scene.hideHud = flag("hideHud");
            tl.scene.showPlayers = flag("players");
            tl.scene.showEntities = flag("entities");
            tl.scene.showNametags = flag("nametags");
            tl.scene.fog = static_cast<int>(bounded(*v, "fog", 0, 0, 2));
            tl.scene.fogColor = static_cast<int>(bounded(*v, "fogColor", 0, 0, 5));
            tl.scene.fogDistance = static_cast<float>(bounded(*v, "fogDistance", 96, 4, 16384));
            tl.scene.weather = static_cast<int>(bounded(*v, "weather", 0, 0, 3));
        }
        if (const auto* a = root.Find("media"); a && a->IsArray())
            for (const auto& o : a->ArrayOrEmpty()) {
                if (tl.media.size() >= 128)
                    break;
                MediaClip c;
                c.file = string(o, "file");
                c.label = string(o, "label").substr(0, 160);
                if (!SafeMediaName(c.file))
                    continue;
                c.kind = static_cast<MediaKind>(static_cast<int>(bounded(o, "kind", 0, 0, 2)));
                c.startMs = bounded(o, "start", 0, 0, kMaxTimestampMs);
                c.endMs = bounded(o, "end", 5000, 0, kMaxTimestampMs);
                if (c.endMs <= c.startMs)
                    continue;
                c.offsetMs = bounded(o, "offset", 0, 0, kMaxTimestampMs);
                c.width = static_cast<float>(bounded(o, "width", 0.3, 0.02, 1));
                c.height = static_cast<float>(bounded(o, "height", 0.3, 0.02, 1));
                c.x = static_cast<float>(bounded(o, "x", 0.05, 0, 1 - c.width));
                c.y = static_cast<float>(bounded(o, "y", 0.05, 0, 1 - c.height));
                c.volume = static_cast<float>(bounded(o, "volume", 1, 0, 2));
                tl.media.push_back(std::move(c));
            }
        if (const auto* a = root.Find("texts"); a && a->IsArray())
            for (const auto& o : a->ArrayOrEmpty()) {
                if (tl.texts.size() >= kMaxTextClips)
                    break;
                TextClip c;
                c.text = string(o, "text");
                std::erase_if(c.text, [](unsigned char byte) {
                    return byte < 0x20;
                });
                c.startMs = bounded(o, "start", 0, 0, kMaxTimestampMs);
                c.endMs = bounded(o, "end", 4000, 0, kMaxTimestampMs);
                if (c.text.empty() || c.text.size() > kMaxTextBytes || c.endMs <= c.startMs)
                    continue;
                c.y = static_cast<float>(bounded(o, "y", 0.85, 0, 1));
                c.size = static_cast<float>(bounded(o, "size", 0.08, 0.02, 0.4));
                c.color = static_cast<int>(bounded(o, "color", 0, 0, kTextColorCount - 1));
                tl.texts.push_back(std::move(c));
            }
        const auto byTime = [](const auto& a, const auto& b) {
            return a.tMs < b.tMs;
        };
        std::ranges::sort(tl.camera, byTime);
        std::ranges::sort(tl.speed, byTime);
        std::ranges::sort(tl.timeOfDay, byTime);
        out = std::move(tl);
        return true;
    }
}
