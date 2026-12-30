#include "server/player/BetaArmor.hpp"
#include "server/player/PlayerDamage.hpp"

#include "network/session/GameplayRules.hpp"
#include "network/session/Session.hpp"
#include "plugin/PluginEvents.hpp"
#include "server/Config.hpp"
#include "server/level/GameRules.hpp"
#include "server/player/Equipment.hpp"
#include "server/player/PlayerDeath.hpp"
#include "server/player/PlayerEffects.hpp"
#include "server/player/PlayerList.hpp"
#include "server/player/component/AttributesChanged.hpp"
#include "server/player/component/Health.hpp"
#include "server/player/component/LookChanged.hpp"
#include "server/player/component/OnFire.hpp"
#include "server/player/component/RaisedShield.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace perlin::server {
    namespace {
        namespace effect = player::effect;
        using enum DamageCause;

        // Also for creative players and through every protection.
        bool Unstoppable(DamageCause c) {
            return c == Void || c == Kill;
        }
        bool Struck(DamageCause c) {
            return c == Mob || c == Player || c == Projectile || c == Explosion;
        }
        bool Hot(DamageCause c) {
            return c == Lava || c == Fire || c == Burning || c == Magma;
        }
        bool PassesArmor(DamageCause c) {
            return c == Fall || c == Void || c == Drowning || c == Starving || c == Suffocation ||
                   c == Poison || c == Wither || c == Magic || c == Kill || c == Burning;
        }

        int ProtectionOf(const PlayerInventory& inventory, DamageCause cause) {
            int points = 0;
            const auto add = [&](const ItemStack& piece, int id, int each) {
                points += each * std::clamp(piece.Enchant(id), 0, 20);
            };
            for (const ItemStack& piece : inventory.armor) {
                if (piece.Empty())
                    continue;
                add(piece, enchant::Protection, 1);
                if (Hot(cause))
                    add(piece, enchant::FireProtection, 2);
                if (cause == Fall)
                    add(piece, enchant::FeatherFalling, 3);
                if (cause == Explosion)
                    add(piece, enchant::BlastProtection, 2);
                if (cause == Projectile)
                    add(piece, enchant::ProjectileProtection, 2);
            }
            return points;
        }
    }

    PlayerDamage::PlayerDamage(const ServerConfig& config, const GameRules& rules, const PlayerList& players,
                               PluginEvents& events, PlayerEffects& effects, Equipment& equipment,
                               PlayerDeath& death)
        : config(config), rules(rules), players(players), events(events), effects(effects),
          equipment(equipment), death(death) {}

    bool PlayerDamage::Allowed(const Session& who, DamageCause cause) const {
        if (who.Dead() || !who.InGame() || ((who.Creative() || who.Spectator()) && !Unstoppable(cause)))
            return false;
        if (Hot(cause))
            return who.EffectLevel(effect::FireResistance) == 0 && rules.Value("firedamage");
        return (cause != Fall || rules.Value("falldamage")) &&
               (cause != Drowning || rules.Value("drowningdamage")) &&
               (cause != Starving || config.difficulty != 0);
    }

    ItemStack* PlayerDamage::ShieldAgainst(Session& who, double fromX, double fromZ) const {
        auto& inventory = who.Inventory();
        ItemStack& mainHand = inventory.main[static_cast<size_t>(inventory.selected)];
        const auto shieldIn = [](ItemStack& hand) {
            return ItemNameOf(hand.networkId) == "minecraft:shield" ? &hand : nullptr;
        };
        ItemStack* shield = nullptr;
        if (const auto* raised = who.Find<player::RaisedShield>())
            shield = shieldIn(raised->offhand ? inventory.offhand : mainHand);
        if (!shield && who.Sneaking())
            shield = shieldIn(inventory.offhand) ? &inventory.offhand : shieldIn(mainHand);
        if (!shield)
            return nullptr;
        const double yaw = who.Yaw() * std::numbers::pi / 180.0;
        const double dx = fromX - who.X(), dz = fromZ - who.Z();
        const double distance = std::hypot(dx, dz);
        const bool inFront = distance < 1e-6 || dz * std::cos(yaw) - dx * std::sin(yaw) > 0.0;
        return inFront ? shield : nullptr;
    }

    float PlayerDamage::AfterArmor(Session& who, float amount, DamageCause cause, const Session* attacker) {
        if (config.Beta() && !Unstoppable(cause)) {
            beta::Armor armor;
            const auto& pieces = who.Inventory().armor;
            for (int slot = 0; slot < 4; ++slot) {
                const auto& piece = pieces[slot];
                if (!piece.Empty())
                    armor.Add(slot, beta::ArmorDurability(ItemNameOf(piece.networkId), slot), piece.damage);
            }
            const int hit = static_cast<int>(std::clamp(amount, 0.0f, 65535.0f));
            if (armor.capacity && hit)
                equipment.DamageArmor(who, hit);
            return static_cast<float>(armor.Damage(hit, who.Get<player::Health>().armorRemainder));
        }
        // The armour as it was at the impact, also a piece that breaks from this hit.
        const int protection =
            Unstoppable(cause) || cause == Starving ? 0 : ProtectionOf(who.Inventory(), cause);
        if (!PassesArmor(cause)) {
            const int armor = who.ArmorValue();
            const ItemStack* weapon = cause == Player && attacker ? &attacker->LastAttackItem() : nullptr;
            const int breach = weapon && ItemNameOf(weapon->networkId) == "minecraft:mace"
                                   ? weapon->Enchant(enchant::Breach)
                                   : 0;
            if (armor > 0)
                equipment.DamageArmor(who, amount);
            amount *= gameplay::ArmorDamageMultiplier(armor, breach);
        }
        amount *= gameplay::ProtectionDamageMultiplier(protection);
        if (!Unstoppable(cause))
            amount *= std::max(0.0f, 1.0f - 0.2f * static_cast<float>(who.EffectLevel(effect::Resistance)));
        return amount;
    }

    bool PlayerDamage::Deal(Session& who, float amount, DamageCause cause, double fromX, double fromZ,
                            const Blow& blow) {
        const auto harmless = [&] {
            return !std::isfinite(amount) || amount <= 0;
        };
        if (harmless() || !Allowed(who, cause) ||
            events.PlayerDamage(who, amount, cause, blow.attacker, blow.source) || harmless())
            return false;
        if (!config.Beta() && Struck(cause) && !blow.piercesShield)
            if (ItemStack* shield = ShieldAgainst(who, fromX, fromZ)) {
                for (Session* s : players.In(who.DimensionId()))
                    s->PlaySound("ShieldBlock", who.X(), who.Y(), who.Z());
                equipment.DamageShield(who, *shield, amount);
                return false;
            }
        auto& health = who.Get<player::Health>();
        float dealt = amount;
        if (health.invulnerable > 10 && !Unstoppable(cause)) {
            // Only what is more than the last hit still counts.
            if (amount <= health.lastHurt)
                return false;
            dealt = amount - health.lastHurt;
        } else {
            health.invulnerable = 20;
        }
        health.lastHurt = amount;
        dealt = AfterArmor(who, dealt, cause, blow.attacker);
        if (dealt <= 0)
            return false;
        const float absorbed = std::min(health.absorption, dealt);
        health.absorption -= absorbed;
        health.value -= dealt - absorbed;
        who.Exhaust(0.1f);
        who.Put<player::AttributesChanged>();
        for (Session* s : players.In(who.DimensionId()))
            s->MobEvent(who.Id(), 2, 0);
        if (const double resistance = who.KnockbackResistance();
            Struck(cause) && blow.knockback > 0 && resistance < 1) {
            const double dx = who.X() - fromX, dz = who.Z() - fromZ;
            actor::Velocity velocity;
            actor::knockBack(velocity, dx, dz, actor::pushOf(blow.knockback), resistance);
            actor::knockBack(velocity, dx, dz, blow.extra, resistance);
            who.SetVelocity(velocity.x, velocity.y, velocity.z);
        }
        if (health.value <= 0 && (config.Beta() || Unstoppable(cause) || !UseTotem(who)))
            death.Die(who, cause, blow.attacker ? blow.attacker->Name() : blow.source);
        else
            who.SendAttributes();
        return true;
    }

    bool PlayerDamage::UseTotem(Session& who) {
        if (!who.Inventory().ConsumeHeldTotem())
            return false;
        who.StopUsing();
        who.LowerShield();
        effects.Clear(who);
        auto& health = who.Get<player::Health>();
        health.value = 1.0f;
        health.absorption = 0;
        who.Drop<player::OnFire>();
        who.StopFalling();
        effects.Add(who, effect::Regeneration, 1, 800);
        effects.Add(who, effect::Absorption, 1, 100);
        effects.Add(who, effect::FireResistance, 0, 800);
        who.SendInventory();
        for (Session* s : players.In(who.DimensionId())) {
            s->MobEvent(who.Id(), 65, 0);
            s->PlaySound("Totem", who.X(), who.Y(), who.Z());
        }
        who.Put<player::LookChanged>();
        return true;
    }

    void PlayerDamage::SetHealth(Session& who, float value) {
        if (who.Dead() || !who.InGame())
            return;
        auto& health = who.Get<player::Health>();
        health.value = std::min(value, who.MaxHealth());
        if (health.value <= 0)
            death.Die(who, Kill, "plugin");
        else
            who.SendAttributes();
    }
}
