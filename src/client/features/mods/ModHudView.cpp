#include "client/features/mods/ModHudState.hpp"

#include "client/systems/multiplayer/GameSession.hpp"
#include "client/ui/HudOverrides.hpp"
#include "client/ui/HudRenderers.hpp"
#include "client/ui/ServerLayer.hpp"
#include <perlin/host.hpp>

namespace perlin {
    using abi::Op;
    using abi::Status;
    using mods::CallContext;
    using namespace mods::hud_logic;

    namespace {
        constexpr size_t kMaxHudControls = 256, kMaxHudText = 1024, kMaxLocalBars = 8;

        bool ValidName(const std::string& name) {
            return !name.empty() && name.size() <= 64 && !HasControl(name) && !name.contains('\n');
        }

        bool ValidBar(const std::string& bar) {
            return bar == "xp" ||
                   (bar.size() == 6 && bar.starts_with("boss:") && bar[5] >= '0' && bar[5] <= '7');
        }
    }

    void ModHost::ModHudState::SetupView(ModHost& host) {
        auto& scope = host.scope;

        scope.Handle<Op::HudControlsSet>([this](CallContext& ctx, const abi::HudControlsSetRequest& r) {
            if (r.controls.size() > kMaxHudControls)
                return Status::BadArguments;
            for (const abi::HudControl& c : r.controls)
                if (!ValidName(c.control) || !Finite(c.dx, c.dy, c.scale, c.scaleY, c.alpha, c.rotation) ||
                    c.scale < 0 || c.scale > 64 || c.scaleY < 0 || c.scaleY > 64 || std::abs(c.layer) > 10000)
                    return Status::BadArguments;
            std::lock_guard lock(mutex);
            if (r.controls.empty())
                controls.erase(ctx.plugin);
            else
                controls[ctx.plugin] = r.controls;
            viewsChanged = true;
            return Status::Ok;
        });

        scope.Handle<Op::HudControlsGet>(
            [this](CallContext& ctx) -> abi::host::Result<abi::HudControlsGetResponse> {
                std::lock_guard lock(mutex);
                viewsChanged |= recorders.insert(ctx.plugin).second;
                // The list needs one drawn frame after the first call.
                if (!seenReady)
                    return std::unexpected(Status::Unavailable);
                return abi::HudControlsGetResponse{seen};
            });

        scope.Handle<Op::HudTextSet>([this](CallContext& ctx, const abi::HudTextSetRequest& r) {
            if (!ValidName(r.control) || r.text.size() > kMaxHudText || HasControl(r.text) || r.ticks < 0)
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            if (r.text.empty())
                texts[ctx.plugin].erase(r.control);
            else if (texts[ctx.plugin].size() >= kMaxHudControls && !texts[ctx.plugin].contains(r.control))
                return Status::BadArguments;
            else
                texts[ctx.plugin][r.control] = {r.text, LeaseEnd(r.ticks)};
            viewsChanged = true;
            return Status::Ok;
        });

        scope.Handle<Op::HotbarViewSet>([this](CallContext& ctx, const abi::HotbarViewSetRequest& r) {
            const abi::HotbarView& v = r.view;
            if (!Finite(v.selected, v.scroll, v.itemScale, v.bob) || v.selected > 8 ||
                std::abs(v.scroll) > 9 || v.itemScale < 0 || v.itemScale > 8 || std::abs(v.bob) > 1000 ||
                r.ticks < 0)
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            // A scale of zero is what a plugin gets that sets only other fields.
            hotbars[ctx.plugin] = {{v.selected, v.scroll, v.itemScale == 0 ? 1 : v.itemScale, v.bob},
                                   LeaseEnd(r.ticks)};
            viewsChanged = true;
            return Status::Ok;
        });

        scope.Handle<Op::HudBarSet>([this](CallContext& ctx, const abi::HudBarSetRequest& r) {
            if (!ValidBar(r.bar) || !Finite(r.style.value) || r.style.value > 1 || r.ticks < 0)
                return Status::BadArguments;
            const ui::HudBarView view{r.style.value < 0 ? -1 : r.style.value, r.style.color,
                                      r.style.background, r.style.hideText};
            std::lock_guard lock(mutex);
            if (view == ui::HudBarView{})
                bars[ctx.plugin].erase(r.bar);
            else
                bars[ctx.plugin][r.bar] = {view, LeaseEnd(r.ticks)};
            viewsChanged = true;
            return Status::Ok;
        });

        scope.Handle<Op::ScoreboardStyleSet>(
            [this](CallContext& ctx, const abi::ScoreboardStyleSetRequest& r) {
                if (r.maxLines < 0 || r.maxLines > 100)
                    return Status::BadArguments;
                const ui::HudScoreboardView view{r.hideNumbers, r.custom, r.background, r.header, r.maxLines};
                std::lock_guard lock(mutex);
                if (!view.hideNumbers && !view.custom && !view.maxLines)
                    scoreboards.erase(ctx.plugin);
                else
                    scoreboards[ctx.plugin] = view;
                viewsChanged = true;
                return Status::Ok;
            });

        scope.Handle<Op::TabListStyleSet>([this](CallContext& ctx, const abi::TabListStyleSetRequest& r) {
            if (r.header.size() > kMaxHudText || r.footer.size() > kMaxHudText || HasControl(r.header) ||
                HasControl(r.footer) || r.columns < 0 || r.columns > 16)
                return Status::BadArguments;
            const ui::HudTabView view{r.header, r.footer, r.columns, r.faces, r.latencyNumbers};
            std::lock_guard lock(mutex);
            if (view == ui::HudTabView{})
                tabs.erase(ctx.plugin);
            else
                tabs[ctx.plugin] = view;
            viewsChanged = true;
            return Status::Ok;
        });

        scope.Handle<Op::ActionBarSet>([this](CallContext& ctx, const abi::ActionBarSetRequest& r) {
            if (r.text.size() > kMaxHudText || HasControl(r.text) || r.stayMs > 3600000)
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            if (r.text.empty()) {
                if (actionBar.plugin == ctx.plugin)
                    actionBar = {};
                return Status::Ok;
            }
            const auto now = mods::OverrideNow();
            const bool same = actionBar.plugin == ctx.plugin && actionBar.text == r.text;
            const uint32_t entrance = actionBar.entrance + (same ? 0 : 1);
            actionBar = {
                ctx.plugin,   r.text,
                now,          r.stayMs ? now + std::chrono::milliseconds(r.stayMs) : TimePoint::max(),
                r.background, actionBar.serial + 1, entrance};
            return Status::Ok;
        });

        scope.Handle<Op::BossbarAdd>([this](CallContext& ctx, const abi::BossbarAddRequest& r) {
            if (!ValidName(r.id) || r.title.size() > kMaxHudText || HasControl(r.title) ||
                !Finite(r.progress) || r.color < 0 || r.color > 7 || r.notches < 0)
                return Status::BadArguments;
            // The client draws 6, 10, 12 or 20 parts.
            const int overlay = r.notches == 0    ? 0
                                : r.notches == 6  ? 1
                                : r.notches == 10 ? 2
                                : r.notches == 12 ? 3
                                : r.notches == 20 ? 4
                                                  : -1;
            if (overlay < 0)
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            const auto found = std::ranges::find_if(localBars, [&](const LocalBar& bar) {
                return bar.plugin == ctx.plugin && bar.id == r.id;
            });
            const LocalBar bar{ctx.plugin, r.id,   r.title, std::clamp(r.progress, 0.0f, 1.0f),
                               r.color,    overlay};
            if (found != localBars.end())
                *found = bar;
            else if (localBars.size() >= kMaxLocalBars)
                return Status::BadArguments;
            else
                localBars.push_back(bar);
            return Status::Ok;
        });

        scope.Handle<Op::BossbarDrop>([this](CallContext& ctx, const abi::BossbarDropRequest& r) {
            std::lock_guard lock(mutex);
            return std::erase_if(localBars,
                                 [&](const LocalBar& bar) {
                                     return bar.plugin == ctx.plugin && bar.id == r.id;
                                 })
                       ? Status::Ok
                       : Status::NotFound;
        });
    }

    void ModHost::ModHudState::PublishView() {
        const auto now = mods::OverrideNow();
        std::shared_ptr<ui::HudOverrides> next;
        {
            std::lock_guard lock(mutex);
            if (!viewsChanged && now < viewsUntil)
                return;
            viewsChanged = false;
            viewsUntil = TimePoint::max();
            const auto alive = [&](TimePoint until) {
                if (until <= now)
                    return false;
                viewsUntil = std::min(viewsUntil, until);
                return true;
            };
            next = std::make_shared<ui::HudOverrides>();
            for (const auto& [plugin, list] : controls)
                for (const abi::HudControl& c : list)
                    Combine(next->controls[c.control], c);
            for (auto& [plugin, mine] : texts) {
                std::erase_if(mine, [&](const auto& text) {
                    return !alive(text.second.until);
                });
                for (const auto& [name, text] : mine)
                    next->texts[name] = text.value;
            }
            for (auto& [plugin, mine] : bars) {
                std::erase_if(mine, [&](const auto& bar) {
                    return !alive(bar.second.until);
                });
                for (const auto& [name, bar] : mine)
                    next->bars[name] = bar.value;
            }
            std::erase_if(hotbars, [&](const auto& bar) {
                return !alive(bar.second.until);
            });
            for (const auto& [plugin, bar] : hotbars)
                next->hotbar = bar.value;
            for (const auto& [plugin, view] : scoreboards)
                next->scoreboard = view;
            for (const auto& [plugin, view] : tabs)
                next->tab = view;
            next->record = !recorders.empty();
            if (!next->record)
                seenReady = false;
        }
        const ui::HudOverrides* before = ui::CurrentHudOverrides();
        const ui::HudOverrides none;
        const bool same = next->SameScene(before ? *before : none);
        ui::SetHudOverrides(next->Empty() ? nullptr : std::move(next));
        if (!same)
            ui::BumpHudFilter();
    }

    void ModHost::ModHudState::PublishSeen() {
        const ui::HudOverrides* overrides = ui::CurrentHudOverrides();
        if (!overrides || !overrides->record || seenVersion == ui::SeenHudControlsVersion())
            return;
        seenVersion = ui::SeenHudControlsVersion();
        std::vector<abi::HudControlInfo> list;
        const auto add = [&](const ui::HudControlSeen& control) {
            abi::HudControlInfo info;
            info.control = control.control.empty() ? control.renderer : control.control;
            info.element = control.renderer.empty() ? -1 : HudElementOf(control.renderer);
            info.drawn = control.drawn;
            info.x = control.x;
            info.y = control.y;
            info.width = control.width;
            info.height = control.height;
            info.text = control.text;
            // Renderers often stand in a control without a size.
            if (info.element >= 0 && (control.width <= 1 || control.height <= 1))
                if (const auto rect = ui::HudElementRect(control.renderer); rect.valid) {
                    info.x = rect.x;
                    info.y = rect.y;
                    info.width = rect.w;
                    info.height = rect.h;
                }
            list.push_back(std::move(info));
        };
        for (const ui::HudControlSeen& control : ui::SeenHudControls())
            add(control);
        for (const ui::HudControlSeen& control : ui::SeenServerControls())
            add(control);
        if (const auto cursor = ui::HudElementRect("cursor_renderer"); cursor.valid)
            add({"cursor_renderer", "cursor_renderer", {}, true, cursor.x, cursor.y, cursor.w, cursor.h});
        std::lock_guard lock(mutex);
        seen = std::move(list);
        seenReady = true;
    }

    void ModHost::ModHudState::RaiseServerEvents(ModHost& host, GameSession* live) {
        auto& mm = host.deps.manager;
        if (mm.WantsEvent(abi::Event::BossbarChanged)) {
            std::map<int64_t, std::pair<std::string, float>> now;
            if (live)
                for (const auto& bar : live->BossBars())
                    now[bar.id] = {bar.title, bar.progress};
            const auto before = std::exchange(serverBars, now);
            for (const auto& [id, bar] : now)
                if (const auto old = before.find(id); old == before.end() || old->second != bar)
                    mm.Dispatch<abi::Event::BossbarChanged>({id, bar.first, bar.second, false});
            for (const auto& [id, bar] : before)
                if (!now.contains(id))
                    mm.Dispatch<abi::Event::BossbarChanged>({id, bar.first, bar.second, true});
        } else {
            serverBars.clear();
        }
        if (mm.WantsEvent(abi::Event::ScoreboardChanged)) {
            const auto board = live ? live->ScoreboardSnapshot() : nullptr;
            const bool changed =
                board != serverBoard &&
                (!board || !serverBoard || board->visible != serverBoard->visible ||
                 board->title != serverBoard->title || board->objective != serverBoard->objective ||
                 !std::ranges::equal(board->rows, serverBoard->rows, [](const auto& a, const auto& b) {
                     return a.name == b.name && a.score == b.score;
                 }));
            const bool first = !serverBoard && board && !board->visible;
            serverBoard = board;
            if (changed && !first)
                mm.Dispatch<abi::Event::ScoreboardChanged>({board && board->visible ? board->objective : "",
                                                            board && board->visible ? board->title : ""});
        } else {
            serverBoard.reset();
        }
    }

    void ModHost::ModHudState::PumpView(ModHost& host, GameSession* live) {
        PublishView();
        PublishSeen();
        RaiseServerEvents(host, live);
    }

    void ModHost::ModHudState::DropView(const std::string& plugin) {
        std::lock_guard lock(mutex);
        controls.erase(plugin);
        texts.erase(plugin);
        bars.erase(plugin);
        hotbars.erase(plugin);
        scoreboards.erase(plugin);
        tabs.erase(plugin);
        recorders.erase(plugin);
        std::erase_if(localBars, [&](const LocalBar& bar) {
            return bar.plugin == plugin;
        });
        if (actionBar.plugin == plugin)
            actionBar = {};
        viewsChanged = true;
    }

    void ModHost::ModHudState::ApplyHud(ui::HudState& s) {
        s.pluginActionBar = false;
        const ui::HudOverrides* overrides = ui::CurrentHudOverrides();
        if (overrides) {
            if (const ui::HudBarView* xp = overrides->Bar("xp")) {
                if (xp->value >= 0)
                    s.xpProgress = xp->value;
                if (xp->hideText)
                    s.xpLevel = 0;
            }
            for (size_t i = 0; i < s.bossBars.size(); ++i)
                if (const ui::HudBarView* bar = overrides->Bar("boss:" + std::to_string(i))) {
                    if (bar->value >= 0)
                        s.bossBars[i].progress = bar->value;
                    if (bar->hideText)
                        s.bossBars[i].title.clear();
                }
            if (overrides->hotbar && overrides->hotbar->selected >= 0 && !s.hotbarSelection.enabled)
                s.hotbarSelection = {true, overrides->hotbar->selected, 0, 0, 1, 1};
        }
        std::lock_guard lock(mutex);
        if (actionBar.text.empty())
            return;
        const auto now = mods::OverrideNow();
        if (now >= actionBar.until) {
            actionBar = {};
            return;
        }
        const float left = std::chrono::duration<float>(actionBar.until - now).count();
        s.actionBar = actionBar.text;
        s.actionBarAlpha = std::clamp(left * 4.0f, 0.0f, 1.0f);
        s.actionBarSerial = 0x80000000u | actionBar.serial;
        s.actionBarEntrance = 0x80000000u | actionBar.entrance;
        s.actionBarAge = std::chrono::duration<double>(now - actionBar.since).count();
        s.pluginActionBar = actionBar.background;
    }

    void ModHost::TuneModServerLayer(ui::ServerLayerData& layer) {
        if (!hudArea)
            return;
        {
            std::lock_guard lock(hudArea->mutex);
            for (const auto& bar : hudArea->localBars)
                layer.bars.push_back({bar.title, bar.progress, bar.color, bar.overlay, true});
        }
        if (ui::CurrentHudOverrides())
            layer.changes = ui::HudFilterVersion() + 1;
    }
}
