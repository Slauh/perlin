#include "server/player/PlayerAttack.hpp"

#include "network/session/GameplayRules.hpp"
#include "network/session/Session.hpp"
#include "plugin/PluginEvents.hpp"
#include "server/blocks/Redstone.hpp"
#include "server/level/ActorWorlds.hpp"
#include "server/level/GameRules.hpp"
#include "server/level/Weather.hpp"
#include "server/player/Equipment.hpp"
#include "server/player/PlayerDamage.hpp"
#include "server/player/PlayerList.hpp"
#include "server/player/component/Effects.hpp"
#include "server/player/component/Fall.hpp"
#include "server/player/component/LastWeapon.hpp"
#include "world/actor/access/Body.hpp"
#include "world/actor/component/Creature.hpp"
#include "world/actor/component/Dying.hpp"
#include "world/actor/component/Position.hpp"
#include "world/actor/projectile/ProjectileRules.hpp"
#include "world/level/block/BlockCatalog.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace perlin::server {
    namespace {
        namespace effect = player::effect;

        // What a tool adds to its kind's damage with wood.
        float TierBonus(std::string_view name) {
            static constexpr std::pair<std::string_view, float> kTiers[]{
                {"wooden_", 0.0f},  {"stone_", 1.0f},     {"iron_", 2.0f},  {"golden_", 0.0f},
                {"diamond_", 3.0f}, {"netherite_", 4.0f}, {"copper_", 1.0f}};
            for (const auto& [tier, bonus] : kTiers)
                if (name.contains(tier))
                    return bonus;
            return -1.0f;
        }

        // The damage of a weapon or tool without its enchantments. 1 for anything else.
        float BaseDamage(std::string_view name) {
            static constexpr std::pair<std::string_view, float> kKinds[]{
                {"_sword", 5.0f},  {"_axe", 4.0f}, {"_pickaxe", 3.0f},
                {"_shovel", 2.0f}, {"_hoe", 2.0f}, {"_spear", 2.0f}};
            if (name == "minecraft:trident")
                return 9.0f;
            if (name == "minecraft:mace")
                return 6.0f;
            for (const auto& [kind, wooden] : kKinds)
                if (name.ends_with(kind)) {
                    const float bonus = TierBonus(name);
                    return bonus < 0 ? 1.0f : wooden + bonus;
                }
            return 1.0f;
        }

        bool Smashes(const Session& who) {
            return gameplay::MaceSmash(who.FallDistance(), who.OnGround(),
                                       who.EffectLevel(effect::SlowFalling) > 0);
        }
    }

    PlayerAttack::PlayerAttack(const GameRules& rules, const Weather& weather, const PlayerList& players,
                               ActorWorlds& actors, Redstone& redstone, PluginEvents& events,
                               PlayerDamage& damage, Equipment& equipment)
        : rules(rules), weather(weather), players(players), actors(actors), redstone(redstone),
          events(events), damage(damage), equipment(equipment) {}

    float PlayerAttack::DamageOf(const Session& who, const ItemStack& weapon) const {
        const CatalogItem* item =
            weapon.Empty() ? nullptr : BlockCatalog::Instance().ItemById(weapon.networkId);
        const auto* custom = item ? item->custom.get() : nullptr;
        const std::string_view name = custom ? custom->base : item ? item->name : std::string_view();
        float amount = custom && custom->attack > 0 ? custom->attack : BaseDamage(name);
        if (!custom && who.Rules().betaTools) {
            const float tier = std::clamp(TierBonus(name), 0.0f, 3.0f);
            if (name.ends_with("_sword"))
                amount = 4 + 2 * tier;
            else if (name.ends_with("_axe"))
                amount = 3 + tier;
            else if (name.ends_with("_pickaxe"))
                amount = 2 + tier;
            else if (name.ends_with("_shovel"))
                amount = 1 + tier;
            else
                amount = 1;
        }
        if (who.Rules().betaTools)
            return amount;
        if (!custom && who.Rules().javaCombat) {
            if (name.ends_with("_sword") || name.ends_with("_pickaxe"))
                amount -= 1.0f;
            else if (name.ends_with("_axe"))
                amount = name == "minecraft:netherite_axe" ? 10.0f : TierBonus(name) == 0 ? 7.0f : 9.0f;
        }
        if (name == "minecraft:mace" && Smashes(who))
            amount += gameplay::MaceSmashBonus(who.FallDistance(), weapon.Enchant(enchant::Density));
        amount += 1.25f * static_cast<float>(std::max(0, weapon.Enchant(enchant::Sharpness)));
        amount += 3.0f * static_cast<float>(who.EffectLevel(effect::Strength));
        amount -= 4.0f * static_cast<float>(who.EffectLevel(effect::Weakness));
        if (who.Rules().criticalHits && who.Dropping() && who.EffectLevel(effect::Blindness) == 0)
            amount *= 1.5f;
        return std::max(0.0f, amount);
    }

    bool PlayerAttack::TargetIsWet(const Session& who, uint64_t target) const {
        const int dimension = who.DimensionId();
        if (const Session* victim = players.Find(target); victim && victim->DimensionId() == dimension)
            return weather.WetAt(dimension, victim->X(), victim->Y() - Session::kEyeHeight, victim->Y(),
                                 victim->Z());
        ActorManager& mobs = actors.In(dimension);
        const auto mob = mobs.Find(target);
        if (!mob || !mob.all_of<actor::Creature>())
            return false;
        const auto& at = mob.get<actor::Position>();
        return weather.WetAt(dimension, at.x, at.y, at.y + actor::bodyOf(mobs.World(), mob).height, at.z);
    }

    void PlayerAttack::Strike(Session& who, uint64_t target) {
        const ItemStack weapon = who.Inventory().Held();
        auto& last = who.Get<player::LastWeapon>();
        last.item = weapon;
        float amount = DamageOf(who, weapon);
        if (who.Rules().javaCombat) {
            const auto tick = who.WorldTick();
            if (last.lastStrike && tick >= *last.lastStrike)
                amount *= who.Rules().AttackScale(ItemNameOf(weapon.networkId), tick - *last.lastStrike);
            last.lastStrike = tick;
        }
        const bool beta = who.Rules().betaTools;
        if (const int impaling = beta ? 0 : weapon.Enchant(enchant::Impaling);
            impaling > 0 && ItemNameOf(weapon.networkId) == "minecraft:trident")
            amount = projectile_rules::TridentDamage(amount, impaling, TargetIsWet(who, target));
        if (events.PlayerAttack(who, target, amount) || !std::isfinite(amount) || amount <= 0)
            return;
        const bool critical = who.Rules().criticalHits && who.Dropping();
        const int thrust = std::max(0, weapon.Enchant(enchant::Knockback));
        const actor::Push extra = beta                     ? actor::Push{}
                                  : who.Rules().javaCombat ? actor::javaExtraPush(who.Sprinting(), thrust)
                                                           : actor::bedrockExtraPush(who.Sprinting(), thrust);
        const int fire = beta ? 0 : weapon.Enchant(enchant::FireAspect);
        Session* victim = players.Find(target);
        if (victim ? !HitPlayer(who, *victim, amount, extra, fire)
                   : !HitMob(who, target, amount, extra, fire))
            return;
        if (critical)
            for (Session* s : players.In(who.DimensionId()))
                s->CritAnimation(target);
        equipment.AfterStriking(who);
        if (!beta)
            EndSmash(who, weapon);
        who.SetSprinting(false);
    }

    bool PlayerAttack::HitPlayer(Session& who, Session& victim, float amount, const actor::Push& extra,
                                 int fire) {
        if (&victim == &who || !victim.InGame() || victim.Dead() || victim.Creative() || victim.Spectator() ||
            victim.DimensionId() != who.DimensionId() || !rules.Value("pvp"))
            return false;
        const double dx = victim.X() - who.X(), dy = victim.Y() - who.Y(), dz = victim.Z() - who.Z();
        if (dx * dx + dy * dy + dz * dz > 7.0 * 7.0)
            return false;
        who.Exhaust(0.1f);
        if (!damage.Deal(victim, amount, DamageCause::Player, who.X(), who.Z(),
                         {.source = who.Name(), .attacker = &who, .extra = extra}))
            return false;
        if (fire > 0 && !victim.Dead())
            victim.SetOnFire(4 * fire);
        return true;
    }

    bool PlayerAttack::HitMob(Session& who, uint64_t target, float amount, const actor::Push& extra,
                              int fire) {
        ActorManager& mobs = actors.In(who.DimensionId());
        if (!mobs.Combat().attack(who, target, amount, extra))
            return false;
        if (const auto mob = mobs.Find(target); fire > 0 && mob && !mob.all_of<actor::Dying>())
            mobs.Combat().ignite(mob, 80 * fire);
        who.Exhaust(0.1f);
        return true;
    }

    void PlayerAttack::EndSmash(Session& who, const ItemStack& weapon) {
        if (ItemNameOf(weapon.networkId) != "minecraft:mace" || !Smashes(who))
            return;
        who.StopFalling();
        const int burst = std::clamp(weapon.Enchant(enchant::WindBurst), 0, 3);
        if (burst == 0)
            return;
        who.Get<player::Fall>().onGround = false;
        who.SetVelocity(0, projectile_rules::WindBurstVelocity(burst) * (1 - who.KnockbackResistance()), 0);
        const double feet = who.Y() - Session::kEyeHeight;
        redstone.Blow(who.DimensionId(), who.X(), feet, who.Z());
        for (Session* s : players.In(who.DimensionId()))
            s->SpawnParticle("minecraft:wind_explosion_emitter", who.X(), feet, who.Z());
    }
}
