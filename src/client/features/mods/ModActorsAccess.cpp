#include "client/features/mods/ModActorsState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/features/mods/ModViews.hpp"
#include "client/systems/resources/SkinLoader.hpp"
#include "client/systems/sprites/ItemData.hpp"
#include "client/systems/sprites/UiAssets.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace perlin {
    namespace {
        using abi::Op;
        using abi::Status;
        using mods::ActorWatch;
        using mods::CallContext;
        namespace note = mods::note;

        constexpr auto kDiffPeriod = std::chrono::milliseconds(50);
        constexpr auto kPastKeptFor = std::chrono::seconds(30);

        template <class Event> abi::Writer Payload(const Event& event) {
            abi::Writer writer;
            writer.write(event);
            return writer;
        }

        uint64_t RuntimeOf(const GameSession& live, int64_t uniqueId) {
            if (uniqueId == 0)
                return 0;
            if (uniqueId == live.Movement().SelfUid())
                return live.Movement().RuntimeId();
            entity::Entity other;
            return live.Entities().FindUnique(uniqueId, other) ? other.runtimeId : 0;
        }

        std::array<abi::Item, 7> WornBy(const entity::Entity& actor) {
            std::array<abi::Item, 7> out;
            const auto put = [&out](int slot, const std::string& name, int aux, bool enchanted) {
                if (name.empty())
                    return;
                out[slot].name = name;
                out[slot].count = 1;
                out[slot].aux = aux;
                out[slot].enchanted = enchanted;
            };
            for (int slot = mods::kHeadSlot; slot <= mods::kFeetSlot; ++slot)
                put(slot, actor.armor[slot], 0, actor.armorEnchanted[slot]);
            put(mods::kMainHandSlot, actor.mainHand, actor.mainHandAux, false);
            put(mods::kOffHandSlot, actor.offHand, actor.offHandAux, false);
            return out;
        }

        std::array<abi::Item, 7> WornBy(const Equipment& equipment) {
            std::array<abi::Item, 7> out;
            for (int slot = mods::kHeadSlot; slot <= mods::kFeetSlot; ++slot)
                out[slot] = mods::ToItem(equipment.armor[static_cast<size_t>(slot)]);
            out[mods::kMainHandSlot] = mods::ToItem(equipment.held());
            out[mods::kOffHandSlot] = mods::ToItem(equipment.offhand);
            return out;
        }

        std::string KeyOf(const abi::Item& item) {
            return mods::EquipmentKey(item.name, item.aux, item.enchanted, item.customName);
        }

        std::vector<abi::Effect> ToEffects(const std::vector<session::EffectState>& effects) {
            std::vector<abi::Effect> out;
            for (const auto& effect : effects)
                out.push_back({static_cast<abi::EffectId>(effect.id), effect.amplifier, effect.ticks,
                               effect.ambient, effect.particles});
            return out;
        }

        const session::TabPlayer* Listed(const GameSession& live, const std::string& uuid) {
            const auto& players = live.ServerUi().tabPlayers;
            const auto it = std::ranges::find(players, uuid, &session::TabPlayer::uuid);
            return uuid.empty() || it == players.end() ? nullptr : &*it;
        }

        // The local player wears its own skin until the server sends another one.
        entity::SkinData OwnSkin(const GameSession& live) {
            if (const auto sent = live.ServerUi().OwnSkin())
                return *sent;
            LoadedSkin own = live.Connection().skin;
            // Without a skin of its own the player looks like the usual one of the game.
            ApplyDefaultSkin(own, ui::UiAssets::Instance().VanillaRoot());
            entity::SkinData skin;
            skin.skinWidth = own.skinWidth;
            skin.skinHeight = own.skinHeight;
            skin.skinRgba = own.skinRgba;
            skin.capeWidth = own.capeWidth;
            skin.capeHeight = own.capeHeight;
            skin.capeRgba = own.capeRgba;
            skin.slim = own.slimArms;
            skin.geometryName = own.model.name;
            skin.geometryJson = own.model.json;
            return skin;
        }

        abi::SkinDetails DetailsOf(const entity::SkinData& skin) {
            const bool found = skin.skinWidth > 0 && !skin.skinRgba.empty();
            std::string geometry = skin.geometryName;
            if (geometry.empty() && found)
                geometry = skin.slim ? "geometry.humanoid.customSlim" : "geometry.humanoid.custom";
            return {found,
                    skin.slim,
                    skin.capeWidth > 0 && !skin.capeRgba.empty(),
                    skin.persona,
                    skin.skinWidth,
                    skin.skinHeight,
                    std::move(geometry)};
        }

        std::optional<abi::PixelImage> ImageOf(const entity::SkinData& skin, const std::string& part) {
            if (part == "skin")
                return abi::PixelImage{skin.skinWidth, skin.skinHeight, skin.skinRgba};
            if (part == "cape")
                return abi::PixelImage{skin.capeWidth, skin.capeHeight, skin.capeRgba};
            if (part == "face" || part == "face_hat") {
                auto face =
                    mods::SkinFace(skin.skinRgba, skin.skinWidth, skin.skinHeight, part == "face_hat");
                return abi::PixelImage{face.width, face.height, std::move(face.rgba)};
            }
            return std::nullopt;
        }
    }

    void ModHost::ModActorsState::ForgetWorld() {
        {
            std::lock_guard lock(mutex);
            // Runtime ids belong to one connection.
            armor.KeepKeys([](uint64_t actor) {
                return actor == 0;
            });
            capes.KeepKeys([](uint64_t actor) {
                return actor == 0;
            });
            names.KeepKeys([](uint64_t actor) {
                return actor == 0;
            });
            materials.KeepKeys([](const Target& target) {
                return target.first == 0;
            });
        }
        worn.clear();
        ownWorn = {};
        ownEffects.clear();
        listed.clear();
        effects.clear();
        watchesEquipment = watchesPotions = watchesPlayers = false;
        ActorWatch::Get().Forget();
    }

    void ModHost::DropModActors(const std::string& plugin) {
        if (!actorsArea)
            return;
        auto& state = *actorsArea;
        std::lock_guard lock(state.mutex);
        state.armor.Drop(plugin);
        state.capes.Drop(plugin);
        state.names.Drop(plugin);
        state.materials.Drop(plugin);
        state.texts.Drop(plugin);
        state.holograms.Drop(plugin);
        state.items.Drop(plugin);
        state.handAxes.Drop(plugin);
        state.paperDoll.Drop(plugin);
        state.dolls.Drop(plugin);
        state.usePoses.Drop(plugin);
        state.moves.Drop(plugin);
        state.ghosts.Drop(plugin);
        state.highlights.Drop(plugin);
        // The next frame hands the rules that are left to the player: this can run on another thread.
    }

    void ModHost::PumpModActors(GameSession* live) {
        if (!actorsArea)
            return;
        auto& mm = deps.manager;
        auto& state = *actorsArea;
        auto& watch = ActorWatch::Get();
        if (state.session != live) {
            state.session = live;
            state.ForgetWorld();
        }
        {
            std::lock_guard lock(state.mutex);
            const auto now = mods::OverrideNow();
            state.armor.Expire(now);
            state.names.Expire(now);
            state.materials.Expire(now);
            state.texts.Expire(now);
            state.items.Expire(now);
            state.handAxes.Expire(now);
            state.moves.Expire(now);
            state.ShowMoves(deps.player);
            state.paperDoll.Expire(now);
            state.dolls.Expire(now);
        }
        const bool potions = mm.WantsEvent(abi::Event::PotionChanged);
        watch.Want<note::Attack>(mm.WantsEvent(abi::Event::LocalAttack));
        watch.Want<note::Totem>(mm.WantsEvent(abi::Event::TotemUsed));
        watch.Want<note::Potion>(potions || state.keepsEffects);
        watch.Want<note::Block>(mm.WantsEvent(abi::Event::LocalBlockBroken) ||
                                mm.WantsEvent(abi::Event::LocalBlockPlaced));
        watch.Want<note::Correction>(mm.WantsEvent(abi::Event::ServerCorrection));
        watch.Want<note::Knockback>(mm.WantsEvent(abi::Event::KnockbackReceived));
        const bool asksHurt = mm.Wants(abi::Event::ActorHurt);
        if (asksHurt != watch.WatchesHurt())
            watch.AskAboutHurt(asksHurt ? [this](const ActorWatch::Hit& hit) {
                if (!modLive)
                    return false;
                abi::EventActorHurt event;
                const uint64_t self = modLive->Movement().RuntimeId();
                event.actor = hit.actor ? hit.actor : self;
                event.attacker = hit.own ? self : hit.attacker;
                event.own = hit.own || (hit.attacker != 0 && hit.attacker == self);
                event.critical = hit.critical;
                glm::dvec3 at{deps.player.State().x, deps.player.State().y, deps.player.State().z};
                entity::Entity actor;
                if (hit.actor && modLive->Entities().Find(hit.actor, actor))
                    at = actor.pos;
                event.x = at.x;
                event.y = at.y;
                event.z = at.z;
                auto payload = Payload(event);
                return deps.manager.Dispatch(abi::Event::ActorHurt, payload, 20.0);
            } : std::function<bool(const ActorWatch::Hit&)>{});

        const auto now = Clock::now();
        if (watch.RecordsMoves() && now >= state.pastUntil)
            watch.RecordMoves(false);
        if (!live)
            return;
        const uint64_t self = live->Movement().RuntimeId();
        const auto dispatch = [&mm](abi::Event event, const auto& data) {
            auto payload = Payload(data);
            mm.Dispatch(event, payload);
        };
        for (const auto& entry : watch.Take()) {
            if (const auto* attack = std::get_if<note::Attack>(&entry)) {
                dispatch(abi::Event::LocalAttack,
                         abi::EventLocalAttack{attack->actor, attack->at.x, attack->at.y, attack->at.z,
                                               attack->reach, attack->critical, attack->sprinting});
            } else if (const auto* totem = std::get_if<note::Totem>(&entry)) {
                dispatch(abi::Event::TotemUsed, abi::EventTotem{totem->actor, totem->actor == self});
            } else if (const auto* potion = std::get_if<note::Potion>(&entry)) {
                if (state.keepsEffects) {
                    auto& kept = state.effects[potion->actor];
                    if (potion->added)
                        kept[potion->id] = {potion->amplifier,
                                            potion->ticks < 0
                                                ? TimePoint::max()
                                                : now + std::chrono::milliseconds(50) * potion->ticks};
                    else
                        kept.erase(potion->id);
                }
                if (potions)
                    dispatch(abi::Event::PotionChanged,
                             abi::EventPotion{potion->actor, static_cast<abi::EffectId>(potion->id),
                                              potion->amplifier, potion->ticks, potion->added});
            } else if (const auto* block = std::get_if<note::Block>(&entry)) {
                dispatch(block->placed ? abi::Event::LocalBlockPlaced : abi::Event::LocalBlockBroken,
                         abi::EventLocalBlock{block->cell.x, block->cell.y, block->cell.z, block->name,
                                              static_cast<abi::Face>(std::clamp(block->face, 0, 5))});
            } else if (const auto* fix = std::get_if<note::Correction>(&entry)) {
                const auto off = fix->server - fix->predicted;
                dispatch(abi::Event::ServerCorrection,
                         abi::EventCorrection{fix->tick, fix->server.x, fix->server.y, fix->server.z, off.x,
                                              off.y, off.z, fix->teleport});
            } else if (const auto* push = std::get_if<note::Knockback>(&entry)) {
                dispatch(abi::Event::KnockbackReceived,
                         abi::EventKnockback{push->velocity.x, push->velocity.y, push->velocity.z,
                                             push->explosion});
            }
        }

        if (potions) {
            auto effects = live->Player().EffectsAt(live->Movement().LastAuthTick());
            std::vector<abi::EventPotion> changes;
            if (state.watchesPotions) {
                for (const auto& effect : effects) {
                    const auto old =
                        std::ranges::find(state.ownEffects, effect.id, &session::EffectState::id);
                    if (old == state.ownEffects.end() || mods::EffectRenewed(*old, effect))
                        changes.push_back({self, static_cast<abi::EffectId>(effect.id), effect.amplifier,
                                           effect.ticks, true});
                }
                for (const auto& effect : state.ownEffects)
                    if (!std::ranges::contains(effects, effect.id, &session::EffectState::id))
                        changes.push_back(
                            {self, static_cast<abi::EffectId>(effect.id), effect.amplifier, 0, false});
            }
            state.ownEffects = std::move(effects);
            for (const auto& change : changes)
                dispatch(abi::Event::PotionChanged, change);
        }
        state.watchesPotions = potions;

        const bool equipment = mm.WantsEvent(abi::Event::EquipmentChanged);
        if (equipment && (!state.watchesEquipment || now >= state.nextEquipment)) {
            state.nextEquipment = now + kDiffPeriod;
            std::vector<abi::EventEquipment> changes;
            std::unordered_map<uint64_t, ModActorsState::Worn> worn;
            live->Entities().Visit([&](const entity::Entity& actor) {
                if (actor.isItem || actor.runtimeId == self)
                    return;
                auto items = WornBy(actor);
                auto& kept = worn[actor.runtimeId];
                kept.spawn = actor.spawnSerial;
                for (size_t slot = 0; slot < items.size(); ++slot)
                    kept.keys[slot] = KeyOf(items[slot]);
                const auto old = state.worn.find(actor.runtimeId);
                if (old == state.worn.end() || old->second.spawn != kept.spawn)
                    return;
                for (size_t slot = 0; slot < items.size(); ++slot)
                    if (old->second.keys[slot] != kept.keys[slot])
                        changes.push_back(
                            {actor.runtimeId, static_cast<int32_t>(slot), std::move(items[slot])});
            });
            state.worn = std::move(worn);
            auto own = WornBy(deps.player.Equipped());
            if (state.watchesEquipment)
                for (size_t slot = 0; slot < own.size(); ++slot)
                    if (KeyOf(own[slot]) != KeyOf(state.ownWorn[slot]))
                        changes.push_back({self, static_cast<int32_t>(slot), own[slot]});
            state.ownWorn = std::move(own);
            for (const auto& change : changes)
                dispatch(abi::Event::EquipmentChanged, change);
        }
        if (!equipment)
            state.worn.clear();
        state.watchesEquipment = equipment;

        const bool players = mm.WantsEvent(abi::Event::PlayerListed);
        if (players && (!state.watchesPlayers || now >= state.nextPlayers)) {
            state.nextPlayers = now + kDiffPeriod;
            std::map<std::string, std::string> listed;
            for (const auto& player : live->ServerUi().tabPlayers)
                listed.emplace(player.uuid, player.name);
            std::vector<mods::ListChange> changes;
            if (state.watchesPlayers)
                changes = mods::ListChanges(state.listed, listed);
            state.listed = std::move(listed);
            for (const auto& change : changes)
                dispatch(abi::Event::PlayerListed,
                         abi::EventPlayerListed{change.uuid, change.name, change.joined});
        }
        state.watchesPlayers = players;
    }

    void ModHost::SetupModActors() {
        actorsArea = std::make_shared<ModActorsState>();
        actorsArea->RegisterLooks(*this);
        actorsArea->RegisterPieces(*this);
        actorsArea->RegisterHands(*this);
        actorsArea->RegisterDolls(*this);
        actorsArea->RegisterMovement(*this);
        actorsArea->RegisterBlocks(*this);

        scope.Register(Op::ActorDetailsGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::ActorDetailsGetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            auto& live = *modLive;
            auto& state = *actorsArea;
            state.keepsEffects = true;
            const uint64_t selfId = live.Movement().RuntimeId();
            const bool self = in.actor == 0 || in.actor == selfId;
            abi::ActorDetails out;
            int64_t uniqueId = 0;
            if (self) {
                const auto& player = live.Player();
                uniqueId = live.Movement().SelfUid();
                out.found = true;
                out.type = "minecraft:player";
                out.name = live.Connection().playerName;
                out.nameTag = player.NameTag();
                const auto& list = live.ServerUi().tabPlayers;
                if (const auto own = std::ranges::find(list, uniqueId, &session::TabPlayer::uid);
                    own != list.end()) {
                    out.uuid = own->uuid;
                    out.latencyMs = own->javaLatency;
                }
                if (out.latencyMs < 0 && live.Stats().transportPingMs >= 0)
                    out.latencyMs = static_cast<int32_t>(live.Stats().transportPingMs);
                out.vehicle = RuntimeOf(live, live.Movement().RidingUid());
                out.health = player.vitals.health;
                out.maxHealth = player.vitals.maxHealth;
                out.absorption = player.vitals.absorption;
                out.effects = ToEffects(player.EffectsAt(live.Movement().LastAuthTick()));
                const auto size = player.ActorSize();
                out.width = size[0];
                out.height = static_cast<float>(deps.player.State().Height(deps.player.Sneaking()));
                out.eyeHeight = deps.player.EyeHeight(live);
                out.walkSpeed = player.MovementSpeedAttribute();
                for (const auto& piece : deps.player.Equipped().armor)
                    out.armor += ui::ArmorPoints(piece.name);
                if (deps.applicationOp) {
                    abi::Reader none(nullptr, 0);
                    abi::Writer answer;
                    if (deps.applicationOp(Op::InteractionStateGet, none, answer) == Status::Ok) {
                        abi::Reader read(answer.data.data(), answer.data.size());
                        const auto use = read.read<abi::InteractionStateGetResponse>();
                        out.usingItem = use.usingItem;
                        out.useTicks = use.useTicks;
                    }
                }
                const auto words = player.ActorFlags();
                out.blocking = (words[1] & entity::flag::Blocking.bit) != 0 ||
                               (out.usingItem && deps.player.Equipped().held().name.ends_with("shield"));
            } else {
                entity::Entity actor;
                if (!live.Entities().Find(in.actor, actor)) {
                    w.write(out);
                    return Status::Ok;
                }
                uniqueId = actor.uniqueId;
                out.found = true;
                out.type = actor.type;
                out.name = actor.name;
                out.nameTag = actor.nameTag;
                out.uuid = actor.uuid;
                out.owner = RuntimeOf(live, actor.ownerUid);
                out.vehicle = RuntimeOf(live, actor.vehicleUid);
                out.health = actor.health;
                out.maxHealth = -1;
                for (const auto& [name, attribute] : actor.attributes) {
                    if (name == "minecraft:health") {
                        out.maxHealth = attribute.max;
                        if (out.health < 0)
                            out.health = attribute.value;
                    } else if (name == "minecraft:absorption") {
                        out.absorption = attribute.value;
                    } else if (name == "minecraft:movement") {
                        out.walkSpeed = attribute.value;
                    } else if (name.ends_with("jump_strength")) {
                        out.jumpStrength = mods::JumpHeight(attribute.value);
                    }
                }
                for (const auto& piece : actor.armor)
                    out.armor += ui::ArmorPoints(piece);
                const auto now = Clock::now();
                if (const auto kept = state.effects.find(in.actor); kept != state.effects.end())
                    for (const auto& [id, effect] : kept->second)
                        if (now < effect.until)
                            out.effects.push_back(
                                {static_cast<abi::EffectId>(id), effect.amplifier,
                                 effect.until == TimePoint::max()
                                     ? -1
                                     : static_cast<int32_t>((effect.until - now) /
                                                            std::chrono::milliseconds(50))});
                const auto [width, height] = deps.entityRenderer.HitBox(actor);
                out.width = width;
                out.height = height;
                constexpr float kPlayerEyes = 1.62f / 1.8f, kMobEyes = 0.85f;
                out.eyeHeight = height * (actor.isPlayer ? kPlayerEyes : kMobEyes);
                out.age = actor.Has(entity::flag::Baby);
                out.tamed = actor.Has(entity::flag::Tamed);
                out.variant = actor.variant;
                out.usingItem = actor.Has(entity::flag::UsingItem);
                out.blocking =
                    actor.Has(entity::flag::Blocking) ||
                    (out.usingItem &&
                     (actor.mainHand.ends_with("shield") || actor.offHand.ends_with("shield") ||
                      (actor.javaEdition && !live.Rules().offhand && actor.mainHand.ends_with("_sword"))));
                if (const auto* player = Listed(live, actor.uuid))
                    out.latencyMs = player->javaLatency;
            }
            const auto shown = deps.entityRenderer.ReactionTicks(self ? selfId : in.actor);
            out.hurtTicks = shown.hurt;
            out.deathTicks = shown.death;
            if (!self && out.usingItem)
                out.useTicks = shown.use;
            if (uniqueId != 0)
                live.Entities().Visit([&](const entity::Entity& rider) {
                    if (rider.vehicleUid == uniqueId && rider.runtimeId != in.actor)
                        out.passengers.push_back(rider.runtimeId);
                });
            if (!self && uniqueId != 0 && live.Movement().RidingUid() == uniqueId &&
                !std::ranges::contains(out.passengers, selfId))
                out.passengers.push_back(selfId);
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ActorHistoryGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::ActorHistoryGetRequest>();
            if (!r.Ok() || r.Remaining() || in.count == 0 || in.count > ActorWatch::kPastKept)
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            entity::Entity actor;
            if (!modLive->Entities().Find(in.actor, actor))
                return Status::NotFound;
            const auto now = Clock::now();
            auto& watch = ActorWatch::Get();
            // Positions are kept from the first call on, while calls keep coming.
            actorsArea->pastUntil = now + kPastKeptFor;
            if (!watch.RecordsMoves())
                watch.RecordMoves(true);
            abi::ActorHistoryGetResponse out;
            if (const auto* past = watch.PastOf(in.actor))
                for (const auto& at : *past | std::views::take(in.count))
                    out.positions.push_back(
                        {static_cast<uint32_t>(
                             std::chrono::duration_cast<std::chrono::milliseconds>(now - at.at).count()),
                         at.pos.x, at.pos.y, at.pos.z, at.yaw, at.onGround});
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ActorHurtShow, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ActorHurtShowRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            auto& live = *modLive;
            const bool self = in.actor == 0 || in.actor == live.Movement().RuntimeId();
            entity::Entity actor;
            if (!self && !live.Entities().Find(in.actor, actor))
                return Status::NotFound;
            ActorWatch::Get().WithoutAsking([&] {
                if (self)
                    live.Player().NoteHurt();
                else
                    live.Entities().Hurt(in.actor);
            });
            // This is no damage, so the Damage event stays out.
            if (self)
                modLastHurt = live.Player().HurtCount();
            if (in.sound) {
                session::SoundRequest sound;
                sound.kind = session::SoundRequest::Kind::Level;
                sound.name = "hurt";
                const auto& body = deps.player.State();
                const glm::dvec3 at = self ? glm::dvec3(body.x, body.y, body.z) : actor.pos;
                sound.entityType = self ? "minecraft:player" : actor.type;
                sound.x = static_cast<float>(at.x);
                sound.y = static_cast<float>(at.y);
                sound.z = static_cast<float>(at.z);
                sound.baby = !self && actor.Has(entity::flag::Baby);
                live.Events().PushSound(std::move(sound));
            }
            return Status::Ok;
        });

        scope.Register(Op::ActorCritShow, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ActorCritShowRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const uint64_t self = modLive->Movement().RuntimeId();
            const uint64_t target = in.actor ? in.actor : self;
            entity::Entity actor;
            if (target != self && !modLive->Entities().Find(target, actor))
                return Status::NotFound;
            session::ParticleEvent crit;
            crit.name =
                in.enchanted ? "minecraft:magic_critical_hit_emitter" : "minecraft:critical_hit_emitter";
            crit.data = in.enchanted ? session::kMagicCriticalHit : 0;
            crit.criticalTarget = target;
            modLive->Events().PushParticle(std::move(crit));
            return Status::Ok;
        });

        scope.Register(Op::InteractionStateGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            return deps.applicationOp ? deps.applicationOp(Op::InteractionStateGet, r, w)
                                      : Status::Unavailable;
        });

        scope.Register(Op::ItemCooldownGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::ItemCooldownGetRequest>();
            if (!r.Ok() || r.Remaining() || in.item.empty() || in.item.size() > 256)
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto& cooldowns = modLive->Cooldowns();
            const std::string item = mods::FullName(in.item);
            const int left = std::max(cooldowns.Ticks(item), 0);
            const float progress = cooldowns.Progress(item);
            const auto* known = cooldowns.find(item);
            const int total = progress > 0
                                  ? static_cast<int>(std::lround(static_cast<float>(left) / progress))
                              : known ? std::max(known->durationTicks, 0)
                                      : 0;
            constexpr uint32_t kTickMs = 50;
            w.write(abi::ItemCooldownGetResponse{static_cast<uint32_t>(left) * kTickMs,
                                                 static_cast<uint32_t>(total) * kTickMs});
            return Status::Ok;
        });

        scope.Register(Op::SkinDetailsGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::SkinDetailsGetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (in.actor == 0 || in.actor == modLive->Movement().RuntimeId()) {
                w.write(DetailsOf(OwnSkin(*modLive)));
                return Status::Ok;
            }
            entity::Entity actor;
            if (!modLive->Entities().Find(in.actor, actor))
                return Status::NotFound;
            w.write(actor.skin ? DetailsOf(*actor.skin) : abi::SkinDetails{});
            return Status::Ok;
        });

        scope.Register(Op::SkinImageGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::SkinImageGetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!ImageOf({}, in.part))
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (in.uuid.empty()) {
                w.write(*ImageOf(OwnSkin(*modLive), in.part));
                return Status::Ok;
            }
            const auto* player = Listed(*modLive, in.uuid);
            if (!player)
                return Status::NotFound;
            w.write(player->skin ? *ImageOf(*player->skin, in.part) : abi::PixelImage{});
            return Status::Ok;
        });
    }
}
