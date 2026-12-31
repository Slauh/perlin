#include "client/features/replay/EditorFrame.hpp"
#include "client/features/replay/EditorWords.hpp"
#include "client/features/replay/Studio.hpp"
#include "client/systems/replay/TimelineEditor.hpp"
#include "util/TextMetrics.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <string>
#include <utility>

// The shots of the film, their pictures and the texts over them.
namespace perlin::replay {
    namespace {
        constexpr double kNewShotGapMs = 3000;
        constexpr double kPictureAgeMs = 1500;
        constexpr size_t kMaxPictures = 64;
        constexpr auto kPictureDelay = std::chrono::milliseconds(250);
        constexpr const char* kTextLayer = "replay_texts";

        // Whether both keys show the same thing at the same time.
        bool SameView(CamKey a, CamKey b) {
            for (CamKey* key : {&a, &b}) {
                key->tMs = 0;
                key->interp = Interp::Smooth;
                key->cut = false;
                key->turn = 0;
            }
            return a == b;
        }

        Texture ShrinkPicture(const uint8_t* pixels, uint32_t w, uint32_t h, uint32_t pitch, bool flip, int x,
                              int y, int width, int height) {
            Texture image;
            if (!pixels || pitch < 4 * w || x < 0 || y < 0 || width < 1 || height < 1 ||
                x + width > static_cast<int>(w) || y + height > static_cast<int>(h))
                return image;
            image.width = ui::kShotPictureW;
            image.height = ui::kShotPictureH;
            image.pixels.resize(static_cast<size_t>(image.width) * image.height * 4);
            // A few samples of each area keep thin lines from flickering in and out.
            constexpr int samples = 3;
            auto* out = image.pixels.data();
            for (int row = 0; row < image.height; ++row)
                for (int col = 0; col < image.width; ++col, out += 4) {
                    int sum[3]{};
                    for (int i = 0; i < samples * samples; ++i) {
                        const int px = x + (col * samples + i % samples) * width / (image.width * samples);
                        const int py = y + (row * samples + i / samples) * height / (image.height * samples);
                        const uint8_t* from =
                            pixels + static_cast<size_t>(flip ? static_cast<int>(h) - 1 - py : py) * pitch +
                            static_cast<size_t>(px) * 4;
                        for (int channel = 0; channel < 3; ++channel)
                            sum[channel] += from[2 - channel];
                    }
                    for (int channel = 0; channel < 3; ++channel)
                        out[channel] = static_cast<unsigned char>(sum[channel] / (samples * samples));
                    out[3] = 255;
                }
            return image;
        }
    }

    CamKey Studio::CurrentCameraKey() const {
        return {.tMs = replayCtl.TimeMs(),
                .x = camera.x,
                .y = camera.y,
                .z = camera.z,
                .yaw = camera.yaw,
                .pitch = camera.pitch,
                .fov = options.fov};
    }

    // Begins where the camera is, when that is a useful place to see the player from.
    void Studio::AimAtPlayer(CamKey& key) const {
        key.distance = 6;
        key.height = 2;
        if (!replayUi.player)
            return;
        const double dx = replayUi.player->x - key.x, dz = replayUi.player->z - key.z;
        const double distance = std::hypot(dx, dz);
        if (distance < 1.5 || distance > 64)
            return;
        key.distance = static_cast<float>(distance);
        key.height = static_cast<float>(std::clamp(key.y - replayUi.player->y, -32.0, 32.0));
        key.yaw = static_cast<float>(std::atan2(dz, dx) * 180 / std::numbers::pi);
    }

    // Sets the view of the shot that begins here, or adds one.
    void Studio::EditorAddCameraKey() {
        if (replayCtl.CatchingUp()) {
            SetStatus("One moment, the replay is still loading");
            return;
        }
        CamKey key = CurrentCameraKey();
        for (const CamKey& there : timeline.camera)
            if (std::abs(there.tMs - key.tMs) < kKeyMergeMs) {
                const CamKey view = key;
                key = there;
                key.x = view.x;
                key.y = view.y;
                key.z = view.z;
                key.yaw = view.yaw;
                key.pitch = view.pitch;
            }
        TimelineEditor(timeline, editorUi.sel).AddCamera(key);
        EditorSelect(kCameraTrack, editorUi.sel.index);
        timelineDirty = true;
    }

    void Studio::EditorAddShot(Shot kind) {
        if (replayCtl.CatchingUp()) {
            SetStatus("One moment, the replay is still loading");
            return;
        }
        CamKey key = CurrentCameraKey();
        key.shot = kind;
        key.cut = kind != Shot::Fly;
        if (kind == Shot::Circle) {
            key.facesPlayer = true;
            AimAtPlayer(key);
        } else if (kind == Shot::Follow) {
            key.distance = 5;
            key.height = 1.5f;
        }
        const auto here = std::ranges::find_if(timeline.camera, [&](const CamKey& there) {
            return std::abs(there.tMs - key.tMs) < kKeyMergeMs;
        });
        if (here != timeline.camera.end()) {
            // The new shot follows the one that begins here.
            const auto index = static_cast<int>(here - timeline.camera.begin());
            const double room = KeySpan(kCameraTrack, index).second - here->tMs;
            const double gap = std::min(kNewShotGapMs, room / 2);
            if (gap < kKeyMergeMs) {
                SetStatus("No room here, move the white line first");
                return;
            }
            key.tMs = here->tMs + gap;
            replayCtl.Seek(key.tMs);
        }
        TimelineEditor(timeline, editorUi.sel).AddCamera(key);
        EditorSelect(kCameraTrack, editorUi.sel.index);
        replayCtl.cameraMode = CameraMode::Keyframes;
        timelineDirty = true;
    }

    void Studio::EditorShotPictures(EditorFrame& f) {
        auto& e = editorUi;
        if (e.capture.valid() && e.capture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            Texture image;
            try {
                image = e.capture.get();
            } catch (const std::future_error&) {
                // The renderer dropped the frame. A later one is as good.
            }
            if (e.capturedShot && !image.pixels.empty()) {
                if (e.pictures.size() >= kMaxPictures)
                    e.pictures.pop_front();
                e.pictures.push_back({*e.capturedShot, std::move(image), {}});
            }
            e.capturedShot.reset();
        }

        const bool overlay = f.hud.Overlay().HasOverlay();
        const double viewEnd = e.view.start + e.view.span;
        const CamKey* wanted = nullptr;
        for (size_t i = 0; i < timeline.camera.size(); ++i) {
            const CamKey& key = timeline.camera[i];
            auto& shot = f.model.shots[i];
            // An outdated picture is still better than none while its shot is being changed.
            EditorUi::ShotPicture* picture = nullptr;
            bool current = false;
            double age = 0;
            for (auto& it : e.pictures) {
                const bool same = SameView(it.key, key);
                const double apart = std::abs(it.key.tMs - key.tMs);
                if ((!same && (current || apart > 0)) || (same && current && apart > age))
                    continue;
                picture = &it;
                current = same;
                age = apart;
            }
            if (picture && shot.end >= e.view.start && shot.start <= viewEnd) {
                if (picture->source.empty() || !overlay)
                    picture->source = f.hud.Overlay().AddGalleryImage(picture->image);
                shot.picture = picture->source;
            }
            const bool playing = f.t >= shot.start && (f.t < shot.end || i + 1 == timeline.camera.size());
            if (playing && (!current || age > kPictureAgeMs))
                wanted = &key;
        }
        if (e.capture.valid())
            return;
        const bool seen = renderer && wanted && replayCtl.cameraMode == CameraMode::Keyframes &&
                          !replayCtl.CatchingUp() && host.LoadingDone() && replayUi.status.empty() &&
                          e.menu.empty() && e.drag == ui::ReplayDrag::Idle && !e.typing &&
                          f.lay.previewW > 1 && f.lay.previewH > 1;
        if (!seen) {
            e.capturedShot.reset();
            return;
        }
        if (!e.capturedShot || *e.capturedShot != *wanted) {
            e.capturedShot = *wanted;
            e.capturedAt = f.now;
            return;
        }
        if (f.now - e.capturedAt < kPictureDelay)
            return;
        const auto pixel = [&](float gui) {
            return static_cast<int>(std::lround(gui * static_cast<float>(f.scale)));
        };
        const auto result = std::make_shared<std::promise<Texture>>();
        e.capture = result->get_future();
        renderer->RequestFrameCapture([result, x = pixel(f.lay.previewX + f.left), y = pixel(f.lay.previewY),
                                       width = pixel(f.lay.previewW),
                                       height = pixel(f.lay.previewH)](uint32_t w, uint32_t h, uint32_t pitch,
                                                                       const uint8_t* bgra, bool flip) {
            result->set_value(ShrinkPicture(bgra, w, h, pitch, flip, x, y, width, height));
        });
    }

    // The interface frees a picture as soon as no scene shows it.
    void Studio::EditorForgetHiddenPictures(const EditorFrame& f) {
        const auto& nodes = f.built.doc.scene.nodes;
        for (auto& picture : editorUi.pictures)
            if (!picture.source.empty() &&
                std::ranges::find(nodes, picture.source, &ui::SceneNode::src) == nodes.end())
                picture.source.clear();
    }

    void Studio::DrawFilmTexts(ui::Hud& hud) {
        auto& screen = hud.Overlay();
        const bool film = replayCtl.cameraMode == CameraMode::Keyframes || editorUi.open ||
                          (exportJob.active && exportJob.savedEditor);
        const double time = replayCtl.TimeMs();
        std::vector<const TextClip*> shown;
        if (replayCtl.Playing() && film && host.LoadingDone())
            for (const TextClip& clip : timeline.texts)
                if (time >= clip.startMs && time < clip.endMs && !clip.text.empty())
                    shown.push_back(&clip);
        if (shown.empty()) {
            screen.DropHosted(kTextLayer);
            return;
        }
        std::string content;
        for (const TextClip* clip : shown)
            content += clip->text + '\n' + std::to_string(clip->y) + ' ' + std::to_string(clip->size) + ' ' +
                       std::to_string(clip->color) + '\n';
        const float width = hud.GuiWidth(), height = hud.GuiHeight();
        const auto build = [&](ui::SceneBuilder& d) {
            for (const TextClip* clip : shown) {
                constexpr float usual = 8;
                const float wide = static_cast<float>(text::DefaultTextWidth(clip->text));
                const float size =
                    std::min(clip->size * height, usual * width * 0.96f / std::max(1.0f, wide));
                ui::SceneNode node;
                node.kind = ui::SceneNode::Text;
                node.w = width;
                node.y = std::round(clip->y * height - size / 2);
                node.h = size;
                node.size = size;
                node.lineHeight = size;
                node.align = "center";
                node.family = "minecraft-shadow";
                node.color = kTextColors[static_cast<size_t>(clip->color)].color;
                ui::SceneRun run;
                run.text = clip->text;
                node.runs.push_back(std::move(run));
                d.Add(std::move(node));
            }
        };
        screen.DrawHosted(kTextLayer, kTextLayer, std::hash<std::string>{}(content), build, UiLayer::Gui);
    }
}
