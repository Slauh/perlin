#pragma once
#include "plugin/PluginApi.hpp"
#include "server/Config.hpp"

#include "perlin/host.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace perlin::server {
    class PluginHost {
    public:
        struct Info {
            std::string name;
            std::string file;
            std::string version;
            std::string author;
            std::string description;
            std::string engine;
            std::string arch;
            bool enabled = false;
            std::string error;
        };

        PluginHost();
        ~PluginHost();
        PluginHost(const PluginHost&) = delete;
        PluginHost& operator=(const PluginHost&) = delete;

        // The operations that plugins can call.
        abi::host::OpTable<PluginCall>& Ops() {
            return ops;
        }

        void LoadDirectory(const std::string& dir);
        void LoadEmbedded(const std::vector<EmbeddedPlugin>& mods, const std::string& worldDirectory);
        bool LoadFile(const std::string& path, std::string& error, const EmbeddedPlugin* embedded = nullptr,
                      const std::string& worldDirectory = {});
        void UnloadAll();
        void Pump();
        // Hears the name of a plugin that was switched off because it failed.
        void OnFailed(std::function<void(const std::string&)> listener) {
            failed = std::move(listener);
        }

        template <abi::Event E> bool Dispatch(const abi::payload_t<E>& payload) {
            const abi::Writer w = abi::host::Encode<E>(payload);
            return DispatchEncoded(E, {w.Data(), w.Size()});
        }
        bool AnyoneListens(abi::Event event) const;
        bool DispatchCommand(const std::string& plugin, uint64_t player, const std::string& command,
                             const std::string& args);
        std::vector<Info> List() const;

        std::optional<double> AmendedNumber(const std::string& field) const;
        std::optional<std::string> AmendedText(const std::string& field) const;

    private:
        struct Plugin;
        struct Amendment {
            std::optional<double> number;
            std::optional<std::string> text;
        };

        void RegisterOps();
        bool DispatchEncoded(abi::Event event, std::span<const uint8_t> payload);
        bool CallPlugin(Plugin& plugin, abi::Event event, std::span<const uint8_t> payload, uint32_t& result);
        Plugin* Find(const std::string& name) const;
        bool Hears(const Plugin& plugin, const std::string& topic) const;
        void LoadSettings(Plugin& plugin);
        void SaveSettings(const Plugin& plugin) const;

        std::vector<std::unique_ptr<Plugin>> plugins;
        abi::host::OpTable<PluginCall> ops;
        std::map<std::string, Amendment> amendments;
        int dispatchDepth = 0;
        std::vector<std::pair<std::string, abi::ModMessageData>> mail;
        // What was published on the bus since the last pump, and its size.
        std::vector<abi::EventPluginBusMessage> published;
        size_t publishedBytes = 0;
        std::function<void(const std::string&)> failed;
    };
}
