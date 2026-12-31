#include "client/systems/resources/SampleDownload.hpp"
#include "client/systems/resources/SampleRevision.hpp"
#include "util/Log.hpp"
#include "util/Platform.hpp"

#ifndef __EMSCRIPTEN__
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <glaze/glaze.hpp>
#include <httplib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>

#include "client/systems/resources/AssetJobs.hpp"
#include "util/JsonValue.hpp"
#include "network/http/FastDownload.hpp"
#include "network/http/Http.hpp"

#include <miniz.h>

namespace fs = std::filesystem;

namespace perlin::sample_manifest {
    struct ManifestFiles {
        std::vector<std::string> core;
        std::vector<std::string> sounds;
    };

    struct Manifest {
        std::string repository;
        std::string ref;
        std::string baseUrl;
        ManifestFiles files;
    };
}

namespace {
    using perlin::sample_manifest::Manifest;

    constexpr const char* kRepository = "Mojang/bedrock-samples";
    constexpr const char* kBranch = "main";

    const std::vector<std::string>& Directories() {
        static const std::vector<std::string> dirs = {
            "resource_pack/textures",
            "metadata/vanilladata_modules",
            "behavior_pack/blocks",
            "behavior_pack/biomes",
            "resource_pack/models",
            "resource_pack/ui",
            "resource_pack/texts",
            "resource_pack/font",
            "resource_pack/attachables",
            "resource_pack/animations",
            "resource_pack/animation_controllers",
            "resource_pack/render_controllers",
            "resource_pack/entity",
            "behavior_pack/entities",
            "resource_pack/sounds",
            "resource_pack/biomes",
            "resource_pack/fogs",
            "resource_pack/particles",
        };
        return dirs;
    }

    std::string Encode(const std::string& path) {
        static const char* hex = "0123456789ABCDEF";
        std::string out;
        for (unsigned char c : path) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                c == '_' || c == '.' || c == '~' || c == '/') {
                out.push_back(static_cast<char>(c));
            } else {
                out.push_back('%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 15]);
            }
        }
        return out;
    }

    bool ListTree(const std::string& dir, bool recursive, std::vector<std::string>& files,
                  std::vector<std::string>& subdirs, bool& truncated, const std::string& ref = kBranch,
                  const std::atomic<bool>* cancel = nullptr) {
        const std::string url = std::string("https://api.github.com/repos/") + kRepository + "/git/trees/" +
                                ref + (dir.empty() ? "" : ":" + Encode(dir)) +
                                (recursive ? "?recursive=1" : "");
        perlin::http::Response res;
        for (int attempt = 0; attempt < 3; attempt++) {
            if (cancel && *cancel)
                return false;
            res = perlin::http::GetUrl(url, {{"Accept", "application/vnd.github+json"}}, 60);
            if (res.status == 200)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(500 * (attempt + 1)));
        }
        if (res.status == 404) {
            truncated = false;
            return true;
        }
        if (res.status != 200) {
            perlin::Log("samples", "listing {} failed ({})", dir, res.status);
            return false;
        }
        perlin::json::Value json;
        std::string error;
        if (!perlin::json::Value::Parse(res.body, json, error))
            return false;
        truncated = false;
        if (const perlin::json::Value* t = json.Find("truncated"))
            truncated = t->BoolOr(false);
        const perlin::json::Value* tree = json.Find("tree");
        if (!tree || !tree->IsArray())
            return false;
        for (const perlin::json::Value& entry : tree->ArrayOrEmpty()) {
            const perlin::json::Value* path = entry.Find("path");
            const perlin::json::Value* type = entry.Find("type");
            if (!path || !type)
                continue;
            const std::string full = (dir.empty() ? "" : dir + "/") + path->StringOr("");
            if (type->StringOr("") == "blob")
                files.push_back(full);
            else if (type->StringOr("") == "tree")
                subdirs.push_back(full);
        }
        return true;
    }

    bool Wanted(const std::string& rel);

    // Everything at once. GitHub answers sixty of these requests an hour, and one for every directory uses
    // them up after a few launches.
    bool CollectAll(std::vector<std::string>& files, const std::string& ref,
                    const std::atomic<bool>* cancel) {
        std::vector<std::string> all, subdirs;
        bool truncated = false;
        if (!ListTree("", true, all, subdirs, truncated, ref, cancel) || truncated)
            return false;
        std::ranges::copy_if(all, std::back_inserter(files), Wanted);
        return !files.empty();
    }

    bool CollectDirectory(const std::string& dir, std::vector<std::string>& files,
                          const std::string& ref = kBranch, const std::atomic<bool>* cancel = nullptr) {
        const size_t originalCount = files.size();
        std::vector<std::string> subdirs;
        bool truncated = false;
        if (!ListTree(dir, true, files, subdirs, truncated, ref, cancel))
            return false;
        if (!truncated)
            return true;
        files.resize(originalCount);
        subdirs.clear();
        if (!ListTree(dir, false, files, subdirs, truncated, ref, cancel))
            return false;
        for (const std::string& sub : subdirs)
            if (!CollectDirectory(sub, files, ref, cancel))
                return false;
        return true;
    }

    // How long to leave a server alone that refuses a file, by the number of times it refused.
    std::chrono::milliseconds Pause(int status, int attempt) {
        const bool limited = status == 429 || status == 403 || status == 503;
        return std::chrono::milliseconds((limited ? 5000 : 300) * (attempt + 1));
    }

    void Wait(std::chrono::milliseconds time, const std::atomic<bool>& cancel) {
        const auto until = std::chrono::steady_clock::now() + time;
        while (!cancel && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // One pass over the files. Those that are there already count as done. Returns the ones that failed.
    std::vector<std::string> FetchOnce(const std::string& prefix, const std::vector<std::string>& files,
                                       const fs::path& repo, const char* label, perlin::assets::Job& job,
                                       int connections) {
        std::atomic<size_t> next{0};
        std::atomic<bool> stopped{false};
        std::mutex failedGate;
        std::vector<std::string> failed;
        const size_t total = files.size();
        auto worker = [&] {
#if !defined(__ANDROID__)
            httplib::SSLClient cli("raw.githubusercontent.com", 443);
            perlin::http::UseSystemCa(cli);
            cli.set_connection_timeout(20);
            cli.set_read_timeout(60);
            cli.set_keep_alive(true);
            cli.set_follow_location(true);
#endif
            for (;;) {
                if (job.bytes.cancel || stopped)
                    return;
                const size_t i = next.fetch_add(1);
                if (i >= total)
                    break;
                const fs::path target = repo / files[i];
                std::error_code ec;
                bool ok = fs::exists(target, ec) && fs::file_size(target, ec) > 0;
                for (int attempt = 0; attempt < 6 && !ok && !job.bytes.cancel; attempt++) {
                    std::string body;
                    int status = 0;
#if defined(__ANDROID__)
                    // Android's network stack first, with OpenSSL as its fallback (http::Request).
                    const std::string origin = prefix.starts_with("http")
                                                   ? std::string()
                                                   : std::string("https://raw.githubusercontent.com");
                    perlin::http::Response res =
                        perlin::http::GetUrl(origin + prefix + Encode(files[i]), {}, 60);
                    status = res.status;
                    body = std::move(res.body);
#else
                    httplib::Result res = cli.Get(prefix + Encode(files[i]));
                    if (res) {
                        status = res->status;
                        body = std::move(res->body);
                    }
#endif
                    if (status == 404) {
                        perlin::Log("samples", "{} does not exist any more", files[i]);
                        ok = true;
                        break;
                    }
                    if (status != 200) {
                        Wait(Pause(status, attempt), job.bytes.cancel);
                        continue;
                    }
                    if (job.bytes.cancel)
                        return;
                    fs::create_directories(target.parent_path(), ec);
                    const fs::path temp = target.string() + ".part";
                    std::ofstream out(temp, std::ios::binary);
                    out.write(body.data(), static_cast<std::streamsize>(body.size()));
                    out.close();
                    if (out)
                        fs::rename(temp, target, ec);
                    ok = out && !ec;
                    if (!ok && attempt >= 2) {
                        const auto problem = perlin::samples::StorageProblem(repo);
                        if (problem != perlin::assets::Problem::None) {
                            job.problem = problem;
                            stopped = true;
                            return;
                        }
                    }
                }
                if (!ok) {
                    std::lock_guard lock(failedGate);
                    failed.push_back(files[i]);
                    continue;
                }
                if (const size_t n = ++job.filesDone; n % 500 == 0)
                    perlin::Log("samples", "{} {}/{}", label, n, job.filesTotal.load());
            }
        };
        std::vector<std::thread> threads;
        for (int i = 0; i < connections; i++)
            threads.emplace_back(worker);
        for (std::thread& t : threads)
            t.join();
        return failed;
    }

    bool FetchAll(const std::string& prefix, const std::vector<std::string>& files, const fs::path& repo,
                  const char* label, perlin::assets::Job& job = perlin::assets::Samples()) {
        job.filesTotal = files.size();
        job.filesDone = 0;
        std::vector<std::string> left = files;
        // A few files out of thousands always fail on a bad connection. Ask for those again, more gently.
        for (const int connections : {12, 4, 2}) {
            left = FetchOnce(prefix, left, repo, label, job, connections);
            if (left.empty() || job.bytes.cancel || job.problem != perlin::assets::Problem::None)
                break;
            perlin::Log("samples", "{}: {} of {} files failed, as {}", label, left.size(), files.size(),
                        left.front());
        }
        return left.empty() && !job.bytes.cancel && job.problem == perlin::assets::Problem::None;
    }

    bool Wanted(const std::string& rel) {
        if (rel.empty() || rel.back() == '/' || rel.find('\\') != std::string::npos ||
            rel.find(':') != std::string::npos || rel.front() == '/')
            return false;
        for (const auto& part : fs::path(rel))
            if (part == ".." || part == ".")
                return false;
        if (rel.starts_with("resource_pack/") && rel.find('/', 14) == std::string::npos)
            return true;
        for (const std::string& dir : Directories())
            if (rel.size() > dir.size() && rel.starts_with(dir) && rel[dir.size()] == '/')
                return true;
        return false;
    }

    bool ExtractSamplesZip(const fs::path& zipPath, const fs::path& repo,
                           perlin::assets::Job& job = perlin::assets::Samples()) {
        if (job.bytes.cancel)
            return false;
        mz_zip_archive zip{};
        if (!mz_zip_reader_init_file(&zip, zipPath.string().c_str(), 0)) {
            perlin::Log("samples", "the downloaded archive is not a valid zip");
            return false;
        }
        const mz_uint count = mz_zip_reader_get_num_files(&zip);
        std::string prefix;
        bool found = false;
        std::vector<std::pair<mz_uint, std::string>> entries;
        std::vector<std::string> names(count);
        for (mz_uint i = 0; i < count; i++) {
            if (job.bytes.cancel) {
                mz_zip_reader_end(&zip);
                return false;
            }
            char name[1024];
            if (mz_zip_reader_get_filename(&zip, i, name, sizeof(name)))
                names[i] = name;
            const std::string& n = names[i];
            const size_t at = n.find("resource_pack/blocks.json");
            if (!found && at != std::string::npos && at + 25 == n.size()) {
                prefix = n.substr(0, at);
                found = true;
            }
        }
        mz_zip_reader_end(&zip);
        if (!found) {
            perlin::Log("samples", "the archive has no resource_pack/blocks.json");
            return false;
        }
        for (mz_uint i = 0; i < count; i++) {
            const std::string& n = names[i];
            if (n.size() <= prefix.size() || !n.starts_with(prefix))
                continue;
            std::string rel = n.substr(prefix.size());
            if (Wanted(rel))
                entries.emplace_back(i, std::move(rel));
        }
        job.filesTotal = entries.size();
        job.filesDone = 0;
        job.stage = perlin::assets::Stage::Extracting;
        std::atomic<size_t> next{0};
        std::atomic<bool> failed{false};
        auto work = [&] {
            mz_zip_archive z{};
            if (!mz_zip_reader_init_file(&z, zipPath.string().c_str(), 0)) {
                failed = true;
                return;
            }
            std::error_code ec;
            for (;;) {
                const size_t k = next.fetch_add(1);
                if (k >= entries.size() || failed || job.bytes.cancel)
                    break;
                const fs::path target = repo / entries[k].second;
                fs::create_directories(target.parent_path(), ec);
                // A file that has its name is whole: later attempts keep it.
                const fs::path temp = target.string() + ".part";
                const bool extracted =
                    mz_zip_reader_extract_to_file(&z, entries[k].first, temp.string().c_str(), 0);
                if (extracted)
                    fs::rename(temp, target, ec);
                if (!extracted || ec) {
                    perlin::Log("samples", "could not extract {}", entries[k].second);
                    failed = true;
                    break;
                }
                job.filesDone++;
            }
            mz_zip_reader_end(&z);
        };
        const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 2u, 6u);
        std::vector<std::thread> pool;
        for (unsigned i = 0; i < threads; i++)
            pool.emplace_back(work);
        for (std::thread& t : pool)
            t.join();
        perlin::Log("samples", "extracted {} of {} files", job.filesDone.load(), entries.size());
        return !failed && !job.bytes.cancel;
    }

    bool DownloadReleaseZip(const std::string& targetDir) {
        perlin::assets::Job& job = perlin::assets::Samples();
        job.stage = perlin::assets::Stage::Checking;
        const std::string latest =
            perlin::download::Resolve(std::string("https://github.com/") + kRepository + "/releases/latest");
        const size_t tagAt = latest.rfind("/tag/");
        const std::string tag =
            tagAt != std::string::npos ? latest.substr(tagAt + 5) : std::string("v1.26.30.5");
        if (tagAt == std::string::npos)
            perlin::Log("samples", "could not read the latest release; using {}", tag);
        const std::string url = std::string("https://github.com/") + kRepository + "/releases/download/" +
                                tag + "/bedrock-samples-" + tag + "-full.zip";
        const fs::path zipPath = fs::path(targetDir) / ("bedrock-samples-" + tag + ".zip");
        perlin::Log("samples", "downloading {} (one archive, parallel chunks)", tag);
        job.stage = perlin::assets::Stage::Downloading;
        const auto started = std::chrono::steady_clock::now();
        perlin::download::Options options;
        options.connections = 12;
        options.chunkBytes = 4ull << 20;
        if (!perlin::download::Fetch(url, zipPath, &job.bytes, options)) {
            perlin::Log("samples", "archive download failed");
            return false;
        }
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        perlin::Log("samples", "{} MB in {} s", job.bytes.total.load() / (1024 * 1024), secs);
        const fs::path repo = fs::path(targetDir) / "repo";
        std::error_code ec;
        fs::create_directories(repo, ec);
        const bool ok = ExtractSamplesZip(zipPath, repo);
        fs::remove(zipPath, ec);
        return ok;
    }

    bool DownloadFromManifest(const std::string& targetDir) {
        size_t size = 0;
        void* data = SDL_LoadFile("assets-manifest.json", &size);
        if (!data)
            return false;
        Manifest manifest;
        const std::string text(static_cast<const char*>(data), size);
        SDL_free(data);
        if (glz::read<glz::opts{.error_on_unknown_keys = false}>(manifest, text)) {
            perlin::Log("samples", "assets-manifest.json is malformed");
            return false;
        }
        const std::string prefix = manifest.baseUrl.empty()
                                       ? "/" + manifest.repository + "/" + manifest.ref + "/"
                                       : manifest.baseUrl;
        const fs::path repo = fs::path(targetDir) / "repo";
        std::error_code ec;
        fs::create_directories(repo, ec);
        if (!FetchAll(prefix, manifest.files.core, repo, "core"))
            return false;
        FetchAll(prefix, manifest.files.sounds, repo, "sounds");
        return true;
    }
}

namespace perlin {
    std::string LatestSamplesRevision() {
        const auto response =
            http::GetUrl(std::string("https://api.github.com/repos/") + kRepository + "/commits/" + kBranch,
                         {{"Accept", "application/vnd.github+json"}}, 6);
        json::Value value;
        std::string error;
        if (response.status == 200 && json::Value::Parse(response.body, value, error)) {
            const auto* sha = value.Find("sha");
            if (const std::string revision = sha ? sha->StringOr("") : std::string{};
                samples::ValidRevision(revision))
                return revision;
        }
        // The REST API allows 60 unauthenticated requests an hour. Git's own ref advertisement has no
        // such limit: each line is "<4 hex length><40 hex sha> <ref>".
        const auto refs = http::GetUrl(std::string("https://github.com/") + kRepository +
                                           ".git/info/refs?service=git-upload-pack",
                                       {}, 6);
        if (refs.status != 200)
            return {};
        const std::string wanted = std::string(" refs/heads/") + kBranch;
        for (std::size_t at = refs.body.find(wanted); at != std::string::npos;
             at = refs.body.find(wanted, at + 1)) {
            const auto end = at + wanted.size();
            if (at < 40 || (end < refs.body.size() && refs.body[end] != '\n' && refs.body[end] != '\0'))
                continue;
            const std::string revision = refs.body.substr(at - 40, 40);
            if (samples::ValidRevision(revision))
                return revision;
        }
        return {};
    }

    bool DownloadPinnedSamples(const std::string& targetDir, const std::string& revision, assets::Job& job,
                               bool optional) {
        if (!samples::ValidRevision(revision) || job.bytes.cancel)
            return false;
        const fs::path root(targetDir);
        const fs::path repo = root / "repo";
        std::error_code ec;
        fs::create_directories(repo, ec);
        if (ec)
            return false;
        const fs::path archive = root / "snapshot.zip";
        // A commit-specific archive prevents mixing files from different upstream revisions.
        fs::remove(archive, ec);
        job.stage = assets::Stage::Downloading;
        download::Options options;
        // Updates download at full speed too; `optional` only keeps them out of the active cache.
        options.connections = 12;
        options.timeoutSecs = 30;
        options.chunkBytes = 4ull << 20;
        const bool downloaded =
            download::Fetch(std::string("https://codeload.github.com/") + kRepository + "/zip/" + revision,
                            archive, &job.bytes, options);
        if (downloaded && ExtractSamplesZip(archive, repo, job)) {
            fs::remove(archive, ec);
            return true;
        }
        fs::remove(archive, ec);
        if (job.bytes.cancel)
            return false;
        // The first install tries the release archive before it asks for thousands of files.
        if (!optional)
            return false;
        job.stage = assets::Stage::Downloading;
        job.bytes.total = 0;
        std::vector<std::string> files;
        return CollectAll(files, revision, &job.bytes.cancel) &&
               FetchAll(std::string("/") + kRepository + "/" + revision + "/", files, repo, "snapshot", job);
    }

    bool DownloadSamples(const std::string& targetDir) {
        const fs::path zipDone = fs::path(targetDir) / "repo" / ".from-release-zip";
        std::error_code zec;
        for (const char* needed :
             {"resource_pack/ui/hud_screen.json", "resource_pack/textures/ui/hotbar_0.png"})
            if (fs::exists(zipDone, zec) && !fs::exists(fs::path(targetDir) / "repo" / needed, zec)) {
                perlin::Log("samples", "{} is missing; downloading the archive again", needed);
                fs::remove(zipDone, zec);
                break;
            }
        if (fs::exists(zipDone, zec) || DownloadReleaseZip(targetDir)) {
            std::ofstream(zipDone.string()).close();
            const fs::path skipped = fs::path(targetDir) / "repo" / ".extras-skipped";
            const auto skips = [&] {
                std::ifstream in(skipped);
                int n = 0;
                if (in && !(in >> n))
                    n = 1;
                return fs::exists(skipped, zec) ? std::max(n, 1) : 0;
            };
            if (skips() >= 3)
                return true;
            std::vector<std::string> extra;
            bool listed = true;
            for (const std::string& dir : Directories())
                if (!fs::exists(fs::path(targetDir) / "repo" / dir, zec) && !CollectDirectory(dir, extra))
                    listed = false;
            if (!extra.empty()) {
                perlin::Log("samples", "fetching {} files missing from the release archive", extra.size());
                perlin::assets::Samples().stage = perlin::assets::Stage::Downloading;
                perlin::assets::Samples().bytes.total = 0;
                if (!FetchAll(std::string("/") + kRepository + "/" + kBranch + "/", extra,
                              fs::path(targetDir) / "repo", "extra"))
                    listed = false;
            }
            if (!listed) {
                perlin::Log("samples",
                            "some optional files could not be fetched; will retry on the next launch");
                const int n = skips() + 1;
                std::ofstream(skipped.string()) << n;
            } else {
                fs::remove(skipped, zec);
            }
            return true;
        }
#ifdef PERLIN_MOBILE
        if (DownloadFromManifest(targetDir))
            return true;
#endif
        perlin::Log("samples", "falling back to downloading files one by one");
        perlin::assets::Samples().bytes.total = 0;
        perlin::assets::Samples().stage = perlin::assets::Stage::Downloading;
        const fs::path repo = fs::path(targetDir) / "repo";
        std::error_code ec;
        fs::create_directories(repo, ec);
        std::vector<std::string> files;
        if (!CollectAll(files, kBranch, nullptr))
            return false;
        perlin::Log("samples", "downloading {} files", files.size());
        const std::string prefix = std::string("/") + kRepository + "/" + kBranch + "/";
        return FetchAll(prefix, files, repo, "samples");
    }
}
#else
namespace perlin {
    std::string LatestSamplesRevision() {
        return {};
    }
    bool DownloadPinnedSamples(const std::string&, const std::string&, assets::Job&, bool) {
        return false;
    }
    bool DownloadSamples(const std::string&) {
        return false;
    }
}
#endif
