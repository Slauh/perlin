#include "client/features/mods/ModVisualState.hpp"

#include "client/systems/sprites/UiAssets.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <tuple>

namespace perlin {
    using abi::Op;
    using abi::Status;
    using mods::CallContext;

    namespace {
        constexpr size_t kMostNames = 4096;
        constexpr size_t kMostEffects = 8192;

        bool Within(float value, float low, float high) {
            return std::isfinite(value) && value >= low && value <= high;
        }

        // The first plugin by name decides.
        template <class T> std::optional<T> First(const mods::cull::Leases<T>& lists) {
            std::optional<T> first;
            lists.Each([&](const std::string&, const T& value) {
                if (!first)
                    first = value;
            });
            return first;
        }
    }

    void ModHost::ModVisualState::Merge() {
        now = {};
        switches.Each([&](const std::string&, const abi::RenderSwitches& one) {
            mods::MergeSwitches(now.show, one);
        });
        limits.Each([&](const std::string&, const abi::RenderLimits& one) {
            mods::MergeLimits(now.limits, one);
        });
        now.particles = mods::MergeParticles(particles);
        actors.Each([&](const std::string&, const abi::ActorFilterSetRequest& one) {
            for (const auto& type : one.hiddenTypes)
                now.hiddenTypes.insert(mods::FullName(type));
            now.hiddenActors.insert(one.hiddenActors.begin(), one.hiddenActors.end());
        });
        dust.Each([&](const std::string&, const abi::AmbientDust& one) {
            for (const auto member :
                 {&abi::AmbientDust::ash, &abi::AmbientDust::whiteAsh, &abi::AmbientDust::crimsonSpores,
                  &abi::AmbientDust::warpedSpores, &abi::AmbientDust::blossom})
                now.dust.*member = std::max(now.dust.*member, one.*member);
        });
        now.lightmap = First(lightmaps).value_or(std::vector<uint8_t>{});
        now.itemPhysics = First(itemPhysics);
        now.hurtFlash = First(hurtFlash);
        now.glint = First(glint);
        sky.Each([&](const std::string&, const abi::SkyStyle& one) {
            if (!now.sky)
                now.sky.emplace();
            mods::MergeSky(*now.sky, one);
        });
        fogDensity.Each([&](const std::string&, const abi::FogDensitySetRequest& one) {
            now.fogFactor *= one.factor;
            if (one.height != 0)
                now.fogHeight = std::max(now.fogHeight.value_or(one.height), one.height);
        });
        now.grade = First(grade);
        now.water = First(water);
        now.lava = First(lava);
        auto& look = now.terrain;
        if (now.water) {
            look.waterOpacity = now.water->opacity;
            if (now.water->customColor)
                look.colors.water = mods::Rgb(now.water->color);
        }
        if (now.lava) {
            look.lavaOpacity = now.lava->opacity;
            if (now.lava->customColor)
                look.lava = mods::Rgb(now.lava->color);
        }
        if (const auto style = First(foliage)) {
            if (style->customGrass)
                look.colors.grass = mods::Rgb(style->grass);
            if (style->customFoliage)
                look.colors.foliage = mods::Rgb(style->foliage);
            look.colors.snow = style->snow;
            now.foliageSway = style->sway;
        }
        tints.Each([&](const std::string&, const mods::BlockTints& one) {
            mods::AddTints(look, one);
        });
    }

    void ModHost::ModVisualState::Drop(const std::string& plugin) {
        std::lock_guard lock(mutex);
        EachList([&](auto& list) {
            changed = list.Drop(plugin) || changed;
        });
    }

    void ModHost::ModVisualState::Owners(std::set<std::string>& owners) {
        std::lock_guard lock(mutex);
        EachList([&](auto& list) {
            list.Each([&](const std::string& plugin, const auto&) {
                owners.insert(plugin);
            });
        });
    }

    void ModHost::ModVisualState::UpdateGlintTexture(RenderContext* renderer) {
        const std::string wanted = now.glint ? now.glint->texture : std::string{};
        if (renderer == glintTexture.owner && wanted == glintTexture.path)
            return;
        // The textures of an earlier renderer went with it.
        if (glintTexture.handle && renderer == glintTexture.owner)
            renderer->UiDestroyTexture(glintTexture.handle);
        glintTexture = {wanted, 0, renderer};
        Texture image;
        if (renderer && !wanted.empty() && ui::UiAssets::Instance().Image(wanted, image) &&
            !image.pixels.empty())
            glintTexture.handle =
                renderer->UiCreateTexture(image.width, image.height, image.pixels.data(), true, true);
    }

    void ModHost::ModVisualState::Pump(ModHost& host, GameSession* live) {
        const auto time = std::chrono::steady_clock::now();
        const double seconds = std::min(std::chrono::duration<double>(time - pumped).count(), 1.0);
        pumped = time;
        bool newTerrain = false;
        {
            std::lock_guard lock(mutex);
            if (live != world) {
                world = live;
                // The ids mean nothing in the next world.
                std::vector<std::pair<std::string, abi::ActorFilterSetRequest>> kept;
                actors.Each([&](const std::string& plugin, const abi::ActorFilterSetRequest& one) {
                    kept.emplace_back(plugin, abi::ActorFilterSetRequest{one.hiddenTypes, {}});
                });
                for (auto& [plugin, filter] : kept)
                    actors.Set(plugin, std::move(filter), mods::cull::TimePoint::max());
                changed = true;
            }
            const auto end = mods::OverrideNow();
            EachList([&](auto& list) {
                changed = list.Expire(end) || changed;
            });
            if (changed) {
                Merge();
                newTerrain = !(now.terrain == terrain);
                if (newTerrain)
                    terrain = now.terrain;
            }
            changed = false;
            if (!host.modLevel)
                fog.reset();
        }
        if (newTerrain) {
            std::lock_guard lock(host.modRev2.mutex);
            host.RebuildBlockRemap();
        }
        if (now.sky && now.sky->fields.has(abi::SkyField::CloudSpeed))
            cloudShift += seconds * 20.0 * (static_cast<double>(now.sky->cloudSpeed) - 1.0);
        else
            cloudShift = 0;
        UpdateGlintTexture(host.deps.renderer.get());
    }

    int ModHost::ModVisualState::Times(ModHost& host, const abi::EventActorEffect& effect,
                                       bool keepsRunning) {
        if (host.deps.manager.Wants(abi::Event::ActorEffectStart) &&
            host.deps.manager.Dispatch<abi::Event::ActorEffectStart>(effect))
            return 0;
        if (!now.particles.Any())
            return 1;
        const float amount = now.particles.For(effect.name);
        // The particle system thins out what an emitter sends over time.
        if (keepsRunning)
            return amount > 0 ? 1 : 0;
        return effects.Take(effect.name, amount);
    }

    void ModHost::ModVisualState::Register(ModHost& host) {
        auto& scope = host.scope;
        // Stores a value for the plugin that called.
        const auto keep = [this](auto ModVisualState::* list, CallContext& ctx, auto value, int32_t ticks,
                                 bool ends = false) {
            std::lock_guard lock(mutex);
            if (ends)
                (this->*list).Drop(ctx.plugin);
            else
                (this->*list).Set(ctx.plugin, std::move(value), ModCullState::Until(ticks));
            changed = true;
            return Status::Ok;
        };
        scope.Register(Op::RenderSwitchesSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::RenderSwitchesSetRequest>();
            return r.Ok() ? keep(&ModVisualState::switches, ctx, in.switches, 0) : Status::BadArguments;
        });
        scope.Register(Op::RenderLimitsSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::RenderLimitsSetRequest>();
            return r.Ok() && mods::ValidLimits(in.limits) ? keep(&ModVisualState::limits, ctx, in.limits, 0)
                                                          : Status::BadArguments;
        });
        scope.Register(Op::ParticleFilterSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ParticleFilterSetRequest>();
            if (!r.Ok() || in.hidden.size() + in.multipliers.size() > kMostNames)
                return Status::BadArguments;
            auto filter = mods::ReadParticleFilter(in);
            if (!filter)
                return Status::BadArguments;
            const bool ends = filter->amounts.empty() && !filter->rest;
            return keep(&ModVisualState::particles, ctx, std::move(*filter), 0, ends);
        });
        scope.Register(Op::ActorFilterSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::ActorFilterSetRequest>();
            if (!r.Ok() || in.hiddenTypes.size() > kMostNames || in.hiddenActors.size() > kMostNames ||
                std::ranges::contains(in.hiddenTypes, std::string{}))
                return Status::BadArguments;
            const bool ends = in.hiddenTypes.empty() && in.hiddenActors.empty();
            return keep(&ModVisualState::actors, ctx, std::move(in), 0, ends);
        });
        scope.Register(Op::AmbientDustSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::AmbientDustSetRequest>();
            if (!r.Ok() || in.ticks < 0)
                return Status::BadArguments;
            const auto& d = in.dust;
            const float parts[] = {d.ash, d.whiteAsh, d.crimsonSpores, d.warpedSpores, d.blossom};
            if (!std::ranges::all_of(parts, [](float part) {
                    return Within(part, 0, 10);
                }))
                return Status::BadArguments;
            const bool ends = std::ranges::all_of(parts, [](float part) {
                return part == 0;
            });
            return keep(&ModVisualState::dust, ctx, d, in.ticks, ends);
        });
        scope.Register(Op::LightmapSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::LightmapSetRequest>();
            if (!r.Ok() || in.ticks < 0 || !mods::ValidLightmap({in.rgba.begin(), in.rgba.end()}))
                return Status::BadArguments;
            return keep(&ModVisualState::lightmaps, ctx, std::vector<uint8_t>(in.rgba.begin(), in.rgba.end()),
                        in.ticks, in.rgba.empty());
        });
        scope.Register(Op::ItemPhysicsTune, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ItemPhysicsTuneRequest>();
            if (!r.Ok() || in.ticks < 0 || !Within(in.speed, 0, 20) || !Within(in.scale, 0.01f, 16) ||
                !Within(in.bounce, 0, 4))
                return Status::BadArguments;
            return keep(&ModVisualState::itemPhysics, ctx, in, in.ticks,
                        in.speed == 1 && in.scale == 1 && in.bounce == 0);
        });
        scope.Register(Op::HurtFlashTune, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::HurtFlashTuneRequest>();
            if (!r.Ok() || in.durationMs > 10000 || !Within(in.shake, 0, 10))
                return Status::BadArguments;
            return keep(&ModVisualState::hurtFlash, ctx, in, 0, in.durationMs == 0);
        });
        scope.Register(Op::GlintStyleSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::GlintStyleSetRequest>();
            if (!r.Ok() || in.ticks < 0 || !Within(in.style.speed, 0, 100) ||
                !Within(in.style.scale, 0.01f, 100) || !Within(in.style.strength, 0, 10) ||
                in.style.texture.size() > 512)
                return Status::BadArguments;
            Texture image;
            if (!in.style.texture.empty() && !ui::UiAssets::Instance().Image(in.style.texture, image))
                return Status::NotFound;
            return keep(&ModVisualState::glint, ctx, in.style, in.ticks);
        });
        scope.Register(Op::SkyStyleSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::SkyStyleSetRequest>();
            if (!r.Ok() || in.ticks < 0 || !mods::ValidSky(in.style))
                return Status::BadArguments;
            return keep(&ModVisualState::sky, ctx, in.style, in.ticks, in.style.fields.empty());
        });
        scope.Register(Op::FogDensitySet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::FogDensitySetRequest>();
            if (!r.Ok() || in.ticks < 0 || !Within(in.factor, 0, 1000) || !Within(in.height, -4096, 4096))
                return Status::BadArguments;
            return keep(&ModVisualState::fogDensity, ctx, in, in.ticks, in.factor == 1 && in.height == 0);
        });
        scope.Register(Op::ColorGradeSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ColorGradeSetRequest>();
            if (!r.Ok() || in.ticks < 0 || !mods::ValidGrade(in.grade))
                return Status::BadArguments;
            return keep(&ModVisualState::grade, ctx, in.grade, in.ticks);
        });
        scope.Register(Op::LiquidStyleSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::LiquidStyleSetRequest>();
            if (!r.Ok() || in.ticks < 0 || !mods::ValidLiquid(in.style))
                return Status::BadArguments;
            const auto& s = in.style;
            const bool ends = !s.customColor && !s.customFog && !s.clear && s.opacity == 1 &&
                              s.fogStart < 0 && s.fogEnd < 0;
            return keep(in.lava ? &ModVisualState::lava : &ModVisualState::water, ctx, s, in.ticks, ends);
        });
        scope.Register(Op::FoliageStyleSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::FoliageStyleSetRequest>();
            if (!r.Ok() || in.ticks < 0 || !Within(in.style.snow, 0, 1) || !Within(in.style.sway, 0, 10))
                return Status::BadArguments;
            const auto& s = in.style;
            return keep(&ModVisualState::foliage, ctx, s, in.ticks,
                        !s.customGrass && !s.customFoliage && s.snow == 0 && s.sway == 1);
        });
        scope.Register(Op::BlockTintSet, [keep](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::BlockTintSetRequest>();
            if (!r.Ok() || in.tints.size() > 1024)
                return Status::BadArguments;
            mods::BlockTints tints(in.tints.begin(), in.tints.end());
            if (std::ranges::any_of(tints, [](const auto& tint) {
                    return tint.first.empty();
                }))
                return Status::BadArguments;
            const bool ends = tints.empty();
            return keep(&ModVisualState::tints, ctx, std::move(tints), 0, ends);
        });
        scope.Register(Op::FogStateGet, [this](CallContext&, abi::Reader&, abi::Writer& w) {
            std::lock_guard lock(mutex);
            if (!fog)
                return Status::Unavailable;
            w.write(*fog);
            return Status::Ok;
        });
    }

    const mods::Visuals& ModHost::ModVisuals() const {
        return visualArea->now;
    }

    void ModHost::StyleModFog(FogState& fog, int medium) {
        auto& state = *visualArea;
        {
            std::lock_guard lock(state.mutex);
            // The nearer of the two fogs is the one that is seen.
            const bool closed = fog.environmentalEnd <= fog.renderDistanceEnd;
            const float start = closed ? fog.environmentalStart : fog.renderDistanceStart;
            const float end = closed ? fog.environmentalEnd : fog.renderDistanceEnd;
            state.fog = {medium, mods::ToArgb(fog.color), start, end, end > 0 ? 1.0f / end : 0.0f};
        }
        const auto& look = state.now;
        if (look.sky && medium == 0 && look.sky->fields.has(abi::SkyField::Horizon))
            mods::CopyRgb(look.sky->horizon, &fog.color.x);
        if (const auto& liquid = medium == 1 ? look.water : look.lava; liquid && (medium == 1 || medium == 2))
            mods::StyleLiquidFog(*liquid, fog);
        mods::ScaleFog(fog, look.fogFactor);
    }

    bool ModHost::StylesModTerrain() {
        std::lock_guard lock(visualArea->mutex);
        return !(visualArea->terrain == mods::TerrainLook{});
    }

    void ModHost::StyleModTerrain(BlockRemapTable& table, const std::vector<std::string>& names) {
        std::lock_guard lock(visualArea->mutex);
        mods::ApplyTerrain(visualArea->terrain, names, table);
    }

    void ModHost::StyleModFrame(FrameParams& params) {
        const auto& state = *visualArea;
        const auto& look = state.now;
        if (look.sky) {
            mods::StyleSky(*look.sky, params.sky);
            mods::StyleClouds(*look.sky, params.cloud, state.cloudShift);
        }
        if (!look.show.sky) {
            params.sky.enabled = params.sky.endSky = false;
            params.sky.customCount = 0;
        }
        // The packets of this frame are read and the HUD has not looked at them yet.
        if (modLive && !look.show.totemEffect)
            if (auto& animation = modLive->World().screenAnimation;
                animation.effect == session::ScreenAnimation::kTotem)
                animation = {};
        params.cloud.enabled = params.cloud.enabled && look.show.clouds;
        params.shadowEntities = params.shadowEntities && look.show.entityShadows;
        const bool clear = (params.cameraMedium == 1 && look.water && look.water->clear) ||
                           (params.cameraMedium == 2 && look.lava && look.lava->clear);
        if (!look.show.liquidOverlay || clear)
            params.cameraMedium = 0;
        // Only the shader pack of the client moves plants.
        constexpr size_t kWavingFoliage = 11;
        params.packSettings[kWavingFoliage] *= look.foliageSway;
        if (!look.show.portalOverlay)
            params.portalOverlay = 0;
        else if (look.limits.overlayAlpha >= 0)
            params.portalOverlay *= std::min(look.limits.overlayAlpha, 1.0f);
        if (!look.lightmap.empty() && !params.fullbright)
            std::ranges::copy(look.lightmap, params.lightmap);
        if (look.glint) {
            const auto& glint = *look.glint;
            params.glintSpeed *= glint.speed;
            params.glintScale *= glint.scale;
            params.glintStrength *= glint.strength;
            const auto color = [](uint32_t argb, float* out) {
                if (!argb)
                    return;
                mods::CopyRgb(argb, out);
                const uint32_t alpha = argb >> 24;
                out[3] = alpha ? static_cast<float>(alpha) / 255.0f : 1.0f;
            };
            color(glint.color, params.glintColor);
            color(glint.uiColor, params.glintUiColor);
            color(glint.armorColor, params.glintArmorColor);
            params.glintTexture = state.glintTexture.handle;
        }
        if (!look.show.enchantGlint)
            params.glintStrength = 0;
        // Menus without a world have no picture of a world to change.
        if (!modLevel)
            return;
        if (look.grade)
            mods::StyleGrade(*look.grade, params);
        if (look.fogHeight) {
            params.groundFog = true;
            params.groundFogTop = *look.fogHeight - params.cameraPosition[1];
        }
    }

    void ModHost::FilterModEffects(std::vector<session::ParticleEvent>& effects) {
        auto& state = *visualArea;
        if (effects.empty() ||
            (!state.now.particles.Any() && !deps.manager.Wants(abi::Event::ActorEffectStart)))
            return;
        std::vector<session::ParticleEvent> kept;
        kept.reserve(effects.size());
        for (auto& e : effects) {
            abi::EventActorEffect event{.name = e.name,
                                        .levelEvent = e.event,
                                        .data = e.data,
                                        .x = e.x,
                                        .y = e.y,
                                        .z = e.z,
                                        .count = 1,
                                        .fromServer = true};
            event.actor = e.criticalTarget.value_or(e.totemTarget.value_or(0));
            if (e.explosion && event.name.empty())
                event.name = "minecraft:explosion";
            if (e.javaBurst) {
                event.count = static_cast<int32_t>(std::min(e.javaBurst->SpawnCount(), 65535u));
                const auto& at = e.javaBurst->position;
                std::tie(event.x, event.y, event.z) = std::tuple(at[0], at[1], at[2]);
            }
            const int times = state.Times(*this, event, e.criticalTarget || e.totemTarget);
            for (int i = 1; i < times && kept.size() < kMostEffects; ++i)
                kept.push_back(e);
            if (times > 0)
                kept.push_back(std::move(e));
        }
        effects = std::move(kept);
    }

    void ModHost::FilterModEffects(std::vector<entity::EntityRenderer::ParticleRequest>& effects) {
        auto& state = *visualArea;
        if (effects.empty() ||
            (!state.now.particles.Any() && !deps.manager.Wants(abi::Event::ActorEffectStart)))
            return;
        std::vector<entity::EntityRenderer::ParticleRequest> kept;
        kept.reserve(effects.size());
        for (auto& e : effects) {
            const abi::EventActorEffect event{.name = e.effect,
                                              .levelEvent = e.levelEvent,
                                              .x = e.at.x,
                                              .y = e.at.y,
                                              .z = e.at.z,
                                              .count = 1};
            const int times = state.Times(*this, event, false);
            for (int i = 1; i < times && kept.size() < kMostEffects; ++i)
                kept.push_back(e);
            if (times > 0)
                kept.push_back(std::move(e));
        }
        effects = std::move(kept);
    }

    void ModHost::SpawnModDust(particle::ParticleSystem& particles, const glm::dvec3& eye) {
        const auto& dust = visualArea->now.dust;
        constexpr float kPerTick = 24.0f;
        constexpr size_t kRoom = 4000;
        static std::mt19937 random{std::random_device{}()};
        struct Look {
            float amount;
            glm::vec3 color;
            glm::dvec3 drift;
            float size;
        };
        const Look looks[] = {{dust.ash, {.22f, .20f, .22f}, {0, -.03, 0}, .35f},
                              {dust.whiteAsh, {.86f, .88f, .92f}, {-.08, -.03, .04}, .35f},
                              {dust.crimsonSpores, {.85f, .16f, .20f}, {0, .01, 0}, .30f},
                              {dust.warpedSpores, {.10f, .55f, .55f}, {0, .03, 0}, .30f},
                              {dust.blossom, {1.0f, .66f, .82f}, {.05, -.05, .02}, .45f}};
        for (const Look& look : looks) {
            if (look.amount <= 0)
                continue;
            const int count = visualArea->effects.Take("dust", look.amount * kPerTick);
            for (int i = 0; i < count && particles.Count() < kRoom; ++i) {
                std::uniform_real_distribution<double> side(-14.0, 14.0), up(-6.0, 10.0);
                const glm::dvec3 at = eye + glm::dvec3(side(random), up(random), side(random));
                particles.Spawn(particle::Kind::Poof, at, look.drift, look.size, look.color);
            }
        }
    }

    uint64_t ModHost::TextureSteps(uint64_t steps) {
        auto& state = *visualArea;
        constexpr float kUsualFps = 20.0f;
        return state.textures.Advance(steps, state.now.limits.textureFps, kUsualFps);
    }
}
