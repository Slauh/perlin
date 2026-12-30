#include "plugin/api/Ops.hpp"

#include "plugin/ActorApiPolicy.hpp"
#include "plugin/CustomProjectiles.hpp"
#include "plugin/VolumeEdits.hpp"

namespace perlin::server::api {
    using abi::Op;

    void AddVolumeOps(Ops& ops, VolumeEdits& volumes) {
        ops.Handle<Op::ServerVolumeFill>(
            [&](PluginCall& c,
                const abi::ServerVolumeFillRequest& r) -> Result<abi::ServerVolumeFillResponse> {
                const auto good = [](const std::string& name) {
                    return !name.empty() && name.size() <= 160 && actorapi::Name(name) && PlainBlock(name);
                };
                if (!good(r.blockName) || (!r.replaceOnly.empty() && !good(r.replaceOnly)))
                    return Fail(Status::BadArguments);
                const auto edit = volumes.Fill(c.plugin, r.volume, *PlainBlock(r.blockName),
                                               r.replaceOnly.empty() ? "" : FullName(r.replaceOnly));
                if (!edit)
                    return Fail(edit.error());
                return abi::ServerVolumeFillResponse{edit->changed, edit->undo};
            });
        ops.Handle<Op::ServerVolumeCopy>(
            [&](PluginCall& c,
                const abi::ServerVolumeCopyRequest& r) -> Result<abi::ServerVolumeCopyResponse> {
                const auto copy = volumes.Copy(c.plugin, r.volume);
                if (!copy)
                    return Fail(copy.error());
                return abi::ServerVolumeCopyResponse{copy->blueprint, copy->blocks};
            });
        ops.Handle<Op::ServerVolumePaste>(
            [&](PluginCall& c,
                const abi::ServerVolumePasteRequest& r) -> Result<abi::ServerVolumePasteResponse> {
                // Degrees, clockwise seen from above.
                if (r.rotation % 90 != 0)
                    return Fail(Status::BadArguments);
                const auto edit =
                    volumes.Paste(c.plugin, r.blueprint, {static_cast<int>(r.dimension), r.x, r.y, r.z},
                                  r.rotation / 90, r.skipAir);
                if (!edit)
                    return Fail(edit.error());
                return abi::ServerVolumePasteResponse{edit->changed, edit->undo};
            });
        ops.Handle<Op::ServerVolumeUndo>(
            [&](PluginCall& c, const abi::ServerVolumeUndoRequest& r) -> Result<uint32_t> {
                return volumes.Undo(c.plugin, r.undoHandle);
            });
    }

    void AddProjectileOps(Ops& ops, CustomProjectiles& projectiles) {
        ops.Handle<Op::ServerCustomProjectileSpawn>(
            [&](PluginCall& c, const abi::ServerCustomProjectileSpawnRequest& r) -> Result<uint64_t> {
                return projectiles.Spawn(c.plugin, r.projectile);
            });
        ops.Handle<Op::ServerCustomProjectileRemove>(
            [&](PluginCall& c, const abi::ServerCustomProjectileRemoveRequest& r) -> Result<void> {
                if (!projectiles.Remove(c.plugin, r.id))
                    return Fail(Status::NotFound);
                return {};
            });
    }
}
