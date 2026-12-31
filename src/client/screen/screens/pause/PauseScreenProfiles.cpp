#include "client/screen/screens/ScreenInternal.hpp"
#include "client/screen/screens/pause/PauseFrame.hpp"
#include "client/systems/config/Profiles.hpp"
#include "client/systems/resources/BundledShaderPack.hpp"
#include "client/ui/TextFieldRuns.hpp"
#include "options/OptionsModel.hpp"
#include "util/FileName.hpp"
#include "util/PackPath.hpp"

#include <algorithm>
#include <filesystem>

namespace perlin::screen {
    using settings::Page;

    namespace {
        std::vector<std::string> InstalledMods(const mods::ModManager& manager) {
            std::vector<std::string> names;
            for (const auto& mod : manager.List())
                names.push_back(mod.name);
            return names;
        }

        // Leaves out the packs that are gone, and names them.
        std::string DropMissingPacks(Options& loaded, const Options& current) {
            const auto installed = [](const char* folder, const std::string& name) {
                std::error_code ec;
                return std::filesystem::exists(
                    std::filesystem::path(paths::DataDir()) / folder / paths::PackPath(name), ec);
            };
            std::string missing;
            const auto miss = [&missing](const std::string& name) {
                missing += (missing.empty() ? "" : ", ") + name;
            };
            std::erase_if(loaded.texturePacks, [&](const std::string& name) {
                if (installed("texturepacks", name))
                    return false;
                miss(name);
                return true;
            });
            if (!loaded.shaderPack.empty() && !IsBundledName(loaded.shaderPack) &&
                !installed("shaderpacks", loaded.shaderPack)) {
                miss(loaded.shaderPack);
                loaded.shaderPack = current.shaderPack;
                loaded.shaderSettings = current.shaderSettings;
            }
            return missing;
        }
    }

    // The settings as the panel shows them, with what still waits for Apply.
    Options PauseScreen::ShownOptions() const {
        Options shown = services.options;
        auto limits = panel.pendingLimits;
        limits.Apply(shown.vsync, shown.maxFps, shown.backgroundFps);
        shown.renderDistance = panel.pendingRenderDistance.value_or(shown.renderDistance);
        shown.texturePacks = panel.pendingResources;
        shown.disabledMods = panel.pendingMods.value_or(shown.disabledMods);
        if (shown.shaderPack != panel.pendingShader) {
            shown.shaderPack = panel.pendingShader;
            const auto kept = shown.inactiveShaderSettings.find(shown.shaderPack);
            shown.shaderSettings =
                kept == shown.inactiveShaderSettings.end() ? std::map<std::string, double>{} : kept->second;
        }
        return shown;
    }

    void PauseScreen::LoadProfile(const std::string& name, PauseFrame& frame) {
        auto& ui = panel.profiles;
        auto loaded = profiles::Load(name, services.options, InstalledMods(services.manager));
        if (!loaded) {
            ui.message = "Could not read \"" + name + "\".";
            return;
        }
        const std::string missing = DropMissingPacks(*loaded, services.options);
        for (const Page page : {Page::Video, Page::Quality, Page::Animations, Page::Particles, Page::Hud,
                                Page::Chat, Page::Mouse, Page::Controller, Page::Touch, Page::Audio,
                                Page::Appearance, Page::Resources, Page::Shaders}) {
            RestorePanelPage(page, *loaded, frame);
            panel.changed.set(static_cast<size_t>(page));
        }
        panel.changed.set(static_cast<size_t>(Page::Profiles));
        panel.pendingMods = loaded->disabledMods;
        panel.typed = true;
        ui.message = "\"" + name + "\" is loaded. Apply keeps it, Undo goes back.";
        if (!missing.empty())
            ui.message += " Not installed: " + missing + ".";
    }

    void PauseScreen::SaveProfile() {
        auto& ui = panel.profiles;
        const std::string name = file::SafeStem(ui.input);
        if (name.empty()) {
            ui.message = "Type a name first.";
            return;
        }
        const bool renaming = !ui.renaming.empty();
        if (std::ranges::contains(ui.names, name) && name != ui.renaming) {
            ui.message = "There is already a profile with this name.";
            return;
        }
        const bool done = renaming ? name == ui.renaming || profiles::Rename(ui.renaming, name)
                                   : profiles::Save(name, ShownOptions(), InstalledMods(services.manager));
        ui.message = !done      ? "Could not save the profile."
                     : renaming ? "Renamed to \"" + name + "\"."
                                : "Saved as \"" + name + "\".";
        ui.StopNaming();
        ui.listed = false;
    }

    void PauseScreen::BuildProfilesPage(OptionsModel& m, PauseFrame& frame) {
        auto& ui = panel.profiles;
        if (!ui.listed) {
            ui.listed = true;
            ui.names = profiles::List();
        }
        if (ui.commit) {
            ui.commit = false;
            SaveProfile();
            if (!ui.listed) {
                ui.listed = true;
                ui.names = profiles::List();
            }
        }
        const auto command = [&m](std::string label, std::string value, std::function<void()> run) {
            m.rows.emplace_back(std::move(label), std::move(value), -1.f,
                                [run = std::move(run)](float, bool click) {
                                    if (click)
                                        run();
                                });
            m.rows.back().action = true;
            m.rows.back().keywords = "profile preset config save load";
        };

        m.Group(Page::Profiles, "Save");
        if (ui.naming) {
            command(ui.renaming.empty() ? "Name" : "New name", ui::TextFieldPlain(ui.input, true), [] {});
            command(ui.renaming.empty() ? "Save the current settings" : "Rename \"" + ui.renaming + "\"",
                    ui.renaming.empty() ? "Save" : "Rename", [&ui] {
                        ui.commit = true;
                    });
            command("Back to the list", "Cancel", [&ui] {
                ui.StopNaming();
                ui.message.clear();
            });
        } else {
            command("Save the current settings", "New Profile", [this, &ui] {
                if (!panel.search.empty())
                    panel.Open(Page::Profiles, optionsUi.scroll);
                panel.focused = false;
                ui.StopNaming();
                ui.naming = true;
                ui.message.clear();
            });
            m.rows.back().description =
                "Keeps settings, controls, packs and the mods that are on. Accounts and skins stay out of it.";
        }
        if (!ui.message.empty())
            m.rows.back().note = ui.message;

        m.Group(Page::Profiles, "Your Profiles");
        if (ui.names.empty())
            m.rows.emplace_back("No profiles yet", "", -1.f, nullptr, false, true);
        for (const auto& name : ui.names) {
            m.rows.emplace_back(name, "Choose...", -1.f, nullptr);
            auto& row = m.rows.back();
            row.action = row.choice = true;
            row.keywords = "profile preset config load";
            using Asked = settings::ProfileUi::Asked;
            if (ui.asked != Asked::Nothing && ui.askedFor == name) {
                const bool remove = ui.asked == Asked::Delete;
                const bool load = ui.asked == Asked::Load;
                row.value = "Sure?";
                row.note = remove ? "This deletes the profile."
                           : load ? "This replaces changes that you did not apply yet."
                                  : "This replaces the profile with the current settings.";
                row.items = {"No", remove ? "Yes, delete" : load ? "Yes, load" : "Yes, replace"};
                row.select = [this, &ui, &frame, name, asked = ui.asked](int i) {
                    ui.asked = Asked::Nothing;
                    if (!i)
                        return;
                    if (asked == Asked::Load)
                        return LoadProfile(name, frame);
                    if (asked == Asked::Delete)
                        ui.message = profiles::Remove(name) ? "Deleted \"" + name + "\"."
                                                            : "Could not delete the profile.";
                    else
                        ui.message = profiles::Save(name, ShownOptions(), InstalledMods(services.manager))
                                         ? "Replaced \"" + name + "\"."
                                         : "Could not save the profile.";
                    ui.listed = false;
                };
                continue;
            }
            row.items = {"Load", "Replace", "Rename", "Delete"};
            row.select = [this, &ui, &frame, name](int i) {
                ui.message.clear();
                ui.StopNaming();
                if (i == 0 && panel.changed.none())
                    return LoadProfile(name, frame);
                if (i == 2) {
                    if (!panel.search.empty())
                        panel.Open(Page::Profiles, optionsUi.scroll);
                    panel.focused = false;
                    ui.naming = true;
                    ui.renaming = ui.input = name;
                    optionsUi.scroll = 0;
                    return;
                }
                ui.askedFor = name;
                ui.asked = i == 0 ? Asked::Load : i == 1 ? Asked::Replace : Asked::Delete;
            };
        }
    }
}
