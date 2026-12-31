#include "world/container/Containers.hpp"

#include "network/session/Session.hpp"
#include "server/blocks/BlockRules.hpp"
#include "server/player/PlayerList.hpp"
#include "world/inventory/ItemNbt.hpp"
#include "world/level/storage/WorldStorage.hpp"
#include "world/level/block/Blocks.hpp"

#include <algorithm>
#include <map>

namespace perlin::server {
    namespace {
        constexpr size_t kMaxModData = 4096;
    }

    bool Containers::Writes(const std::string& actorId) const {
        if (actorId == "Bed")
            return true;
        return std::ranges::any_of(behaviours, [&](const auto& behaviour) {
            return behaviour && !actorId.empty() && actorId == behaviour->shape.actorId;
        });
    }

    void Containers::Save(WorldStorage& storage) {
        std::map<ChunkKey, std::vector<nbt::Value>> byChunk;
        for (const ChunkKey& key : chunksWithActors)
            byChunk[key];
        for (const auto& [at, c] : containers) {
            const ContainerBehaviour& behaviour = BehaviourOf(c.kind);
            nbt::Value e = nbt::Value::Make(nbt::Compound);
            e.SetString("id", behaviour.shape.actorId);
            e.SetInt("x", at.x);
            e.SetInt("y", at.y);
            e.SetInt("z", at.z);
            e.SetByte("isMovable", 1);
            e.Set("Items", ItemListToNbt(c.slots));
            if (!c.modData.empty())
                e.SetString("PerliteMachineData", c.modData);
            behaviour.Save(c, e);
            byChunk[KeyOf(at)].push_back(std::move(e));
        }
        for (const auto& [at, color] : bedColors) {
            auto bed = nbt::Value::Make(nbt::Compound);
            bed.SetString("id", "Bed");
            bed.SetInt("x", at.x);
            bed.SetInt("y", at.y);
            bed.SetInt("z", at.z);
            bed.SetByte("isMovable", 1);
            bed.SetByte("color", color);
            byChunk[KeyOf(at)].push_back(std::move(bed));
        }
        chunksWithActors.clear();
        for (auto& [key, actors] : byChunk) {
            // Block actors that are not containers stay as they were.
            if (!onlyContainers.contains(key)) {
                const size_t containersHere = actors.size();
                for (auto& saved : storage.LoadBlockEntities(key.dimension, {key.x, key.z}))
                    if (!Writes(saved.String("id")))
                        actors.push_back(std::move(saved));
                if (actors.size() == containersHere)
                    onlyContainers.insert(key);
            }
            storage.SaveBlockEntities(key.dimension, {key.x, key.z}, actors);
            if (!actors.empty())
                chunksWithActors.insert(key);
        }
    }

    void Containers::Load(WorldStorage& storage, int dimension, ChunkPos chunk,
                          std::vector<GeneratedExtra>* restored) {
        const std::vector<nbt::Value> saved = storage.LoadBlockEntities(dimension, chunk);
        for (const nbt::Value& e : saved) {
            const BlockPos at{dimension, static_cast<int>(e.Int("x")), static_cast<int>(e.Int("y")),
                              static_cast<int>(e.Int("z"))};
            if (restored && at.Chunk() == chunk && e.String("id") == "MobSpawner") {
                const auto type = e.String("EntityIdentifier");
                if (type == "minecraft:skeleton" || type == "minecraft:zombie" || type == "minecraft:spider")
                    restored->push_back({GeneratedExtra::RestoredSpawner, at.x, at.y, at.z, std::string(type)});
                continue;
            }
            const auto block = blocks.Read(at);
            if (e.String("id") == "Bed" && at.Chunk() == chunk && block &&
                BlockRegistry::Instance().Name(*block) == "minecraft:bed") {
                if (!bedColors.contains(at))
                    SetBedColor(at, static_cast<uint8_t>(e.Int("color", 14)));
                for (Session* player : players.In(dimension))
                    if (player->HasSent(chunk))
                        SendActor(*player, at);
                continue;
            }
            const int kind = block ? rules[*block].container : container::None;
            if (at.Chunk() != chunk || !container::Persistent(kind) || containers.contains(at) ||
                e.String("id") != BehaviourOf(kind).shape.actorId)
                continue;
            BlockContainer& c = Create(at, kind);
            if (auto data = e.String("PerliteMachineData"); data.size() <= kMaxModData)
                c.modData = std::move(data);
            ItemListFromNbt(e.Find("Items"), nullptr, c.slots);
            BehaviourOf(kind).Load(c, e);
            for (Session* s : players.In(dimension))
                if (s->HasSent(chunk))
                    SendActor(*s, at);
        }
        const ChunkKey key{dimension, chunk.x, chunk.z};
        if (chunksWithActors.contains(key) && !saved.empty() &&
            std::ranges::all_of(saved, [this](const nbt::Value& e) {
                return Writes(e.String("id"));
            }))
            onlyContainers.insert(key);
    }
}
