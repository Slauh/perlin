#include "client/features/mods/ModSystemState.hpp"

namespace perlin::mods {
    using abi::Op;
    using abi::Status;

    void SetupSystemOptions(ModHost& host) {
        host.scope.Register(Op::OptionInfoGet, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            if (!NoArguments(r))
                return Status::BadArguments;
            Options defaults;
            std::map<std::string, std::string> fallbacks;
            for (const OptionAccess& option : OptionTable(defaults))
                fallbacks.emplace(option.key, option.get());
            abi::OptionInfoGetResponse out;
            for (OptionAccess& option : OptionTable(host.deps.options))
                out.options.push_back({option.key, OptionLabel(option.key),
                                       option.set ? option.kind : abi::SettingKind::Label, option.low,
                                       option.high, option.step, std::move(option.choices), option.get(),
                                       fallbacks[option.key]});
            w.write(out);
            return Status::Ok;
        });

        host.scope.Register(Op::OptionOverride, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::OptionOverrideRequest>();
            if (!NoArguments(r) || q.key.empty() || q.ticks < 0)
                return Status::BadArguments;
            auto& state = *host.systemArea;
            std::lock_guard lock(state.mutex);
            const Status status =
                state.overrides.Set(host.deps.options, ctx.plugin, q.key, q.value, LeaseEnd(q.ticks));
            // Whoever saves the options meanwhile has to save the ones of the player.
            if (!state.overrides.Empty() && !host.deps.options.restoreOwn)
                host.deps.options.restoreOwn = [area = host.systemArea](Options& copy) {
                    std::lock_guard held(area->mutex);
                    area->overrides.RestoreOwn(copy);
                };
            return status;
        });
    }

    void PumpSystemOptions(ModHost& host) {
        auto& state = *host.systemArea;
        {
            std::lock_guard lock(state.mutex);
            state.overrides.Expire(host.deps.options, OverrideNow());
            if (state.overrides.Empty() && host.deps.options.restoreOwn)
                host.deps.options.restoreOwn = nullptr;
        }
        if (!host.deps.manager.Wants(abi::Event::OptionChanged)) {
            state.optionValues.clear();
            return;
        }
        const auto now = ModHost::Clock::now();
        if (now < state.nextOptionCheck)
            return;
        state.nextOptionCheck = now + std::chrono::milliseconds(100);
        const bool first = state.optionValues.empty();
        std::vector<abi::EventOptionChanged> changes;
        for (const OptionAccess& option : OptionTable(host.deps.options)) {
            std::string value = option.get();
            const auto [known, added] = state.optionValues.try_emplace(option.key, value);
            if (added || known->second == value)
                continue;
            changes.push_back({option.key, known->second, value});
            known->second = std::move(value);
        }
        if (first)
            return;
        for (const auto& change : changes) {
            abi::Writer w;
            w.write(change);
            host.deps.manager.Dispatch(abi::Event::OptionChanged, w);
        }
    }
}
