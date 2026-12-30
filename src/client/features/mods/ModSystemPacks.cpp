#include "client/features/mods/ModSystemState.hpp"
#include "client/systems/mods/ModSupport.hpp"
#include "client/systems/resources/PackSettings.hpp"
#include "client/systems/resources/TexturePack.hpp"
#include "util/SystemInfo.hpp"

namespace perlin::mods {
    using abi::Op;
    using abi::Status;

    void SetupSystemPacks(ModHost& host) {
        host.systemArea->packs = std::make_shared<PackCatalog>();
        const auto find = [&host](const std::string& id) -> std::optional<PackCatalog::Pack> {
            for (auto& pack : PackCatalog::List(host.deps.options.texturePacks, true))
                if (pack.id == id)
                    return std::move(pack);
            return std::nullopt;
        };

        host.scope.Register(Op::PackDetailsGet, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::PackDetailsGetRequest>();
            if (!NoArguments(r))
                return Status::BadArguments;
            auto& catalog = *host.systemArea->packs;
            abi::PackDetailsGetResponse out;
            for (const auto& pack : PackCatalog::List(host.deps.options.texturePacks, q.installed)) {
                const PackMeta meta = catalog.Meta(pack, host.deps.options.language);
                std::string subpack;
                if (host.deps.packChoices) {
                    const int chosen =
                        host.deps.packChoices->ChosenSubpack(meta.options, sysinfo::TotalMemory());
                    if (chosen >= 0 && static_cast<size_t>(chosen) < meta.options.subpacks.size())
                        subpack = meta.options.subpacks[static_cast<size_t>(chosen)].folder;
                }
                out.packs.push_back({pack.id, meta.name, meta.description, meta.version, meta.uuid, subpack,
                                     pack.active, pack.server, meta.hasIcon, catalog.Bytes(pack)});
            }
            w.write(out);
            return Status::Ok;
        });

        host.scope.Register(Op::PackIconGet, [&host, find](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::PackIconGetRequest>();
            if (!NoArguments(r) || q.id.empty())
                return Status::BadArguments;
            const auto pack = find(q.id);
            if (!pack)
                return Status::NotFound;
            const PackMeta meta = host.systemArea->packs->Meta(*pack, host.deps.options.language);
            abi::PixelImage out;
            if (meta.hasIcon)
                out = {meta.icon.width, meta.icon.height, meta.icon.pixels};
            w.write(out);
            return Status::Ok;
        });

        host.scope.Register(Op::PackFileRead, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::PackFileReadRequest>();
            std::filesystem::path relative;
            if (!NoArguments(r) || q.path.empty() || !support::SafeRelative(q.path, relative))
                return Status::BadArguments;
            const std::string& samples = host.deps.options.bedrockSamplesDir;
            auto file = PackCatalog::Read(host.deps.texturePack, q.path,
                                          samples.empty() ? samples : samples + "/repo/resource_pack");
            abi::PackFileReadResponse out;
            if (file)
                out = {true, std::move(file->pack), std::move(file->data)};
            w.write(out);
            return Status::Ok;
        });

        host.scope.Register(Op::PackScreenOpen, [&host, find](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::PackScreenOpenRequest>();
            if (!NoArguments(r) || q.pack.empty())
                return Status::BadArguments;
            const auto pack = find(q.pack);
            if (!pack || pack->server)
                return Status::NotFound;
            // Without settings there is no page to show.
            if (!host.modLive || !host.deps.packChoices ||
                !host.systemArea->packs->Meta(*pack, host.deps.options.language).options.Adjustable())
                return Status::Unavailable;
            host.scope.PostMain([&host, id = q.pack] {
                host.deps.uiRequest.openView = pause_view::kOptions;
                host.deps.uiRequest.openPage = options_page::kPackSettings;
                host.deps.uiRequest.settingsFor = id;
            });
            return Status::Ok;
        });
    }
}
