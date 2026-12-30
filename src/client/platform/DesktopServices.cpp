#include "client/platform/DesktopServices.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#if defined(__linux__) && !defined(__ANDROID__)
#define PERLIN_DESKTOP_BUS 1
#include <cstring>
#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace perlin::platform {
    namespace {
        constexpr auto kMediaPause = std::chrono::milliseconds(500);
        constexpr auto kKeepAsking = std::chrono::seconds(10);
        constexpr auto kPatience = std::chrono::milliseconds(600);
        constexpr uintmax_t kMaxCover = 16u << 20;
        constexpr const char* kPlayerPrefix = "org.mpris.MediaPlayer2.";
        constexpr const char* kPlayerPath = "/org/mpris/MediaPlayer2";
        constexpr const char* kPlayerInterface = "org.mpris.MediaPlayer2.Player";
    }

    std::string LocalFileOf(const std::string& url) {
        constexpr std::string_view scheme = "file://";
        if (!url.starts_with(scheme))
            return {};
        std::string_view rest = std::string_view(url).substr(scheme.size());
        if (rest.starts_with("localhost/"))
            rest.remove_prefix(std::string_view("localhost").size());
        if (!rest.starts_with('/'))
            return {};
        const auto digit = [](char c) {
            return c >= '0' && c <= '9'   ? c - '0'
                   : c >= 'a' && c <= 'f' ? c - 'a' + 10
                   : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                          : -1;
        };
        std::string out;
        for (size_t i = 0; i < rest.size(); ++i) {
            if (rest[i] == '%' && i + 2 < rest.size() && digit(rest[i + 1]) >= 0 && digit(rest[i + 2]) >= 0) {
                out += static_cast<char>(digit(rest[i + 1]) << 4 | digit(rest[i + 2]));
                i += 2;
            } else {
                out += rest[i];
            }
        }
        return out.contains('\0') ? std::string() : out;
    }

    std::string SpeechBlock(const std::string& text) {
        std::string out;
        bool lineStart = true;
        for (const char c : text) {
            if (c == '\r')
                continue;
            if (lineStart && c == '.')
                out += '.';
            lineStart = c == '\n';
            out += c == '\n' ? "\r\n" : std::string(1, c);
        }
        return out + "\r\n.\r\n";
    }

#ifdef PERLIN_DESKTOP_BUS
    // GLib is loaded when it is first needed. The game does not depend on it.
    class DesktopBus {
    public:
        struct Variant;
        struct Error {
            unsigned domain;
            int code;
            char* message;
        };
        struct Free {
            const DesktopBus* bus;
            void operator()(Variant* value) const {
                bus->unref(value);
            }
        };
        using Value = std::unique_ptr<Variant, Free>;

        bool Open() {
            if (tried)
                return connection != nullptr;
            tried = true;
            const char* address = std::getenv("DBUS_SESSION_BUS_ADDRESS");
            const char* runtime = std::getenv("XDG_RUNTIME_DIR");
            struct stat st{};
            // Without an address GLib would start a bus of its own.
            if (!(address && *address) &&
                !(runtime && *runtime && stat((std::string(runtime) + "/bus").c_str(), &st) == 0))
                return false;
            library = dlopen("libgio-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
            if (!library)
                return false;
            const bool ok =
                Load("g_bus_get_sync", busGet) && Load("g_dbus_connection_call_sync", call) &&
                Load("g_dbus_connection_set_exit_on_close", exitOnClose) && Load("g_variant_unref", unref) &&
                Load("g_variant_n_children", childCount) && Load("g_variant_get_child_value", child) &&
                Load("g_variant_get_type_string", type) && Load("g_variant_get_string", getString) &&
                Load("g_variant_get_int64", getInt64) && Load("g_variant_get_uint64", getUint64) &&
                Load("g_variant_new_string", newString) && Load("g_variant_new_int32", newInt32) &&
                Load("g_variant_new_uint32", newUint32) && Load("g_variant_new_int64", newInt64) &&
                Load("g_variant_new_object_path", newPath) && Load("g_variant_new_array", newArray) &&
                Load("g_variant_new_tuple", newTuple) && Load("g_variant_is_object_path", isPath) &&
                Load("g_error_free", errorFree);
            if (!ok)
                return false;
            constexpr int session = 2;
            connection = busGet(session, nullptr, nullptr);
            if (connection)
                exitOnClose(connection, 0);
            return connection != nullptr;
        }

        // Nothing when nobody answers in time. A tuple with the results otherwise.
        Value Call(const std::string& name, const char* path, const char* interface, const char* method,
                   std::vector<Variant*> arguments = {}) const {
            constexpr int noAutoStart = 1, timeoutMs = 500;
            Error* error = nullptr;
            Variant* result = call(connection, name.c_str(), path, interface, method,
                                   newTuple(arguments.data(), arguments.size()), nullptr, noAutoStart,
                                   timeoutMs, nullptr, &error);
            if (error)
                errorFree(error);
            return Value(result, Free{this});
        }

        size_t Count(const Value& value) const {
            return childCount(value.get());
        }
        Value At(const Value& value, size_t index) const {
            return Value(child(value.get(), index), Free{this});
        }
        // The contents of a value of any type.
        Value Open(Value value) const {
            while (value && std::strcmp(type(value.get()), "v") == 0)
                value = At(value, 0);
            return value;
        }
        std::string Type(const Value& value) const {
            return value ? type(value.get()) : "";
        }
        std::string Text(const Value& value) const {
            const std::string kind = Type(value);
            return kind == "s" || kind == "o" ? getString(value.get(), nullptr) : "";
        }
        int64_t Whole(const Value& value) const {
            const std::string kind = Type(value);
            return kind == "x"   ? getInt64(value.get())
                   : kind == "t" ? static_cast<int64_t>(getUint64(value.get()))
                                 : 0;
        }
        template <class Fn> void Entries(const Value& dictionary, Fn&& fn) const {
            if (Type(dictionary) != "a{sv}")
                return;
            for (size_t i = 0; i < Count(dictionary); ++i) {
                const Value entry = At(dictionary, i);
                fn(Text(At(entry, 0)), Open(At(entry, 1)));
            }
        }

        Variant* (*newString)(const char*) = nullptr;
        Variant* (*newInt32)(int32_t) = nullptr;
        Variant* (*newUint32)(uint32_t) = nullptr;
        Variant* (*newInt64)(int64_t) = nullptr;
        Variant* (*newPath)(const char*) = nullptr;
        // An empty array needs the type of what it would hold.
        Variant* Empty(const char* elements) const {
            return newArray(elements, nullptr, 0);
        }
        bool IsPath(const std::string& text) const {
            return isPath(text.c_str()) != 0;
        }

    private:
        template <class Fn> bool Load(const char* name, Fn& fn) {
            fn = reinterpret_cast<Fn>(dlsym(library, name));
            return fn != nullptr;
        }

        bool tried = false;
        void* library = nullptr;
        void* connection = nullptr;
        void* (*busGet)(int, void*, Error**) = nullptr;
        Variant* (*call)(void*, const char*, const char*, const char*, const char*, Variant*, const char*,
                         int, int, void*, Error**) = nullptr;
        void (*exitOnClose)(void*, int) = nullptr;
        void (*unref)(Variant*) = nullptr;
        size_t (*childCount)(Variant*) = nullptr;
        Variant* (*child)(Variant*, size_t) = nullptr;
        const char* (*type)(Variant*) = nullptr;
        const char* (*getString)(Variant*, size_t*) = nullptr;
        int64_t (*getInt64)(Variant*) = nullptr;
        uint64_t (*getUint64)(Variant*) = nullptr;
        Variant* (*newArray)(const char*, Variant* const*, size_t) = nullptr;
        Variant* (*newTuple)(Variant* const*, size_t) = nullptr;
        int (*isPath)(const char*) = nullptr;
        void (*errorFree)(Error*) = nullptr;
    };

    namespace {
        // Speaks through speech-dispatcher when it runs. The connection stays open: what is being said
        // ends with it.
        class SpeechLink {
        public:
            ~SpeechLink() {
                Close();
            }
            bool Say(const std::string& text, bool interrupt) {
                if (descriptor < 0 && !Open())
                    return false;
                if ((interrupt && !Command("CANCEL SELF")) || !Command("SPEAK") || !Send(SpeechBlock(text)) ||
                    !Answer()) {
                    Close();
                    return false;
                }
                return true;
            }

        private:
            bool Open() {
                std::string path;
                constexpr std::string_view local = "unix_socket:";
                if (const char* address = std::getenv("SPEECHD_ADDRESS"); address && *address) {
                    if (!std::string_view(address).starts_with(local))
                        return false;
                    path = address + local.size();
                } else if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime) {
                    path = std::string(runtime) + "/speech-dispatcher/speechd.sock";
                }
                sockaddr_un target{};
                target.sun_family = AF_UNIX;
                if (path.empty() || path.size() >= sizeof(target.sun_path))
                    return false;
                std::memcpy(target.sun_path, path.c_str(), path.size() + 1);
                descriptor = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
                if (descriptor < 0)
                    return false;
                const timeval wait{0, 400000};
                setsockopt(descriptor, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
                setsockopt(descriptor, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
                if (connect(descriptor, reinterpret_cast<const sockaddr*>(&target), sizeof(target)) != 0 ||
                    !Command("SET SELF CLIENT_NAME player:perlin:main")) {
                    Close();
                    return false;
                }
                return true;
            }
            void Close() {
                if (descriptor >= 0)
                    close(descriptor);
                descriptor = -1;
            }
            bool Send(std::string_view text) const {
                while (!text.empty()) {
                    const ssize_t sent = send(descriptor, text.data(), text.size(), MSG_NOSIGNAL);
                    if (sent <= 0)
                        return false;
                    text.remove_prefix(static_cast<size_t>(sent));
                }
                return true;
            }
            // The last line of an answer has a space after its number. 2xx is a success.
            bool Answer() const {
                std::string line;
                char c = 0;
                for (int count = 0; count < 4096 && recv(descriptor, &c, 1, 0) == 1; ++count) {
                    if (c != '\n') {
                        line += c;
                        continue;
                    }
                    if (line.size() > 3 && line[3] == ' ')
                        return line[0] == '2';
                    line.clear();
                }
                return false;
            }
            bool Command(const std::string& command) const {
                return Send(command + "\r\n") && Answer();
            }

            int descriptor = -1;
        };
    }
#else
    class DesktopBus {};
#endif

    DesktopServices::DesktopServices() : bus(std::make_unique<DesktopBus>()) {}

    DesktopServices::~DesktopServices() {
        if (thread.joinable()) {
            {
                std::lock_guard lock(mutex);
                stopping = true;
            }
            wake.notify_all();
            thread.join();
        }
    }

#ifdef PERLIN_DESKTOP_BUS
    // With the lock held.
    void DesktopServices::Start() {
        if (!thread.joinable())
            thread = std::thread([this] {
                Work();
            });
    }

    void DesktopServices::Work() {
        std::unique_lock lock(mutex);
        while (!stopping) {
            if (!requests.empty()) {
                auto request = std::move(requests.front());
                requests.pop_front();
                lock.unlock();
                request();
                lock.lock();
                continue;
            }
            const auto now = Clock::now();
            if (now < mediaUntil && now - mediaAt >= kMediaPause) {
                lock.unlock();
                ReadMedia();
                lock.lock();
                continue;
            }
            const auto rest = [&] {
                return stopping || !requests.empty() ||
                       (Clock::now() < mediaUntil && Clock::now() - mediaAt >= kMediaPause);
            };
            if (now < mediaUntil)
                wake.wait_for(lock, kMediaPause / 5, rest);
            else
                wake.wait(lock, rest);
        }
    }

    // True when the request succeeded. When it takes longer than a moment it goes on without the caller.
    bool DesktopServices::Ask(std::function<bool()> request) {
        struct Result {
            bool done = false, ok = false;
        };
        auto result = std::make_shared<Result>();
        std::unique_lock lock(mutex);
        Start();
        requests.push_back([this, result, request = std::move(request)] {
            const bool ok = request();
            std::lock_guard held(mutex);
            *result = {true, ok};
            answered.notify_all();
        });
        wake.notify_all();
        answered.wait_for(lock, kPatience, [&] {
            return result->done;
        });
        return result->ok;
    }

    void DesktopServices::ReadMedia() {
        MediaReport best;
        std::string bestService, bestTrack, cover;
        if (bus->Open()) {
            const auto names = bus->Call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                         "org.freedesktop.DBus", "ListNames");
            std::vector<std::string> players;
            if (names) {
                const auto list = bus->At(names, 0);
                for (size_t i = 0; i < bus->Count(list); ++i)
                    if (std::string name = bus->Text(bus->At(list, i)); name.starts_with(kPlayerPrefix))
                        players.push_back(std::move(name));
            }
            std::ranges::sort(players);
            for (const auto& name : players) {
                const auto answer = bus->Call(name, kPlayerPath, "org.freedesktop.DBus.Properties", "GetAll",
                                              {bus->newString(kPlayerInterface)});
                if (!answer)
                    continue;
                MediaReport report;
                std::string track, picture;
                report.available = true;
                bus->Entries(bus->At(answer, 0), [&](const std::string& key, const DesktopBus::Value& value) {
                    if (key == "PlaybackStatus")
                        report.playing = bus->Text(value) == "Playing";
                    else if (key == "Position")
                        report.positionMs =
                            static_cast<uint64_t>(std::max<int64_t>(0, bus->Whole(value))) / 1000;
                    else if (key == "Metadata")
                        bus->Entries(value, [&](const std::string& name, const DesktopBus::Value& item) {
                            if (name == "xesam:title")
                                report.title = bus->Text(item);
                            else if (name == "xesam:album")
                                report.album = bus->Text(item);
                            else if (name == "xesam:artist" && bus->Type(item) == "as")
                                for (size_t i = 0; i < bus->Count(item); ++i)
                                    report.artist += (i ? ", " : "") + bus->Text(bus->At(item, i));
                            else if (name == "mpris:length")
                                report.durationMs =
                                    static_cast<uint64_t>(std::max<int64_t>(0, bus->Whole(item))) / 1000;
                            else if (name == "mpris:artUrl")
                                picture = LocalFileOf(bus->Text(item));
                            else if (name == "mpris:trackid")
                                track = bus->Text(item);
                        });
                });
                // Whatever plays wins, then the one from before.
                if (best.available && !(report.playing && !best.playing) &&
                    !(report.playing == best.playing && name == service))
                    continue;
                std::error_code ec;
                report.hasCover = !picture.empty() && std::filesystem::is_regular_file(picture, ec) &&
                                  std::filesystem::file_size(picture, ec) <= kMaxCover && !ec;
                report.player = name.substr(std::string_view(kPlayerPrefix).size());
                best = std::move(report);
                bestService = name;
                bestTrack = std::move(track);
                cover = best.hasCover ? picture : std::string();
            }
            if (best.available) {
                const auto identity =
                    bus->Call(bestService, kPlayerPath, "org.freedesktop.DBus.Properties", "Get",
                              {bus->newString("org.mpris.MediaPlayer2"), bus->newString("Identity")});
                if (identity)
                    if (std::string name = bus->Text(bus->Open(bus->At(identity, 0))); !name.empty())
                        best.player = std::move(name);
            }
        }
        service = std::move(bestService);
        trackId = std::move(bestTrack);
        std::lock_guard lock(mutex);
        media = std::move(best);
        coverPath = std::move(cover);
        mediaAt = Clock::now();
        ++mediaRound;
        answered.notify_all();
    }

    MediaReport DesktopServices::Media() {
        std::unique_lock lock(mutex);
        const auto now = Clock::now();
        const bool asleep = now >= mediaUntil;
        mediaUntil = now + kKeepAsking;
        Start();
        if (asleep) {
            const uint64_t round = mediaRound;
            mediaAt = {};
            wake.notify_all();
            answered.wait_for(lock, kPatience, [&] {
                return mediaRound != round;
            });
        }
        MediaReport report = media;
        if (report.playing) {
            report.positionMs += static_cast<uint64_t>(std::max<int64_t>(
                0, std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - mediaAt).count()));
            if (report.durationMs)
                report.positionMs = std::min(report.positionMs, report.durationMs);
        }
        return report;
    }

    std::vector<uint8_t> DesktopServices::Cover() {
        Media();
        std::string path;
        {
            std::lock_guard lock(mutex);
            path = coverPath;
        }
        if (path.empty())
            return {};
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }

    bool DesktopServices::Control(MediaCommand command, uint64_t positionMs) {
        const bool done = Ask([this, command, positionMs] {
            ReadMedia();
            if (service.empty())
                return false;
            if (command == MediaCommand::Seek) {
                if (!bus->IsPath(trackId))
                    return false;
                return bus->Call(service, kPlayerPath, kPlayerInterface, "SetPosition",
                                 {bus->newPath(trackId.c_str()),
                                  bus->newInt64(static_cast<int64_t>(positionMs) * 1000)}) != nullptr;
            }
            constexpr const char* methods[] = {"Play", "Pause", "PlayPause", "Next", "Previous"};
            return bus->Call(service, kPlayerPath, kPlayerInterface, methods[static_cast<int>(command)]) !=
                   nullptr;
        });
        std::lock_guard lock(mutex);
        mediaAt = {};
        return done;
    }

    bool DesktopServices::Notify(const std::string& title, const std::string& body) {
        // The body may contain simple markup, which a plugin does not know about.
        std::string plain;
        for (const char c : body)
            plain += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
        return Ask([this, title, plain] {
            if (!bus->Open())
                return false;
            constexpr int32_t usualTime = -1;
            return bus->Call("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                             "org.freedesktop.Notifications", "Notify",
                             {bus->newString("Perlin"), bus->newUint32(0), bus->newString("perlin"),
                              bus->newString(title.c_str()), bus->newString(plain.c_str()), bus->Empty("s"),
                              bus->Empty("{sv}"), bus->newInt32(usualTime)}) != nullptr;
        });
    }

    bool DesktopServices::Say(const std::string& text, bool interrupt) {
        return Ask([text, interrupt] {
            static SpeechLink speech; // only this thread uses it
            return speech.Say(text, interrupt);
        });
    }
#else
    bool DesktopServices::Ask(std::function<bool()>) {
        return false;
    }
    void DesktopServices::Start() {}
    void DesktopServices::Work() {}
    void DesktopServices::ReadMedia() {}
    MediaReport DesktopServices::Media() {
        return {};
    }
    std::vector<uint8_t> DesktopServices::Cover() {
        return {};
    }
    bool DesktopServices::Control(MediaCommand, uint64_t) {
        return false;
    }
    bool DesktopServices::Notify(const std::string&, const std::string&) {
        return false;
    }
    bool DesktopServices::Say(const std::string&, bool) {
        return false;
    }
#endif
}
