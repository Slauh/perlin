#include "client/features/replay/EditorFrame.hpp"
#include "client/features/replay/EditorWords.hpp"
#include "client/features/replay/PlaybackControls.hpp"
#include "client/features/replay/Studio.hpp"
#include "client/systems/bindings/Keys.hpp"
#include "client/systems/replay/EditorSliders.hpp"
#include "client/systems/replay/TimelineEditor.hpp"
#include "client/ui/TextEdit.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>
#include <utility>

// What the settings, the lists and the Add button of the editor do.
namespace perlin::replay {
    namespace {
        constexpr double kStepMs = 100, kFineStepMs = 10;
        constexpr double kNewSpeedMs = 3000, kNewTextMs = 4000;
        constexpr float kNewSpeed = 0.5f;
        constexpr float kNoon = 6000;
        constexpr float kLeastPart = 0.02f;

        int NumberAfter(const std::string& id, char mark) {
            const size_t at = id.find(mark);
            int number = -1;
            if (at != std::string::npos)
                std::from_chars(id.data() + at + 1, id.data() + id.size(), number);
            return number;
        }

        template <class List, class Name>
        ui::EditorMenu MenuOf(const std::string& owner, const List& list, int chosen, Name&& name) {
            ui::EditorMenu menu{owner, {}};
            int index = 0;
            for (const auto& entry : list) {
                menu.items.push_back({owner + "=" + std::to_string(index), name(entry), index == chosen});
                ++index;
            }
            return menu;
        }
        constexpr auto kWordText = [](const EditorWord& word) {
            return word.text;
        };
        constexpr auto kOwnName = [](const auto& entry) {
            return entry.name;
        };
        constexpr auto kItself = [](const char* text) {
            return text;
        };
    }

    void Studio::EditorSelect(int track, int index) {
        auto& e = editorUi;
        e.sideScroll = 0;
        e.sel = {track, index};
        e.mediaSelection = e.textSelection = -1;
        if (index >= 0)
            e.layout.inspector = true;
    }

    void Studio::EditorSelectMedia(int index) {
        EditorSelect(-1, -1);
        editorUi.mediaSelection = index;
        editorUi.layout.inspector = true;
    }

    void Studio::EditorSelectText(int index) {
        EditorSelect(-1, -1);
        editorUi.textSelection = index;
        editorUi.layout.inspector = true;
    }

    bool Studio::EditorHasSelection() const {
        return editorUi.mediaSelection >= 0 || editorUi.textSelection >= 0 || editorUi.sel.index >= 0;
    }

    void Studio::EditorDropInvalidSelection() {
        auto& e = editorUi;
        TimelineEditor(timeline, e.sel).DropInvalidSelection();
        if (e.mediaSelection >= static_cast<int>(timeline.media.size()))
            e.mediaSelection = -1;
        if (e.textSelection >= static_cast<int>(timeline.texts.size()))
            e.textSelection = -1;
        if (e.typing && !SelectedText())
            EditorFinishTyping();
        if (timeline.camera.empty() && replayCtl.cameraMode == CameraMode::Keyframes)
            replayCtl.cameraMode = CameraMode::Free;
    }

    MediaClip* Studio::SelectedMedia() {
        const int index = editorUi.mediaSelection;
        return index >= 0 && index < static_cast<int>(timeline.media.size())
                   ? &timeline.media[static_cast<size_t>(index)]
                   : nullptr;
    }

    TextClip* Studio::SelectedText() {
        const int index = editorUi.textSelection;
        return editorUi.mediaSelection < 0 && index >= 0 && index < static_cast<int>(timeline.texts.size())
                   ? &timeline.texts[static_cast<size_t>(index)]
                   : nullptr;
    }

    bool Studio::EditorDeleteSelected() {
        auto& e = editorUi;
        if (SelectedMedia())
            timeline.media.erase(timeline.media.begin() + e.mediaSelection);
        else if (SelectedText())
            timeline.texts.erase(timeline.texts.begin() + e.textSelection);
        else if (!TimelineEditor(timeline, e.sel).DeleteSelected())
            return false;
        EditorSelect(-1, -1);
        timelineDirty = true;
        return true;
    }

    void Studio::EditorBeginTyping(Timeline before) {
        auto& e = editorUi;
        e.typing = true;
        e.typingStart = std::move(before);
        ui::TextEdit::Focused().Reset();
        inputManager.TakeTyped();
    }

    void Studio::EditorFinishTyping() {
        auto& e = editorUi;
        if (!e.typing)
            return;
        e.typing = false;
        if (std::erase_if(timeline.texts, [](const TextClip& clip) {
                return clip.text.empty();
            }) > 0)
            e.textSelection = -1;
        if (e.typingStart)
            EditorRecord(std::move(*e.typingStart));
        e.typingStart.reset();
        input.SetTextMode(false);
    }

    void Studio::EditorTyped() {
        for (const auto& event : inputManager.TakeTyped()) {
            if (!event.character && (event.key == Key::Escape || event.key == Key::Enter)) {
                EditorFinishTyping();
                return;
            }
            TextClip* clip = SelectedText();
            if (!clip)
                return;
            ui::TextLimits limits;
            limits.maxBytes = kMaxTextBytes;
            ui::TextEdit::Focused().Apply(event, clip->text, limits);
            timelineDirty = true;
        }
    }

    void Studio::EditorAddText(const EditorFrame& f) {
        if (timeline.texts.size() >= kMaxTextClips) {
            SetStatus("There are 128 texts already");
            return;
        }
        Timeline before = EditorState();
        TextClip clip;
        clip.startMs = std::clamp(f.t, 0.0, std::max(0.0, f.dur - kKeyMergeMs));
        clip.endMs = std::min(f.dur, clip.startMs + kNewTextMs);
        timeline.texts.push_back(std::move(clip));
        EditorSelectText(static_cast<int>(timeline.texts.size()) - 1);
        EditorBeginTyping(std::move(before));
        timelineDirty = true;
    }

    void Studio::EditorAddSpeed(const EditorFrame& f) {
        const double start = f.t < kKeyMergeMs ? 0 : f.t, end = std::min(f.dur, start + kNewSpeedMs);
        if (end - start < 2 * kKeyMergeMs) {
            SetStatus("The replay ends here, move the white line first");
            return;
        }
        timeline.SetSpeedBetween(start, end, kNewSpeed, f.dur);
        const auto begun = std::ranges::count_if(timeline.speed, [&](const ValueKey& key) {
            return key.tMs <= start;
        });
        EditorSelect(kSpeedTrack, static_cast<int>(begun) - 1);
        timelineDirty = true;
    }

    void Studio::EditorAddMarker(double tMs) {
        replayCtl.AddPlaybackMarker("Marker " + std::to_string(replayCtl.Markers().size() + 1),
                                    static_cast<uint32_t>(tMs));
        replayUi.dirty = true;
        SetStatus("Marker added at " + ui::FormatReplayTime(tMs));
    }

    void Studio::EditorImportFile() {
        if (!host.PickMediaFile())
            SetStatus("Drop a file into the window");
    }

    void Studio::EditorSplitMedia(const EditorFrame& f) {
        MediaClip* clip = SelectedMedia();
        if (!clip || f.t <= clip->startMs || f.t >= clip->endMs || timeline.media.size() >= 128)
            return;
        MediaClip right = *clip;
        if (clip->kind != MediaKind::Image)
            right.offsetMs += ExportTimes(timeline, clip->startMs, f.t, 60.0, {f.t})[0] * 1000.0;
        right.startMs = f.t;
        clip->endMs = f.t;
        timeline.media.insert(timeline.media.begin() + editorUi.mediaSelection + 1, std::move(right));
        ++editorUi.mediaSelection;
        timelineDirty = true;
    }

    ui::EditorMenu Studio::EditorMenuFor(const std::string& owner) const {
        using Menu = ui::EditorMenu;
        KeySelection sel = editorUi.sel;
        const auto keyOn = [&](int track, size_t count) {
            return sel.track == track && sel.index >= 0 && sel.index < static_cast<int>(count);
        };
        if (owner == "add")
            return {owner,
                    {{"add=shot", "Shot"},
                     {"add=speed", "Speed"},
                     {"add=music", "Music"},
                     {"add=picture", "Picture"},
                     {"add=video", "Video"},
                     {"add=text", "Text"},
                     {"add=time", "Time of day"},
                     {"add=marker", "Marker"}}};
        if (owner == "v_view") {
            const CameraMode mode = replayCtl.cameraMode;
            return {owner,
                    {{"v_view=0", "Your film", mode == CameraMode::Keyframes, !timeline.camera.empty()},
                     {"v_view=1", "Fly freely", mode == CameraMode::Free},
                     {"v_view=2", "Through the player's eyes", mode == CameraMode::Follow},
                     {"v_view=3", "Full screen"},
                     {"v_view=4", editorUi.layout.inspector ? "Hide the settings" : "Show the settings"}}};
        }
        if (keyOn(kCameraTrack, timeline.camera.size())) {
            const CamKey& key = timeline.camera[static_cast<size_t>(sel.index)];
            if (owner == "s_camera")
                return MenuOf(owner, kShotTexts, static_cast<int>(key.shot), kItself);
            if (owner == "s_look") {
                const char* own = key.shot == Shot::Circle ? "The spot it looks at" : "Straight ahead";
                return MenuOf(owner, std::array{own, "The player"}, key.facesPlayer, kItself);
            }
            if (owner == "s_next")
                return MenuOf(owner, std::array{"Cut: at once", "Smooth: glide over"}, !key.CutsToNext(),
                              kItself);
            if (owner == "s_ease")
                return MenuOf(owner, kEaseWords, static_cast<int>(key.interp), kWordText);
        }
        if (owner == "p_ease" && keyOn(kSpeedTrack, timeline.speed.size()))
            return MenuOf(owner, kEaseWords,
                          static_cast<int>(timeline.speed[static_cast<size_t>(sel.index)].interp), kWordText);
        if (owner == "d_ease" && keyOn(kTimeOfDayTrack, timeline.timeOfDay.size()))
            return MenuOf(owner, kEaseWords,
                          static_cast<int>(timeline.timeOfDay[static_cast<size_t>(sel.index)].interp),
                          kWordText);
        if (const size_t text = static_cast<size_t>(editorUi.textSelection); text < timeline.texts.size()) {
            const TextClip& clip = timeline.texts[text];
            if (owner == "x_place") {
                int place = 0;
                while (kTextPlaces[static_cast<size_t>(place)].name != TextPlaceName(clip.y))
                    ++place;
                return MenuOf(owner, kTextPlaces, place, kOwnName);
            }
            if (owner == "x_color")
                return MenuOf(owner, kTextColors, clip.color, kOwnName);
        }
        if (owner == "g_page")
            return MenuOf(owner, kPageNames, static_cast<int>(editorUi.inspectorTab), kWordText);
        if (owner == "g_play") {
            Menu menu{owner, {}};
            for (int i = 0; i < kSpeedStepCount; ++i)
                menu.items.push_back({owner + "=" + std::to_string(i),
                                      std::to_string(std::lround(kSpeedSteps[i] * 100)) + "%",
                                      i == replayUi.speedIdx});
            return menu;
        }
        if (owner == "v_weather")
            return MenuOf(owner, kWeatherNames, timeline.scene.weather, kItself);
        if (owner == "v_fog")
            return MenuOf(owner, kFogNames, timeline.scene.fog, kItself);
        if (owner == "v_fogcolor")
            return MenuOf(owner, kFogColorNames, timeline.scene.fogColor, kItself);
        return {};
    }

    // Returns true when the editor is no longer on the screen.
    bool Studio::EditorPick(const EditorFrame& f, const std::string& owner, int choice) {
        auto& e = editorUi;
        TimelineEditor keys(timeline, e.sel);
        if (owner == "v_view") {
            if (choice == 3) {
                EditorFullScreen();
                return true;
            }
            if (choice == 4)
                e.layout.inspector = !e.layout.inspector;
            else
                EditorSetView(choice == 0   ? CameraMode::Keyframes
                              : choice == 1 ? CameraMode::Free
                                            : CameraMode::Follow);
            return false;
        }
        if (owner == "g_page") {
            e.inspectorTab = static_cast<ui::ReplayInspector>(choice);
            e.sideScroll = 0;
            return false;
        }
        if (owner == "g_play") {
            SetPlaySpeed(choice);
            return false;
        }
        if (CamKey* key = keys.SelectedCamera()) {
            if (owner == "s_camera") {
                const Shot before = std::exchange(key->shot, static_cast<Shot>(choice));
                if (key->shot == Shot::Circle && before != Shot::Circle) {
                    key->facesPlayer = true;
                    AimAtPlayer(*key);
                } else if (before == Shot::Circle && key->shot != Shot::Circle)
                    key->facesPlayer = false;
            } else if (owner == "s_look")
                key->facesPlayer = choice == 1;
            else if (owner == "s_next") {
                key->cut = choice == 0;
                if (key->interp == Interp::Hold)
                    key->interp = Interp::Smooth;
            }
            if (owner != "s_ease")
                EditorSetView(CameraMode::Keyframes);
        }
        if (owner == "s_ease" || owner == "p_ease" || owner == "d_ease")
            keys.SetSelectedInterp(static_cast<Interp>(choice));
        if (TextClip* clip = SelectedText()) {
            if (owner == "x_place")
                clip->y = kTextPlaces[static_cast<size_t>(choice)].y;
            else if (owner == "x_color")
                clip->color = choice;
        }
        if (owner == "v_weather")
            timeline.scene.weather = choice;
        else if (owner == "v_fog")
            timeline.scene.fog = choice;
        else if (owner == "v_fogcolor")
            timeline.scene.fogColor = choice;
        return false;
    }

    void Studio::EditorStep(const EditorFrame& f, const std::string& id, int direction) {
        const double step = direction * (f.shift ? kFineStepMs : kStepMs);
        TimelineEditor keys(timeline, editorUi.sel);
        if (id == "s_start" || id == "p_start" || id == "d_start") {
            if (keys.Valid())
                keys.MoveSelectedBetween(keys.KeyTime(editorUi.sel.track, editorUi.sel.index) + step, f.dur);
        } else if (id == "g_from")
            EditorSetRange(true, std::max(0.0, replayUi.inMs) + step, f.dur);
        else if (id == "g_to")
            EditorSetRange(false, (replayUi.outMs >= 0 ? replayUi.outMs : f.dur) + step, f.dur);
        else if (TextClip* text = SelectedText()) {
            if (id == "x_start")
                text->startMs = std::clamp(text->startMs + step, 0.0, std::max(0.0, text->endMs - 1));
            else if (id == "x_end")
                text->endMs = std::clamp(text->endMs + step, std::min(f.dur, text->startMs + 1), f.dur);
        } else if (MediaClip* clip = SelectedMedia()) {
            if (id == "c_start") {
                const MediaClip original = *clip;
                EditorTrimStart(*clip, original, clip->startMs + step, f.dur);
            } else if (id == "c_end")
                clip->endMs = std::clamp(clip->endMs + step, std::min(f.dur, clip->startMs + 1), f.dur);
            else if (id == "c_offset")
                clip->offsetMs = std::max(0.0, clip->offsetMs + step);
        }
    }

    // `value` is the place of the slider for speeds, and the amount for everything else.
    void Studio::EditorSetValue(const EditorFrame& f, const std::string& id, double value) {
        TimelineEditor keys(timeline, editorUi.sel);
        const float amount = static_cast<float>(value);
        if (id == "s_speed" && keys.OnTrack(kCameraTrack)) {
            if (editorUi.dragStart)
                timeline.speed = editorUi.dragStart->speed;
            const auto [start, end] = KeySpan(kCameraTrack, editorUi.sel.index);
            timeline.SetSpeedBetween(start, end, SpeedAtFraction(value), f.dur);
        } else if (id == "p_value" && keys.OnTrack(kSpeedTrack))
            keys.SelectedValue()->value = SpeedAtFraction(value);
        else if (id == "d_time" && keys.OnTrack(kTimeOfDayTrack))
            keys.SelectedValue()->value = amount;
        else if (id == "v_fogdist")
            timeline.scene.fogDistance = amount;
        else if (CamKey* key = keys.SelectedCamera(); key && id.starts_with("s_")) {
            if (id == "s_zoom")
                key->fov = FovOf(value);
            else if (id == "s_distance")
                key->distance = amount;
            else if (id == "s_height")
                key->height = amount;
            else if (id == "s_turn")
                key->turn = amount;
            else if (id == "s_roll")
                key->roll = amount;
        } else if (TextClip* text = SelectedText(); text && id == "x_size")
            text->size = amount;
        else if (MediaClip* clip = SelectedMedia()) {
            if (id == "c_volume")
                clip->volume = amount;
            else if (id == "c_x")
                clip->x = std::clamp(amount, 0.0f, 1 - clip->width);
            else if (id == "c_y")
                clip->y = std::clamp(amount, 0.0f, 1 - clip->height);
            else if (id == "c_w")
                clip->width = std::clamp(amount, kLeastPart, std::max(kLeastPart, 1 - clip->x));
            else if (id == "c_h")
                clip->height = std::clamp(amount, kLeastPart, std::max(kLeastPart, 1 - clip->y));
        }
        timelineDirty = true;
    }

    void Studio::EditorSettingHit(const EditorFrame& f, const std::string& id) {
        auto& e = editorUi;
        TimelineEditor keys(timeline, e.sel);
        if (id.ends_with(":-") || id.ends_with(":+")) {
            EditorStep(f, id.substr(0, id.size() - 2), id.back() == '+' ? 1 : -1);
            return;
        }
        if (id == "add=shot")
            EditorAddShot(Shot::Fly);
        else if (id == "add=speed")
            EditorAddSpeed(f);
        else if (id == "add=music" || id == "add=picture" || id == "add=video" || id == "g_import")
            EditorImportFile();
        else if (id == "add=text")
            EditorAddText(f);
        else if (id == "add=time") {
            float ticks = kNoon;
            timeline.TimeOfDayAt(f.t, ticks);
            keys.AddTimeOfDay(timeline.timeOfDay.empty() ? 0 : f.t, ticks);
            EditorSelect(kTimeOfDayTrack, e.sel.index);
        } else if (id == "add=marker")
            EditorAddMarker(f.t);
        else if (id.starts_with("media:"))
            EditorSelectMedia(NumberAfter(id, ':'));
        else if (id == "x_text") {
            if (!e.typing)
                EditorBeginTyping(EditorState());
        } else if (id == "s_setview") {
            if (keys.SetPose(camera.x, camera.y, camera.z, camera.yaw, camera.pitch)) {
                if (CamKey& key = *keys.SelectedCamera(); key.shot == Shot::Circle && key.facesPlayer)
                    AimAtPlayer(key);
                EditorSetView(CameraMode::Keyframes);
            }
        } else if (id == "s_goview") {
            if (const CamKey* key = keys.SelectedCamera()) {
                EditorSeek(f, key->tMs, true);
                EditorGoToView(*key);
            }
        } else if (id == "s_delete")
            EditorDeleteSelected();
        else if (id == "p_split" && keys.OnTrack(kSpeedTrack)) {
            const Interp interp = keys.InterpOf(kSpeedTrack, e.sel.index);
            keys.AddSpeed(f.t, timeline.SpeedAt(f.t), interp);
        } else if (id == "d_split") {
            float ticks = kNoon;
            timeline.TimeOfDayAt(f.t, ticks);
            keys.AddTimeOfDay(f.t, ticks);
        } else if (id == "c_split")
            EditorSplitMedia(f);
        else if (MediaClip* clip = SelectedMedia(); clip && id.starts_with("c_")) {
            const auto index = static_cast<size_t>(e.mediaSelection);
            if (id == "c_up" && index + 1 < timeline.media.size()) {
                std::swap(*clip, timeline.media[index + 1]);
                ++e.mediaSelection;
            } else if (id == "c_down" && index > 0) {
                std::swap(*clip, timeline.media[index - 1]);
                --e.mediaSelection;
            } else if (id == "c_duplicate" && timeline.media.size() < 128) {
                MediaClip copy = *clip;
                timeline.media.insert(timeline.media.begin() + e.mediaSelection + 1, std::move(copy));
                ++e.mediaSelection;
            }
        } else if (id == "g_in")
            EditorSetRange(true, f.t, f.dur);
        else if (id == "g_out")
            EditorSetRange(false, f.t, f.dur);
        else if (id == "g_whole")
            replayUi.inMs = replayUi.outMs = -1;
        else if (id == "v_freeze")
            timeline.freezeTimeOfDay = !timeline.freezeTimeOfDay;
        else if (id == "v_hud")
            replayUi.hideHud = !replayUi.hideHud;
        else if (id == "v_players")
            replayUi.showPlayers = !replayUi.showPlayers;
        else if (id == "v_entities")
            replayUi.showEntities = !replayUi.showEntities;
        else if (id == "v_nametags")
            replayUi.showNametags = !replayUi.showNametags;
    }
}
