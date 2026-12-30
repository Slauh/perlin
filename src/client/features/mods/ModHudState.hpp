#pragma once

#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModHudLogic.hpp"
#include "client/features/mods/PluginFont.hpp"
#include "client/systems/text/McFont.hpp"
#include "client/ui/UiBackend.hpp"
#include "client/ui/draw/LayerLook.hpp"

namespace perlin {
    // The HudElement that a renderer of the HUD stands for, or -1.
    int HudElementOf(std::string_view renderer);

    struct ModHost::ModHudState {
        std::mutex mutex; // never held while a plugin runs

        struct ChatSnapshot {
            std::vector<ui::ChatLog::MessageView> lines;
            mods::hud_logic::ChatPlace place;
            int width = 320, unfocused = 10;
            uint64_t tick = 0;
            std::string input;
            int caret = 0, selection = 0;
        };
        ChatSnapshot chat;
        uint64_t chatRevision = 0, chatSerial = 0;
        bool chatFollowed = false;
        std::set<uint64_t> chatPending; // shown, but not in the snapshot yet
        std::map<uint64_t, std::string> chatOwners;
        std::map<std::string, std::vector<abi::ChatLineStyle>> chatStyles;
        bool chatStylesChanged = false;
        std::string offersOwner;
        bool offersDropped = false;
        bool inputWasOpen = false;
        std::string lastInput;
        size_t lastCaret = 0;

        struct Command {
            std::string plugin;
            std::vector<abi::CommandForm> forms;
        };
        std::map<std::string, Command> commands;
        struct Question {
            std::string plugin, before;
        };
        std::map<uint64_t, Question> questions;
        uint64_t nextQuestion = 0;

        bool HasLine(uint64_t id) const {
            return chatPending.contains(id) ||
                   std::ranges::find(chat.lines, id, &ui::ChatLog::MessageView::id) != chat.lines.end();
        }

        template <class T> struct Leased {
            T value;
            mods::hud_logic::TimePoint until;
        };
        std::map<std::string, std::vector<abi::HudControl>> controls;
        std::map<std::string, std::map<std::string, Leased<std::string>>> texts;
        std::map<std::string, std::map<std::string, Leased<ui::HudBarView>>> bars;
        std::map<std::string, Leased<ui::HudHotbarView>> hotbars;
        std::map<std::string, ui::HudScoreboardView> scoreboards;
        std::map<std::string, ui::HudTabView> tabs;
        bool viewsChanged = false;
        mods::hud_logic::TimePoint viewsUntil = mods::hud_logic::TimePoint::max();
        struct ActionBar {
            std::string plugin, text;
            mods::hud_logic::TimePoint since, until;
            bool background = false;
            uint32_t serial = 0, entrance = 0;
        };
        ActionBar actionBar;
        struct LocalBar {
            std::string plugin, id, title;
            float progress = 0;
            int color = 0, overlay = 0;
        };
        std::vector<LocalBar> localBars;
        std::vector<abi::HudControlInfo> seen;
        std::set<std::string> recorders;
        bool seenReady = false;
        uint64_t seenVersion = 0;
        std::map<int64_t, std::pair<std::string, float>> serverBars;
        std::shared_ptr<const session::ScoreboardView> serverBoard;

        // Text and items that the client draws for plugins. The keys are "<plugin>/<layer>".
        struct HostedLayer {
            std::string plugin, key;
            int32_t z = 0;
            uint64_t version = 0;
            std::vector<uint8_t> wire; // as it was sent, to know a repeat
            std::vector<abi::GameTextRun> runs;
            std::vector<abi::ItemIconRequest> icons;
        };
        using HostedLayers = std::map<std::string, std::shared_ptr<const HostedLayer>>;
        HostedLayers texts2d, icons2d;
        ui::draw::LayerLooks looks;
        bool looksChanged = false;
        uint64_t hostedRevision = 0;
        struct FontPage {
            uint32_t texture = 0, version = 0;
            uint64_t serial = 0;
        };
        struct Font {
            std::shared_ptr<mods::PluginFont> font;
            uint64_t serial = 0;
            std::vector<FontPage> pages;
        };
        std::map<std::string, std::map<std::string, Font>> fonts;
        uint64_t fontSerial = 0;
        std::shared_ptr<ui::McFont> textFont;
        uint32_t textFontRevision = 0;
        struct GameFont {
            uint32_t texture = 0, version = 0, revision = 0;
        };
        std::map<std::string, GameFont> gameFonts;
        struct PackTexture {
            uint64_t digest = 0;
            abi::PackTextureUseResponse answer;
        };
        std::map<std::string, std::map<std::string, PackTexture>> packTextures;
        std::map<uint64_t, std::string> captures;
        uint64_t captureSerial = 0;

        // Main thread only.
        ui::UiBackend* overlay = nullptr;
        struct Hosted {
            std::string id;
            std::shared_ptr<const HostedLayer> layer;
        };
        std::vector<Hosted> hosted; // by z
        std::set<std::string> hostedIds, lookNames;
        uint64_t hostedSeen = 0, packGeneration = 0;

        void SetupLayers(ModHost& host);
        void PumpLayers(ModHost& host);
        void DropLayers(const std::string& plugin);
        const ui::McFont& TextFont();
        Font* FindFont(const std::string& plugin, const std::string& name);
        void ShareFont(ModHost& host, const std::string& plugin, const std::string& name);
        bool PublishLooks();
        void RefreshHosted();
        void DrawHosted(ModHost& host, size_t& at, int64_t below, bool hudBand);
        void DrawFontRuns(ModHost& host, const HostedLayer& layer, const ui::draw::LayerLook* look,
                          UiLayer band);

        void SetupView(ModHost& host);
        void PumpView(ModHost& host, GameSession* live);
        void DropView(const std::string& plugin);
        void PublishView();
        void PublishSeen();
        void RaiseServerEvents(ModHost& host, GameSession* live);
        void ApplyHud(ui::HudState& s);

        void SetupChat(ModHost& host);
        void PumpChat(ModHost& host, GameSession* live);
        void PublishChat(ModHost& host);
        void RaiseChatEvents(ModHost& host);
        void DropChat(const std::string& plugin);
        std::vector<std::vector<ui::CommandParam>> Forms(const mods::PluginCommand& command,
                                                         GameSession* live);
    };
}
