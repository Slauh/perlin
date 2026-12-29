#pragma once
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace perlin::mods {
    struct ModUpdateEntry {
        std::string modId;
        std::string currentVersion;
        std::string latestVersion;
        std::string assetName;
        std::string assetUrl;
        std::string sha256;
        std::string targetPath;
        bool downloading = false;
        bool pendingRestart = false;
        std::string error;
    };

    class ModUpdater {
    public:
        static ModUpdater& Instance();

        void Start(std::string modsDirectory, bool autoDownload = false);
        void Stop();

        void CheckNow();
        bool UpdateMod(const std::string& modId);
        void SetAutoDownload(bool enabled);

        std::vector<ModUpdateEntry> AvailableUpdates() const;
        size_t AvailableCount() const;
        bool Checking() const;

        // Swaps any `<mod>.perlinmod.pending` files written during the previous run.
        static void ApplyPendingSwaps(const std::string& modsDirectory);

    private:
        ModUpdater() = default;
        ~ModUpdater();
        ModUpdater(const ModUpdater&) = delete;
        ModUpdater& operator=(const ModUpdater&) = delete;

        void RunCheck();
        bool DownloadAndStage(ModUpdateEntry& entry);

        mutable std::mutex mutex_;
        std::thread worker_;
        std::string modsDir_;
        bool autoDownload_ = false;
        bool checking_ = false;
        bool stopping_ = false;
        std::unordered_map<std::string, ModUpdateEntry> updates_;
    };
}
