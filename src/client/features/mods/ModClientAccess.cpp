#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModViews.hpp"
#include "client/features/mods/ModSlots.hpp"
#include "client/systems/attachable/AnimationStyle.hpp"
#include "client/systems/bindings/KeyMapping.hpp"
#include "client/systems/mods/ModManager.hpp"
#include "client/systems/resources/TexturePack.hpp"
#include "util/SystemInfo.hpp"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <set>

namespace perlin {
    void ModHost::RegisterClientAccess() {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;

        scope.Register(Op::ClientFormGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::ClientFormState out;
            if (!modLive || !deps.readForm || !deps.readForm(out))
                return Status::Unavailable;
            w.write(out);
            return Status::Ok;
        });
        scope.Register(Op::ClientFormChoose, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientFormChooseRequest>();
            if (!r.Ok() || r.Remaining() || !q.token || q.row < -1)
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !deps.chooseForm)
                return Status::Unavailable;
            return deps.chooseForm(q.token, q.row) ? Status::Ok : Status::Failed;
        });
        scope.Register(Op::ClientBookGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::ClientBookState out;
            if (!modLive || !deps.readBook || !deps.readBook(out))
                return Status::Unavailable;
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ClientSessionGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto& c = modLive->Connection();
            auto progress = modLive->PackProgress();
            auto border = modLive->WorldBorder();
            auto bounds = border.value_or(std::array<double, 4>{});
            w.write(abi::ClientSessionInfo{
                modLive->gameEdition() == SessionEdition::Java, c.Protocol(), c.gameVersion,
                modLive->ServerBrand(), c.InGame(), modLive->Observers().replayMode, modLive->WatchedActor(),
                modLive->ServerUi().HiddenHud(), modLive->CanUseOffhand(),
                modLive->ServerAuthoritativeBlockBreaking(), border.has_value(), bounds[0], bounds[1],
                bounds[2], bounds[3], progress.total, progress.done, progress.bytes, progress.bytesTotal});
            return Status::Ok;
        });

        scope.Register(Op::ClientWaypoints, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            abi::ClientWaypointsResponse out;
            for (const auto& v : modLive->ServerUi().LocatorWaypoints())
                out.entries.push_back({{v.id.begin(), v.id.end()},
                                       v.visible,
                                       v.hasPosition,
                                       v.x,
                                       v.y,
                                       v.z,
                                       v.dimension,
                                       v.hasColor,
                                       v.color,
                                       v.hasActor,
                                       v.actorId});
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ClientCommandResult, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto result = modLive->ServerUi().LastCommandResult();
            w.write(abi::ClientCommandResultResponse{result.received, result.success, result.output});
            return Status::Ok;
        });

        scope.Register(Op::ClientMapRead, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ClientMapReadRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto* map = modLive->ServerUi().Map(q.id);
            if (!map)
                return Status::NotFound;
            if (map->pixels.size() > (1u << 20))
                return Status::Unavailable;
            w.write(
                abi::ClientMapReadResponse{map->width, map->height, map->locked, map->revision, map->pixels});
            return Status::Ok;
        });

        scope.Register(Op::ClientMapRequest, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientMapRequestRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (modLive->gameEdition() != SessionEdition::Bedrock)
                return Status::Unavailable;
            modLive->RequestMapIfMissing(q.id);
            return Status::Ok;
        });

        scope.Register(Op::ClientChunkStatus, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ClientChunkStatusRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (q.x < -1875000 || q.x > 1875000 || q.z < -1875000 || q.z > 1875000)
                return Status::BadArguments;
            w.write(
                abi::ClientChunkStatusResponse{modLive->ColumnSettled(q.x, q.z), modLive->ChunkWorkIdle()});
            return Status::Ok;
        });

        scope.Register(Op::ClientHeldState, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ClientHeldStateRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (q.enchantment < 0 || q.enchantment > 65535)
                return Status::BadArguments;
            w.write(abi::ClientHeldStateResponse{
                modLive->HeldItemUseOnCooldown(), modLive->HeldItemIsChargedCrossbow(),
                modLive->HeldItemEnchantLevel(q.enchantment), modLive->Carried().useOffhand,
                modLive->Carried().attackOffhand});
            return Status::Ok;
        });

        scope.Register(Op::ClientContainerGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto& carried = modLive->Carried();
            const auto& v = carried.inventory;
            const auto furnace = modLive->Inventory().Furnace();
            abi::ClientContainer out;
            out.open = carried.window.open;
            out.workbench = carried.window.workbenchOpen;
            out.chest = v.chestOpen;
            out.horse = v.horseOpen;
            out.virtualContainer = v.virtualContainer;
            out.busy = modLive->Inventory().Busy();
            out.needsStandstill = modLive->Inventory().NeedsStandstill();
            out.title = v.chestTitle;
            out.customName = v.chestCustomName;
            out.furnaceKind = v.furnaceKind;
            out.cook = furnace.cook;
            out.burn = furnace.burn;
            out.horseEntity = v.horseEntity;
            for (const auto& s : v.craft)
                out.craft.push_back(mods::ToItem(s));
            out.output = mods::ToItem(v.output);
            for (const auto& s : v.work)
                out.work.push_back(mods::ToItem(s));
            for (int i = 0; i < mods::HorseSize(v); ++i)
                out.horseItems.push_back(mods::ToItem(v.horse[i]));
            for (int i = 0; i < mods::ChestSize(v); ++i)
                out.chestItems.push_back(mods::ToItem(v.chest[i]));
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ClientRecipes, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ClientRecipesRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            if (q.side != 2 && q.side != 3)
                return Status::BadArguments;
            abi::ClientRecipesResponse out;
            for (const auto& recipe : modLive->GetRecipes(q.side))
                out.entries.push_back({recipe.index, recipe.craftable, mods::ToItem(recipe.out)});
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ClientCreativeList, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::ClientCreativeListRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive)
                return Status::Unavailable;
            const auto& catalog = modLive->Carried().creative;
            if (q.limit == 0 || q.limit > 256 || q.offset > catalog.items.size())
                return Status::BadArguments;
            abi::ClientCreativeListResponse out;
            out.version = catalog.version;
            out.total = static_cast<uint32_t>(catalog.items.size());
            for (size_t i = q.offset; i < catalog.items.size() && out.entries.size() < q.limit; ++i) {
                const auto& entry = catalog.items[i];
                out.entries.push_back({entry.entryId, entry.group, mods::ToItem(entry.info)});
            }
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ClientFillRecipe, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientFillRecipeRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            const auto recipes = modLive->GetRecipes(modLive->Carried().window.workbenchOpen ? 3 : 2);
            if (q.index < 0 || std::ranges::none_of(
                                   recipes,
                                   [&](const auto& v) {
                                       return v.index == q.index && v.craftable;
                                   }))
                return Status::NotFound;
            modLive->Inventory().FillRecipe(q.index);
            return Status::Ok;
        });

        scope.Register(Op::ClientHotbarKey, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientHotbarKeyRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (!mods::ValidSlot(modLive->Carried().inventory, q.slot))
                return Status::BadArguments;
            if (q.hotbar < 0 || q.hotbar >= 9)
                return Status::BadArguments;
            modLive->Inventory().HotbarKey(q.slot, q.hotbar);
            return Status::Ok;
        });

        scope.Register(Op::ClientSwapOffhand, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientSwapOffhandRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (!modLive->CanUseOffhand())
                return Status::Unavailable;
            if (q.slot == -1)
                modLive->Inventory().SwapOffhand();
            else {
                if (!mods::ValidSlot(modLive->Carried().inventory, q.slot))
                    return Status::BadArguments;
                modLive->Inventory().SwapOffhand(q.slot);
            }
            return Status::Ok;
        });

        scope.Register(Op::ClientSpread, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientSpreadRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (q.slots.empty() || q.slots.size() > 256)
                return Status::BadArguments;
            std::bitset<inventory::kTotal> used;
            std::vector<int> slots;
            for (int slot : q.slots) {
                if (!mods::ValidSlot(modLive->Carried().inventory, slot) || used.test(slot) ||
                    slot == inventory::kCursor || slot == inventory::kOutput)
                    return Status::BadArguments;
                used.set(slot);
                slots.push_back(slot);
            }
            modLive->Inventory().Spread(slots, q.right ? 1 : 0);
            return Status::Ok;
        });

        scope.Register(Op::ClientDropSlot, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientDropSlotRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (!mods::ValidSlot(modLive->Carried().inventory, q.slot))
                return Status::BadArguments;
            modLive->Inventory().DropSlot(q.slot, q.whole);
            return Status::Ok;
        });

        scope.Register(Op::ClientDropCursor, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientDropCursorRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            modLive->Inventory().DropCursor(q.whole);
            return Status::Ok;
        });

        scope.Register(Op::ClientOpenMount, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            return modLive->Inventory().OpenMount() ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientCreativeClone, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientCreativeCloneRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (!mods::ValidSlot(modLive->Carried().inventory, q.slot))
                return Status::BadArguments;
            if (static_cast<int>(modLive->GameType()) != 1)
                return Status::Denied;
            modLive->Inventory().CreativeClone(q.slot);
            return Status::Ok;
        });

        scope.Register(Op::ClientCreativeTake, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientCreativeTakeRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (static_cast<int>(modLive->GameType()) != 1)
                return Status::Denied;
            if (q.mode < 0 || q.mode > 2 ||
                std::ranges::none_of(modLive->Carried().creative.items, [&](const auto& item) {
                    return item.entryId == q.entryId;
                }))
                return Status::BadArguments;
            modLive->Inventory().CreativeTake(q.entryId, q.mode);
            return Status::Ok;
        });

        scope.Register(Op::ClientReleaseItem, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            const float eye[3] = {deps.camera.x, deps.camera.y, deps.camera.z};
            return modLive->Actions().SendReleaseItem(eye) ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientLeaveVehicle, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            return modLive->Actions().SendLeaveVehicle() ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientStopSleeping, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            return modLive->Actions().StopSleeping() ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientPickBlock, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientPickBlockRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            return modLive->Actions().SendPickBlock(q.x, q.y, q.z) ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientPickEntity, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientPickEntityRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            return modLive->Actions().SendPickEntity(q.actor) ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientOpenHeldBook, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            return modLive->OpenHeldBook() ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientSignWrite, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientSignWriteRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            if (q.text.size() > 1536 || q.text.find('\0') != std::string::npos ||
                std::ranges::count(q.text, '\n') > 3)
                return Status::BadArguments;
            return modLive->SendSignText(q.x, q.y, q.z, q.front, q.text) ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::ClientBindings, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::ClientBindingsResponse out;
            for (size_t i = 0; i < kActionCount; ++i) {
                const auto action = static_cast<Action>(i);
                out.entries.push_back({ActionId(action), deps.options.GetKey(action).Serialize(),
                                       deps.options.GetPadKey(action).Serialize(),
                                       deps.inputManager.IsDown(action)});
            }
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ClientBind, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientBindRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (q.binding.size() > 128 || q.action.empty())
                return Status::BadArguments;
            const Binding binding = q.binding.empty() ? Binding{} : Binding::Parse(q.binding);
            if (binding.Serialize() != q.binding ||
                (!q.binding.empty() && (binding.device == Binding::Device::None ||
                                        (binding.device == Binding::Device::Gamepad) != q.gamepad)))
                return Status::BadArguments;
            for (size_t i = 0; i < kActionCount; ++i) {
                const auto action = static_cast<Action>(i);
                if (q.action != ActionId(action))
                    continue;
                if (q.gamepad)
                    deps.options.SetPadKey(action, binding);
                else
                    deps.options.SetKey(action, binding);
                if (!saveOptionsAt)
                    saveOptionsAt = Clock::now() + std::chrono::seconds(1);
                return Status::Ok;
            }
            return Status::NotFound;
        });

        scope.Register(Op::ClientEmotes, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::ClientEmotesResponse out;
            out.available = modLive && modLive->CanPlayEmotes();
            for (const auto& clip : emotes::kCatalog)
                out.entries.push_back({std::string(clip.key), std::string(clip.name), clip.ticks});
            out.slots = emotes::SavePages(deps.options.emotePages);
            out.slots.resize(emotes::kPageCount * 8);
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::ClientEmotePlay, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientEmotePlayRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!modLive || modLive->Observers().replayMode || !modLive->Connection().InGame())
                return Status::Unavailable;
            const auto it = std::ranges::find(emotes::kCatalog, q.key, &emotes::Clip::key);
            if (it == emotes::kCatalog.end())
                return Status::NotFound;
            if (!modLive->CanPlayEmotes())
                return Status::Unavailable;
            modLive->PlayEmote(it->id);
            return Status::Ok;
        });

        scope.Register(Op::ClientEmoteAssign, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientEmoteAssignRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            const auto it = std::ranges::find(emotes::kCatalog, q.key, &emotes::Clip::key);
            if (q.page >= deps.options.emotePages.size() || q.slot >= 8)
                return Status::BadArguments;
            if (!q.key.empty() && it == emotes::kCatalog.end())
                return Status::NotFound;
            auto& page = deps.options.emotePages[q.page];
            const auto id = q.key.empty() ? emotes::Id::None : it->id;
            if (id != emotes::Id::None)
                std::ranges::replace(page, id, emotes::Id::None);
            page[q.slot] = id;
            if (!saveOptionsAt)
                saveOptionsAt = Clock::now() + std::chrono::seconds(1);
            return Status::Ok;
        });

        scope.Register(Op::ClientAnimationGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            const bool bedrock = deps.options.BedrockAnimations();
            w.write(abi::ClientAnimationGetResponse{bedrock, anim::ClassicFirstPerson(bedrock),
                                                    anim::ClassicThirdPerson(bedrock)});
            return Status::Ok;
        });

        scope.Register(Op::ClientPackOptionsGet, [this](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!deps.packChoices)
                return Status::Unavailable;
            abi::ClientPackOptionsGetResponse out;
            const auto memory = sysinfo::TotalMemory();
            for (const auto& pack : deps.texturePack.Options()) {
                auto& row = out.packs.emplace_back();
                row.id = pack.id;
                row.chosen = deps.packChoices->ChosenSubpack(pack, memory);
                for (const auto& variant : pack.subpacks)
                    row.variants.push_back({variant.folder, variant.name, variant.memoryTier});
                for (const auto& setting : pack.settings) {
                    auto& field = row.fields.emplace_back();
                    field.key = setting.name;
                    field.label = setting.text;
                    field.kind = static_cast<uint32_t>(setting.kind);
                    field.low = setting.min;
                    field.high = setting.max;
                    field.step = setting.step;
                    for (const auto& option : setting.options) {
                        field.names.push_back(option.name);
                        field.labels.push_back(option.text);
                    }
                    auto value = deps.packChoices->Value(pack, setting);
                    if (auto v = std::get_if<float>(&value))
                        field.number = *v;
                    if (auto v = std::get_if<bool>(&value))
                        field.enabled = *v;
                    if (auto v = std::get_if<std::vector<std::string>>(&value))
                        field.selected = *v;
                }
            }
            w.write(out);
            return Status::Ok;
        });

        // Only commit a manifest-validated edit after the preference file is saved.
        const auto changePack = [this](const std::string& id, auto edit) {
            if (!deps.packChoices || !deps.packChanged)
                return Status::Unavailable;
            const auto packs = deps.texturePack.Options();
            const auto it = std::ranges::find(packs, id, &PackOptions::id);
            if (it == packs.end())
                return Status::NotFound;
            auto next = *deps.packChoices;
            auto result = edit(next, *it);
            if (result != Status::Ok)
                return result;
            const auto memory = sysinfo::TotalMemory();
            const bool reopen =
                next.ChosenSubpack(*it, memory) != deps.packChoices->ChosenSubpack(*it, memory);
            if (!next.Save())
                return Status::Failed;
            *deps.packChoices = std::move(next);
            deps.packChanged(reopen);
            return Status::Ok;
        };

        scope.Register(Op::ClientSubpackSet, [changePack](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientSubpackSetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            return changePack(q.pack, [&](PackChoices& next, const PackOptions& pack) {
                const auto it = std::ranges::find(pack.subpacks, q.folder, &Subpack::folder);
                if (it == pack.subpacks.end())
                    return Status::NotFound;
                next.ChooseSubpack(pack, static_cast<int>(it - pack.subpacks.begin()));
                return Status::Ok;
            });
        });

        scope.Register(Op::ClientPackFieldSet, [changePack](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientPackFieldSetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            return changePack(q.pack, [&](PackChoices& next, const PackOptions& pack) {
                const auto it = std::ranges::find(pack.settings, q.key, &PackSetting::name);
                if (it == pack.settings.end())
                    return Status::NotFound;
                using Kind = PackSetting::Kind;
                switch (it->kind) {
                case Kind::Label:
                    return Status::Denied;
                case Kind::Toggle:
                    next.Set(pack, *it, q.enabled);
                    break;
                case Kind::Slider: {
                    if (!std::isfinite(q.number) || q.number < it->min || q.number > it->max)
                        return Status::BadArguments;
                    float number = q.number;
                    if (it->step > 0)
                        number = it->min + std::round((number - it->min) / it->step) * it->step;
                    if (!std::isfinite(number))
                        return Status::BadArguments;
                    next.Set(pack, *it, std::clamp(number, it->min, it->max));
                    break;
                }
                case Kind::Dropdown:
                case Kind::Multiselect: {
                    if (q.selected.size() > it->options.size() ||
                        (it->kind == Kind::Dropdown && q.selected.size() != 1))
                        return Status::BadArguments;
                    std::set<std::string> unique;
                    for (const auto& name : q.selected)
                        if (!unique.insert(name).second ||
                            std::ranges::find(it->options, name, &PackSetting::Option::name) ==
                                it->options.end())
                            return Status::BadArguments;
                    next.Set(pack, *it, q.selected);
                    break;
                }
                }
                return Status::Ok;
            });
        });

        scope.Register(Op::ClientPackReset, [changePack](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::ClientPackResetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            return changePack(q.pack, [](PackChoices& next, const PackOptions& pack) {
                next.Reset(pack);
                return Status::Ok;
            });
        });
    }
}
