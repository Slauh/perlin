#pragma once
#include "client/features/mods/ModActorRules.hpp"
#include "client/features/mods/ModHost.hpp"
#include "client/systems/entity/EntityRenderer.hpp"
#include "client/systems/mods/ActorWatch.hpp"
#include "client/systems/mods/ModManager.hpp"
#include "client/systems/player/MoveRules.hpp"

#include <mutex>
#include <set>
#include <unordered_map>

namespace perlin {
    struct ModHost::ModActorsState {
        ~ModActorsState() {
            auto& watch = mods::ActorWatch::Get();
            watch.AskAboutHurt({});
            watch.RecordMoves(false);
        }

        // An actor, or all actors of a type while the actor is zero and a type is given.
        using Target = std::pair<uint64_t, std::string>;
        struct Armor {
            uint32_t hidden = 0;
            float alpha = 1;
        };
        struct Cape {
            std::string plugin;
            uint32_t texture = 0;
            bool elytra = false;
        };

        std::mutex mutex; // of the values below
        mods::OwnedValues<uint64_t, Armor> armor;
        mods::OwnedValues<uint64_t, Cape> capes;
        mods::OwnedValues<uint64_t, abi::NameTagStyle> names;
        mods::OwnedValues<Target, abi::ActorMaterial> materials;
        mods::OwnedValues<std::string, abi::WorldText> texts;
        mods::OwnedValues<std::string, abi::WorldHologram> holograms;
        mods::OwnedValues<std::string, abi::WorldItem> items;
        mods::OwnedValues<int, abi::HandAxes> handAxes;
        mods::OwnedValues<int, PaperDollTune> paperDoll;
        mods::OwnedValues<std::string, abi::DollView> dolls;
        mods::OwnedValues<std::string, HandSettings::HeldPose> usePoses; // by item or tag

        mods::OwnedValues<size_t, float> moves; // by movement::MoveRule

        using GhostList = std::shared_ptr<const std::vector<abi::GhostBlock>>;
        struct Highlight {
            std::vector<std::string> names;
            int radius = 0;
            uint32_t color = 0;
            bool fill = false, throughWalls = false;
            bool operator==(const Highlight&) const = default;
        };
        mods::OwnedValues<std::string, GhostList> ghosts;
        mods::OwnedValues<std::string, Highlight> highlights;

        // Only the main thread uses what follows.
        struct BlockPieces;
        std::shared_ptr<BlockPieces> blockPieces;
        void ShowBlocks(ModHost& host, entity::EntityRenderer::FrameIn& in);
        uint64_t movesShown = 0;
        // The rules of all plugins together. The caller holds the mutex.
        movement::MoveTune TuneOfMoves() const;
        void ShowMoves(LocalPlayer& player);
        GameSession* session = nullptr;
        struct Worn {
            uint64_t spawn = 0;
            std::array<std::string, 7> keys;
        };
        bool watchesEquipment = false, watchesPotions = false, watchesPlayers = false;
        std::unordered_map<uint64_t, Worn> worn;
        std::array<abi::Item, 7> ownWorn;
        std::vector<session::EffectState> ownEffects;
        std::map<std::string, std::string> listed;
        TimePoint nextPlayers{}, nextEquipment{};
        TimePoint pastUntil{};
        // The effects of other actors since a plugin first asked for them.
        struct SentEffect {
            int amplifier = 0;
            TimePoint until{};
        };
        std::unordered_map<uint64_t, std::map<int, SentEffect>> effects;
        bool keepsEffects = false;

        // Made for one frame from the values above.
        using FrameIn = entity::EntityRenderer::FrameIn;
        std::map<Target, FrameIn::ModLook> looks;
        std::unordered_map<uint64_t, FrameIn::ModTag> tags;
        std::vector<FrameIn::ModText> frameTexts;
        std::vector<FrameIn::ModItem> frameItems;
        // Skins with the cape of a plugin, by the skin below and the texture.
        std::map<std::pair<uint64_t, uint64_t>, std::shared_ptr<const entity::SkinData>> capedSkins;
        std::map<uint64_t, mods::GfxTexture> capeImages;
        uint64_t capeSerial = 0, capeRevision = 0;

        // The arms of the actors that show a pose of a plugin, turned in degrees.
        std::unordered_map<uint64_t, std::vector<FrameIn::ModBone>> posedArms;
        HandSettings::HeldPose PoseOf(const std::string& item) const;
        void PoseArms(std::span<const entity::Entity> actors, const HandRenderer& hand);

        void ForgetWorld();
        void RegisterHands(ModHost& host);
        void RegisterDolls(ModHost& host);
        void RegisterMovement(ModHost& host);
        void RegisterBlocks(ModHost& host);
        void RegisterLooks(ModHost& host);
        void RegisterPieces(ModHost& host);
    };
}
