#include "client/features/mods/ModActorsState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/hand/HandRenderer.hpp"
#include "client/systems/hud/HudState.hpp"
#include "client/systems/resources/ServerBlocks.hpp"
#include "client/systems/sprites/ItemData.hpp"

#include <algorithm>
#include <ranges>

namespace perlin {
    namespace {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;

        constexpr float kWidestOutline = 16.0f, kLargestScale = 64.0f;
        constexpr size_t kMostPieces = 4096;

        void SplitColour(uint32_t argb, float (&out)[4]) {
            constexpr int kShift[] = {16, 8, 0, 24};
            for (size_t i = 0; i < 4; ++i)
                out[i] = static_cast<float>((argb >> kShift[i]) & 0xFF) / 255.0f;
        }

        // The local player is zero, whichever way a plugin names it.
        uint64_t KeyOf(const GameSession& live, uint64_t actor) {
            return actor == live.Movement().RuntimeId() ? 0 : actor;
        }

        bool Exists(const GameSession& live, uint64_t actor) {
            entity::Entity found;
            return actor == 0 || live.Entities().Find(actor, found);
        }

        bool IsPlayer(const GameSession& live, uint64_t actor) {
            entity::Entity found;
            return actor == 0 || (live.Entities().Find(actor, found) && found.isPlayer);
        }

        bool HasTexture(const mods::ModManager& manager, const std::string& plugin, uint32_t id) {
            return std::ranges::any_of(manager.GfxTextures(), [&](const mods::GfxTexture& texture) {
                return texture.id == id && texture.plugin == plugin;
            });
        }

        // Third person: the arm that holds the item, and the other one with a bow. In degrees.
        std::vector<entity::EntityRenderer::FrameIn::ModBone>
        ArmsOf(HandSettings::HeldPose::Kind kind, const entity::Entity& actor, bool left, float turn) {
            using Kind = HandSettings::HeldPose::Kind;
            const float side = left ? -1.0f : 1.0f;
            const char* const arm = left ? "leftarm" : "rightarm";
            const char* const other = left ? "rightarm" : "leftarm";
            const auto bone = [](const char* name, glm::vec3 rotation) {
                entity::EntityRenderer::FrameIn::ModBone out;
                out.bone = name;
                out.replace = true;
                out.rotation = rotation;
                return out;
            };
            switch (kind) {
            case Kind::SwordBlock:
                return {bone(arm, {-54.0f, -30.0f * side, 0.0f})};
            case Kind::Eat:
                return {bone(arm, {-80.0f + actor.pitch * 0.5f, -30.0f * side, 0.0f})};
            case Kind::Bow:
                return {bone(arm, {-90.0f + actor.pitch, turn - 6.0f * side, 0.0f}),
                        bone(other, {-90.0f + actor.pitch, turn + 29.0f * side, 0.0f})};
            case Kind::None:
                return {bone(arm, {-18.0f, 0.0f, 0.0f})};
            case Kind::Default:
                break;
            }
            return {};
        }

        bool GoodScale(float scale) {
            return mods::Finite(scale) && scale > 0 && scale <= kLargestScale;
        }
    }

    void ModHost::ModActorsState::RegisterLooks(ModHost& host) {
        auto& scope = host.scope;

        scope.Register(Op::ActorArmorSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ActorArmorSetRequest>();
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || (in.hidden & ~mods::kAllEquipment) ||
                !mods::Finite(in.alpha) || in.alpha < 0 || in.alpha > 1)
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            const uint64_t actor = KeyOf(*host.modLive, in.actor);
            if (!Exists(*host.modLive, actor))
                return Status::NotFound;
            std::lock_guard lock(mutex);
            // Nothing hidden and nothing faded is how a plugin takes it back.
            if (in.hidden == 0 && in.alpha == 1.0f)
                armor.Erase(ctx.plugin, actor);
            else
                armor.Set(ctx.plugin, actor, {in.hidden, in.alpha}, *until);
            return Status::Ok;
        });

        scope.Register(Op::ActorCapeSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ActorCapeSetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            const uint64_t actor = KeyOf(*host.modLive, in.actor);
            if (in.texture == 0) {
                std::lock_guard lock(mutex);
                capes.Erase(ctx.plugin, actor);
                return Status::Ok;
            }
            if (!IsPlayer(*host.modLive, actor) || !HasTexture(host.deps.manager, ctx.plugin, in.texture))
                return Status::NotFound;
            std::lock_guard lock(mutex);
            capes.Set(ctx.plugin, actor, {ctx.plugin, in.texture, in.elytra}, TimePoint::max());
            return Status::Ok;
        });

        scope.Register(Op::ActorMaterialSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::ActorMaterialSetRequest>().material;
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || in.type.size() > 256 ||
                !mods::Finite(in.overlayAmount, in.outlineWidth, in.alpha) || in.overlayAmount < 0 ||
                in.overlayAmount > 1 || in.alpha < 0 || in.alpha > 1 || in.outlineWidth < 0 ||
                in.outlineWidth > kWidestOutline)
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            const Target target = in.type.empty() ? Target{KeyOf(*host.modLive, in.actor), {}}
                                                  : Target{0, mods::FullName(in.type)};
            if ((in.type.empty() && !Exists(*host.modLive, target.first)) ||
                (in.texture && !HasTexture(host.deps.manager, ctx.plugin, in.texture)))
                return Status::NotFound;
            std::lock_guard lock(mutex);
            materials.Set(ctx.plugin, target, std::move(in), *until);
            return Status::Ok;
        });

        scope.Register(Op::ActorMaterialClear, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ActorMaterialClearRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            const Target target = in.type.empty() ? Target{KeyOf(*host.modLive, in.actor), {}}
                                                  : Target{0, mods::FullName(in.type)};
            std::lock_guard lock(mutex);
            return materials.Erase(ctx.plugin, target) ? Status::Ok : Status::NotFound;
        });

        scope.Register(Op::NameTagSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::NameTagSetRequest>().style;
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || in.text.size() > 4096 || !GoodScale(in.scale) ||
                !mods::Finite(in.dy) || std::abs(in.dy) > 64)
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            const uint64_t actor = KeyOf(*host.modLive, in.actor);
            if (!Exists(*host.modLive, actor))
                return Status::NotFound;
            const bool plain = in.text.empty() && !in.hidden && !in.self && in.scale == 1 &&
                               !in.customBackground && in.dy == 0;
            std::lock_guard lock(mutex);
            if (plain)
                names.Erase(ctx.plugin, actor);
            else
                names.Set(ctx.plugin, actor, std::move(in), *until);
            return Status::Ok;
        });
    }

    void ModHost::ModActorsState::RegisterPieces(ModHost& host) {
        auto& scope = host.scope;

        scope.Register(Op::ClientHologramSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto h = r.read<abi::ClientHologramSetRequest>().hologram;
            if (!r.Ok() || r.Remaining() || h.id.empty() || h.id.size() > 128 || h.text.size() > 4096 ||
                !mods::Finite(h.x, h.y, h.z, h.maxDistance) || !GoodScale(h.scale) || h.maxDistance < 0)
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            if (!holograms.Has(ctx.plugin, h.id) && holograms.Count(ctx.plugin) >= kMostPieces)
                return Status::Failed;
            const auto id = h.id;
            holograms.Set(ctx.plugin, id, std::move(h), std::chrono::steady_clock::time_point::max());
            return Status::Ok;
        });
        scope.Register(Op::ClientHologramRemove, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto id = r.str();
            if (!r.Ok() || r.Remaining() || id.empty())
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            return holograms.Erase(ctx.plugin, id) ? Status::Ok : Status::NotFound;
        });
        scope.Register(Op::ClientHologramClear, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            if (r.Remaining())
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            holograms.Drop(ctx.plugin);
            return Status::Ok;
        });

        scope.Register(Op::WorldTextSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::WorldTextSetRequest>().text;
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || in.id.empty() || in.text.size() > 4096 ||
                !mods::Finite(in.x, in.y, in.z, in.yaw, in.pitch, in.maxDistance) || !GoodScale(in.scale) ||
                in.maxDistance < 0)
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            if (in.actor && !Exists(*host.modLive, KeyOf(*host.modLive, in.actor)))
                return Status::NotFound;
            std::lock_guard lock(mutex);
            if (!texts.Has(ctx.plugin, in.id) && texts.Count(ctx.plugin) >= kMostPieces)
                return Status::BadArguments;
            // One id is one piece, whatever it was before.
            items.Erase(ctx.plugin, in.id);
            const std::string id = in.id;
            texts.Set(ctx.plugin, id, std::move(in), *until);
            return Status::Ok;
        });

        scope.Register(Op::WorldItemSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::WorldItemSetRequest>().item;
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || in.id.empty() || in.item.name.empty() ||
                in.item.name.size() > 256 || !mods::Finite(in.x, in.y, in.z, in.yaw, in.pitch, in.roll) ||
                !GoodScale(in.scale) || in.light < -1 || in.light > 15)
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            std::lock_guard lock(mutex);
            if (!items.Has(ctx.plugin, in.id) && items.Count(ctx.plugin) >= kMostPieces)
                return Status::BadArguments;
            texts.Erase(ctx.plugin, in.id);
            const std::string id = in.id;
            items.Set(ctx.plugin, id, std::move(in), *until);
            return Status::Ok;
        });

        scope.Register(Op::WorldPieceClear, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::WorldPieceClearRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            if (in.id.empty()) {
                texts.Drop(ctx.plugin);
                items.Drop(ctx.plugin);
                return Status::Ok;
            }
            const bool text = texts.Erase(ctx.plugin, in.id), item = items.Erase(ctx.plugin, in.id);
            return text || item ? Status::Ok : Status::NotFound;
        });
    }

    void ModHost::ModActorsState::PoseArms(std::span<const entity::Entity> actors, const HandRenderer& hand) {
        posedArms.clear();
        if (usePoses.Empty())
            return;
        for (const entity::Entity& actor : actors) {
            if (!actor.isPlayer)
                continue;
            const bool usesOff = actor.isSelf ? hand.UseOffhandAnim() : false;
            const bool uses = actor.isSelf ? hand.UsePressed() : actor.Has(entity::flag::UsingItem);
            std::vector<FrameIn::ModBone> arms;
            for (const bool off : {true, false}) {
                const auto pose = PoseOf(off ? actor.offHand : actor.mainHand);
                if (!pose.active && !(uses && usesOff == off))
                    continue;
                const float turn = std::remainder(actor.headYaw - actor.yaw, 360.0f);
                const auto bones = ArmsOf(pose.kind, actor, off, turn);
                arms.insert(arms.end(), bones.begin(), bones.end());
            }
            if (!arms.empty())
                posedArms[actor.isSelf ? 0 : actor.runtimeId] = std::move(arms);
        }
    }

    void ModHost::ApplyModActors(std::span<entity::Entity> actors) {
        if (!actorsArea)
            return;
        auto& state = *actorsArea;
        std::lock_guard lock(state.mutex);
        state.PoseArms(actors, deps.handRenderer);
        if (state.armor.Empty() && state.capes.Empty()) {
            state.capedSkins.clear();
            state.capeImages.clear();
            return;
        }
        const uint64_t revision = deps.manager.GfxTextureRevision();
        if (state.capeSerial != state.capes.Serial() || state.capeRevision != revision) {
            state.capeSerial = state.capes.Serial();
            state.capeRevision = revision;
            state.capeImages.clear();
            const auto textures = deps.manager.GfxTextures();
            state.capes.Each([&](const std::string& plugin, uint64_t, const ModActorsState::Cape& cape) {
                const auto found = std::ranges::find_if(textures, [&](const mods::GfxTexture& texture) {
                    return texture.id == cape.texture && texture.plugin == plugin;
                });
                if (found != textures.end() && found->rgba)
                    state.capeImages[found->version * 2 + (cape.elytra ? 1 : 0)] = *found;
            });
            std::erase_if(state.capedSkins, [&](const auto& skin) {
                return !state.capeImages.contains(skin.first.second);
            });
        }
        for (entity::Entity& actor : actors) {
            const uint64_t key = actor.isSelf ? 0 : actor.runtimeId;
            if (const auto* armor = state.armor.Find(key))
                mods::HideEquipment(actor, armor->hidden);
            const auto* cape = actor.isPlayer ? state.capes.Find(key) : nullptr;
            if (!cape)
                continue;
            const auto image = std::ranges::find_if(state.capeImages, [&](const auto& entry) {
                return entry.second.id == cape->texture && entry.second.plugin == cape->plugin &&
                       (entry.first & 1) == (cape->elytra ? 1u : 0u);
            });
            if (image == state.capeImages.end())
                continue;
            auto& caped = state.capedSkins[{actor.skin ? actor.skin->serial : 0, image->first}];
            if (!caped) {
                auto skin = actor.skin ? std::make_shared<entity::SkinData>(*actor.skin)
                                       : std::make_shared<entity::SkinData>();
                skin->serial = entity::NextSkinSerial();
                skin->capeWidth = image->second.width;
                skin->capeHeight = image->second.height;
                skin->capeRgba = *image->second.rgba;
                skin->plainElytra = !cape->elytra;
                caped = std::move(skin);
            }
            actor.skin = caped;
        }
    }

    HandSettings::HeldPose ModHost::ModActorsState::PoseOf(const std::string& item) const {
        if (item.empty() || usePoses.Empty())
            return {};
        // The name of an item says more than a tag.
        if (const auto* own = usePoses.Find(item))
            return *own;
        HandSettings::HeldPose out;
        usePoses.Each([&](const std::string&, const std::string& key, const HandSettings::HeldPose&) {
            if (!key.starts_with('#'))
                return;
            const bool food = (key == "#food" || key == "#foods") && ui::IsFood(item);
            if (food || mods::NamedByTag(item, key) ||
                ServerBlocks::Instance().ItemHasTag(item, key.substr(1)))
                out = *usePoses.Find(key);
        });
        return out;
    }

    void ModHost::ModActorsState::RegisterHands(ModHost& host) {
        auto& scope = host.scope;

        scope.Register(Op::HandAxesSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::HandAxesSetRequest>();
            const auto& axes = in.axes;
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            constexpr float kMost = 10.0f;
            const auto size = [](float value) {
                return mods::Finite(value) && value > 0 && value <= kMost;
            };
            const auto strength = [](float value) {
                return mods::Finite(value) && value >= 0 && value <= kMost;
            };
            if (!r.Ok() || r.Remaining() || !until || !size(axes.scaleX) || !size(axes.scaleY) ||
                !size(axes.scaleZ) || !size(axes.offX) || !size(axes.offY) || !size(axes.offZ) ||
                !size(axes.swingSpeed) || !strength(axes.swingAngle) || !strength(axes.bob) ||
                !strength(axes.sway))
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            handAxes.Set(ctx.plugin, 0, axes, *until);
            return Status::Ok;
        });

        scope.Register(Op::HandUsePoseSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::HandUsePoseSetRequest>();
            constexpr size_t kMostPoses = 1024;
            const std::string bare = in.item.starts_with('#') ? in.item.substr(1) : in.item;
            if (!r.Ok() || r.Remaining() || bare.empty() || in.item.size() > 256 ||
                in.pose > abi::HandUsePose::None)
                return Status::BadArguments;
            const std::string key = in.item.starts_with('#') ? in.item : mods::FullName(in.item);
            std::lock_guard lock(mutex);
            if (in.pose == abi::HandUsePose::Default) {
                usePoses.Erase(ctx.plugin, key);
                return Status::Ok;
            }
            if (!usePoses.Has(ctx.plugin, key) && usePoses.Count(ctx.plugin) >= kMostPoses)
                return Status::BadArguments;
            usePoses.Set(ctx.plugin, key, {static_cast<HandSettings::HeldPose::Kind>(in.pose), in.active},
                         TimePoint::max());
            return Status::Ok;
        });
    }

    void ModHost::TuneModHand(HandSettings& hand) {
        if (!actorsArea)
            return;
        auto& state = *actorsArea;
        std::lock_guard lock(state.mutex);
        if (const auto* axes = state.handAxes.Find(0)) {
            hand.mainAxes = {axes->scaleX, axes->scaleY, axes->scaleZ};
            hand.offAxes = {axes->offX, axes->offY, axes->offZ};
            hand.swingSpeed *= axes->swingSpeed;
            hand.swingAngle = axes->swingAngle;
            hand.equipAnimation = hand.equipAnimation && axes->equip;
            hand.handBob = axes->bob;
            hand.swayStrength = axes->sway;
        }
        if (!state.usePoses.Empty()) {
            const auto& equipped = deps.player.Equipped();
            hand.mainPose = state.PoseOf(equipped.held().name);
            hand.offPose = state.PoseOf(equipped.offhand.name);
        }
    }

    void ModHost::PrepareModActors(entity::EntityRenderer::FrameIn& in) {
        if (!actorsArea)
            return;
        using FrameIn = entity::EntityRenderer::FrameIn;
        auto& state = *actorsArea;
        std::lock_guard lock(state.mutex);
        state.ShowBlocks(*this, in);
        state.looks.clear();
        state.tags.clear();
        state.frameTexts.clear();
        state.frameItems.clear();
        state.materials.Each([&](const std::string&, const ModActorsState::Target& target, const auto&) {
            state.looks.try_emplace(target);
        });
        for (auto& [target, look] : state.looks) {
            const auto set = state.materials.FindEntry(target);
            const abi::ActorMaterial& material = set->value;
            SplitColour(material.overlay, look.overlay);
            look.overlay[3] = material.overlayAmount;
            look.alpha = material.alpha;
            look.fullbright = material.fullbright;
            look.wireframe = material.wireframe;
            if (material.outline) {
                look.outlineWidth = material.outlineWidth * in.lineWidthPx;
                look.outlineColour = mods::RendererColour(material.outlineColor);
                look.outlineThroughWalls = material.throughWalls;
            }
            if (material.texture) {
                const auto texture =
                    modGfxTextures.find(set->plugin + "/" + std::to_string(material.texture));
                look.texture = texture != modGfxTextures.end() ? texture->second.gpu : 0;
            }
        }
        // Faded armor alone also needs a look.
        if (!state.looks.empty() || !state.armor.Empty())
            in.modLook = [&state](const entity::Entity& actor) -> std::optional<FrameIn::ModLook> {
                const uint64_t key = actor.isSelf ? 0 : actor.runtimeId;
                auto found = state.looks.find({key, {}});
                if (found == state.looks.end())
                    found = state.looks.find({0, actor.type});
                std::optional<FrameIn::ModLook> look;
                if (found != state.looks.end())
                    look = found->second;
                std::lock_guard lock(state.mutex);
                if (const auto* armor = state.armor.Find(key); armor && armor->alpha < 1.0f) {
                    if (!look)
                        look.emplace();
                    look->armorAlpha = armor->alpha;
                }
                return look;
            };

        state.names.Each([&](const std::string&, uint64_t actor, const auto&) {
            state.tags.try_emplace(actor);
        });
        for (auto& [actor, tag] : state.tags) {
            const abi::NameTagStyle& style = *state.names.Find(actor);
            tag = {style.hidden, style.self, style.text, style.scale, style.dy, {}};
            if (style.customBackground)
                tag.background = mods::RendererColour(style.background);
        }
        if (!state.tags.empty())
            in.modTag = [&state](const entity::Entity& actor) -> const FrameIn::ModTag* {
                const auto found = state.tags.find(actor.isSelf ? 0 : actor.runtimeId);
                return found == state.tags.end() ? nullptr : &found->second;
            };

        if (!state.posedArms.empty()) {
            std::lock_guard bones(modRev2.mutex);
            for (const auto& [actor, arms] : state.posedArms) {
                auto& out = modRev2.frameBones[actor];
                out.insert(out.begin(), arms.begin(), arms.end());
            }
            in.modBones = &modRev2.frameBones;
        }

        const uint64_t self = modLive ? modLive->Movement().RuntimeId() : 0;
        state.texts.Each([&](const std::string&, const std::string&, const abi::WorldText& text) {
            if (text.text.empty())
                return;
            FrameIn::ModText out;
            out.label.text = text.text;
            out.label.at = {text.x, text.y, text.z};
            out.label.scale = text.scale;
            out.label.colour = mods::RendererColour(text.color);
            out.label.background = mods::RendererColour(text.background);
            if (!text.billboard)
                out.label.orientation = mods::Facing(text.yaw, text.pitch);
            out.label.depthTest = !text.throughWalls;
            if (text.actor)
                out.actor = text.actor == self ? 0 : text.actor;
            out.maxDistance = text.maxDistance;
            state.frameTexts.push_back(std::move(out));
        });
        state.holograms.Each([&](const std::string&, const std::string&, const abi::WorldHologram& h) {
            if (h.text.empty())
                return;
            auto& out = state.frameTexts.emplace_back();
            out.label.text = h.text;
            out.label.at = {h.x, h.y, h.z};
            out.label.scale = h.scale;
            out.label.colour = mods::RendererColour(h.color);
            out.label.background = mods::RendererColour(h.backgroundColor);
            out.label.shadow = h.shadow;
            if (!h.billboard)
                out.label.orientation = mods::Facing(0, 0);
            out.maxDistance = h.maxDistance;
        });
        if (!state.frameTexts.empty())
            in.modTexts = &state.frameTexts;

        state.items.Each([&](const std::string&, const std::string&, const abi::WorldItem& piece) {
            FrameIn::ModItem out;
            out.item.name = mods::FullName(piece.item.name);
            out.item.count = 1;
            out.item.aux = piece.item.aux;
            out.at = {piece.x, piece.y, piece.z};
            out.pose = mods::Facing(piece.yaw, piece.pitch, piece.roll) * piece.scale;
            out.light = piece.light;
            state.frameItems.push_back(std::move(out));
        });
        if (!state.frameItems.empty())
            in.modItems = &state.frameItems;
    }
}
