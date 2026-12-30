#pragma once
#include "client/systems/hud/HudState.hpp"
#include "client/ui/UiLayout.hpp"

namespace perlin::ui {
    // Keep reads for the lifetime of the evaluated tree. An incremental pass can
    // reuse a control without asking the host for its bindings again.
    struct HudBindingReads {
        bool sidebarTitle = false, playerNames = false, scores = false;
        bool bossNames = false, bossProgress = false;
        bool chat = false, helper = false;
        bool operator==(const HudBindingReads&) const = default;
    };

    class HudData final : public UiData {
    public:
        explicit HudData(const HudState& state) : s(state) {}

        bool Global(const std::string& name, json::Value& out) const override;
        int CollectionSize(const std::string& collection) const override;
        bool CollectionValue(const std::string& collection, int index, const std::string& binding,
                             json::Value& out) const override;
        std::vector<FactoryItem> Factory(const std::string& name) const override;
        const HudBindingReads& Reads() const {
            return reads;
        }
        void ResetReads() {
            reads = {};
        }

    private:
        const HudState& s;
        mutable HudBindingReads reads;
    };

    void PrepareHudBindings(Node& node);
    // Leaves out what stands in the panels of the HUD that are hidden, and returns how many can be.
    size_t DeferHiddenPanels(Node& root);
    Vars EngineRootVariables();
    // Bedrock fills $container_title with the container's raw name: there is no title binding.
    Vars ChestTitleVariables(const std::string& title);

    struct HudSignatures {
        uint64_t layout = 0;
        uint64_t scene = 0;
    };
    HudSignatures ComputeHudSignatures(const HudState& s, const HudBindingReads* reads = nullptr);
    inline uint64_t HudSignature(const HudState& s) {
        return ComputeHudSignatures(s).scene;
    }
}
