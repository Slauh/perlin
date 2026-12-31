#pragma once
#include "client/systems/config/Options.hpp"

#include <optional>
#include <string>
#include <vector>

// Settings kept under a name, each in a file of its own.
namespace perlin::profiles {
    // Accounts, skins, servers, privacy choices and what belongs to this device are not part of a profile.
    std::string Pack(const Options& options, const std::vector<std::string>& installedMods);
    // The current options with the ones of the profile over them. A mod that the profile does not know
    // stays as it is. Empty when the text cannot be read.
    std::optional<Options> Unpack(const std::string& text, const Options& current,
                                  const std::vector<std::string>& installedMods);

    std::vector<std::string> List();
    bool Save(const std::string& name, const Options& options, const std::vector<std::string>& installedMods);
    std::optional<Options> Load(const std::string& name, const Options& current,
                                const std::vector<std::string>& installedMods);
    bool Rename(const std::string& from, const std::string& to);
    bool Remove(const std::string& name);
}
