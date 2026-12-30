#include "client/features/mods/LocalForms.hpp"
#include "client/features/mods/ModHost.hpp"

namespace perlin {
    namespace {
        constexpr size_t kMaxLocalForms = 16; // of one plugin at the same time
        constexpr size_t kMaxLocalFormText = 1u << 20;

        std::string FormIcon(const abi::Item& item) {
            ui::HudItem stack;
            stack.name = item.name.find(':') == std::string::npos ? "minecraft:" + item.name : item.name;
            stack.count = std::max(1, item.count);
            stack.aux = item.aux;
            return stack.Key();
        }
    }

    void ModHost::PumpModForms(GameSession* live) {
        std::vector<std::pair<std::string, abi::EventLocalForm>> answers;
        {
            std::lock_guard lock(modMutex);
            if (modForms.session != live) {
                for (const auto& [id, form] : modForms.open)
                    answers.emplace_back(form.plugin, mods::LocalFormAnswer(form.form, nullptr));
                modForms.open.clear();
                modForms.session = live;
            }
            session::LocalFormAnswer answer;
            while (live && live->ServerUi().TakeLocalAnswer(answer)) {
                const auto form = modForms.open.extract(answer.id);
                if (form)
                    answers.emplace_back(
                        form.mapped().plugin,
                        mods::LocalFormAnswer(form.mapped().form, answer.json ? &*answer.json : nullptr));
            }
        }
        for (const auto& [plugin, event] : answers) {
            abi::Writer payload;
            payload.write(event);
            deps.manager.DispatchTo(plugin, abi::Event::LocalFormAnswer, payload);
        }
    }

    void ModHost::DropModForms(const std::string& plugin) {
        std::lock_guard lock(modMutex);
        std::erase_if(modForms.open, [&](const auto& entry) {
            if (entry.second.plugin != plugin)
                return false;
            // A plugin can also stop on its own thread.
            scope.PostMain([this, live = modForms.session, id = entry.first] {
                if (live && modLive == live)
                    live->ServerUi().CloseLocalForm(id);
            });
            return true;
        });
    }

    bool ModHost::DispatchFormShown(uint64_t token, uint32_t id, uint32_t kind, const std::string& title) {
        if (!deps.manager.Wants(abi::Event::FormShown))
            return false;
        abi::Writer payload;
        payload.write(abi::EventFormShown{token, id, kind, title});
        return deps.manager.Dispatch(abi::Event::FormShown, payload, 20.0);
    }

    void ModHost::SetupModForms() {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;

        // Takes the form with this name away from the plugin, so that it raises no answer.
        const auto forget = [this](const std::string& plugin, const std::string& name) {
            const auto it = std::ranges::find_if(modForms.open, [&](const auto& entry) {
                return entry.second.plugin == plugin && entry.second.form.id == name;
            });
            if (it == modForms.open.end())
                return uint32_t{0};
            const uint32_t id = it->first;
            modForms.open.erase(it);
            return id;
        };

        scope.Register(Op::LocalFormShow, [this, forget](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::LocalFormShowRequest>();
            if (!r.Ok() || !mods::ValidLocalForm(in.form))
                return Status::BadArguments;
            if (!modLive || !modLive->Connection().InGame() || modLive->Observers().replayMode)
                return Status::Unavailable;
            std::string json = mods::LocalFormJson(in.form, FormIcon);
            if (json.size() > kMaxLocalFormText)
                return Status::BadArguments;
            std::lock_guard lock(modMutex);
            if (modForms.session != modLive)
                return Status::Unavailable;
            const uint32_t old = forget(ctx.plugin, in.form.id);
            if (std::ranges::count_if(modForms.open, [&](const auto& entry) {
                    return entry.second.plugin == ctx.plugin;
                }) >= static_cast<long>(kMaxLocalForms))
                return Status::Failed;
            const uint32_t id = session::ServerUiState::kFirstLocalForm + (modForms.serial++ & 0x0FFFFFFFu);
            modForms.open[id] = {ctx.plugin, std::move(in.form)};
            scope.PostMain([this, live = modLive, old, id, json = std::move(json)]() mutable {
                if (modLive != live)
                    return;
                if (old)
                    live->ServerUi().CloseLocalForm(old);
                live->ServerUi().OpenLocalForm(id, std::move(json));
            });
            return Status::Ok;
        });

        scope.Register(Op::LocalFormClose, [this, forget](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::LocalFormCloseRequest>();
            if (!r.Ok())
                return Status::BadArguments;
            std::lock_guard lock(modMutex);
            const uint32_t id = forget(ctx.plugin, in.id);
            if (!id)
                return Status::NotFound;
            scope.PostMain([this, live = modLive, id] {
                if (live && modLive == live)
                    live->ServerUi().CloseLocalForm(id);
            });
            return Status::Ok;
        });

        for (const Op op : {Op::FormButtonsGet, Op::FormTextSet})
            scope.Register(op, [this, op](CallContext&, abi::Reader& r, abi::Writer& w) {
                return deps.applicationOp ? deps.applicationOp(op, r, w) : Status::Unavailable;
            });
    }
}
