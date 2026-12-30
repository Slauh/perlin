#include "client/application/ClientApplication.hpp"
#include "client/platform/AppPlatform.hpp"
#include "client/screen/screens/forms/FormValues.hpp"
#include "client/systems/diagnostics/FrameProfiler.hpp"
#include "util/PackPath.hpp"
#include "util/Paths.hpp"
#include "util/Strings.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
namespace perlin {
    namespace {
        std::set<std::string> LocalPacks() {
            std::set<std::string> result;
            std::error_code ec;
            std::filesystem::directory_iterator it(
                std::filesystem::u8path(paths::DataDir() + "/texturepacks"), ec),
                end;
            for (; !ec && it != end; it.increment(ec)) {
                const auto kind = it->symlink_status(ec);
                if (ec || std::filesystem::is_symlink(kind))
                    continue;
                try {
                    auto name = paths::PackName(it->path().filename());
                    auto ext = str::Lower(paths::PackName(it->path().extension()));
                    if (name.find_first_of("/\\:") != std::string::npos)
                        continue;
                    if (std::filesystem::is_directory(kind) ||
                        (std::filesystem::is_regular_file(kind) && (ext == ".zip" || ext == ".mcpack")))
                        result.insert(std::move(name));
                } catch (const std::system_error&) {
                    continue;
                }
            }
            return result;
        }
    }
    bool ClientApplication::FormTaken(uint64_t token) const {
        const auto* live = OwnedSession();
        return live && !live->Observers().replayMode && form.IsOpen() && !form.book && !form.answeredUntil &&
               !form.closing && !form.queuedChoice && token && token == form.formToken;
    }

    abi::Status ClientApplication::pluginApplicationOp(abi::Op op, abi::Reader& r, abi::Writer& w) {
        using abi::Op;
        using abi::Status;
        switch (op) {
        case Op::GameRuntimeGet:
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            w.write(abi::GameRuntimeGetResponse{gameSignals.phase, gameSignals.androidSdk, gameSignals.mode,
                                                gameSignals.reported, gameSignals.saver,
                                                gameSignals.thermal});
            return Status::Ok;
        case Op::InteractionStateGet: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live)
                return Status::Unavailable;
            const auto ready = interaction.ReadyState(*live);
            const auto reach =
                interaction.ReachOf(live, interaction::SessionGameMode(*live) == ui::GameMode::Creative);
            const auto* use = interaction.ItemInUse();
            w.write(abi::InteractionStateGetResponse{ready.attack, ready.useTicks, ready.breakTicks,
                                                     static_cast<float>(reach.block),
                                                     static_cast<float>(reach.entity), use != nullptr,
                                                     use ? interaction.HeldItemUseTicks() : 0});
            return Status::Ok;
        }
        case Op::FramePolicyGet:
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            w.write(abi::FramePolicyGetResponse{options.maxFps, effectiveFrameLimit(), options.vsync,
                                                platform ? platform->DisplayRefreshHz() : 0.0,
                                                gameSignals.Battery()});
            return Status::Ok;
        case Op::PackStackGet:
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            w.write(abi::PackStackGetResponse{options.texturePacks});
            return Status::Ok;
        case Op::BenchmarkPresets: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::BenchmarkPresetsResponse out;
#ifdef PERLIN_SINGLEPLAYER
            out.supported = true;
#endif
            for (const auto& preset : bench::presets)
                out.entries.push_back({preset.name, preset.distance, preset.actors});
            w.write(out);
            return Status::Ok;
        }
        case Op::FormFocus: {
            auto q = r.read<abi::FormFocusRequest>();
            if (!r.Ok() || r.Remaining() || q.field < -1)
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || form.book || form.answeredUntil ||
                form.closing || form.queuedChoice || !q.token || q.token != form.formToken)
                return Status::Unavailable;

            if (q.field >= 0) {
                if (static_cast<size_t>(q.field) >= form.model.elements.size())
                    return Status::BadArguments;
                const auto& field = form.model.elements[q.field];
                if (field.kind != ui::FormElement::Kind::Input || !field.visible || field.disabled)
                    return Status::Denied;
            }
            form.model.focus = q.field;
            form.model.openDropdown = -1;
            form.signature.clear();
            return Status::Ok;
        }
        case Op::FormFieldText: {
            auto q = r.read<abi::FormFieldTextRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || form.book || form.answeredUntil ||
                form.closing || form.queuedChoice || !q.token || q.token != form.formToken)
                return Status::Unavailable;

            if (q.field >= form.model.elements.size())
                return Status::BadArguments;
            const auto& field = form.model.elements[q.field];
            if (!field.visible || field.disabled || field.kind != ui::FormElement::Kind::Input)
                return Status::Denied;
            w.write(abi::FormFieldTextResponse{field.value});
            return Status::Ok;
        }
        case Op::BookDraftReplace: {
            auto q = r.read<abi::BookDraftReplaceRequest>();
            if (!r.Ok() || r.Remaining() || q.pages.empty() || q.pages.size() > book::kMaxPages)
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || !form.book || form.saveDraft ||
                form.book->signing || !form.book->pendingUrl.empty())
                return Status::Unavailable;
            auto& editor = *form.book;
            auto& doc = editor.document;
            if (!live->ServerUi().BookOpen(doc.token, live->World().Serial()))
                return Status::Unavailable;
            if (!doc.editable || q.token != doc.token)
                return Status::Denied;

            for (const auto& page : doc.pages)
                if (!page.actions.empty() || !page.photo.empty())
                    return Status::Denied;
            std::vector<book::Page> next;
            for (auto& text : q.pages) {
                if (!book::ValidText(text, book::PageLimit(doc.edition), true,
                                     doc.edition == book::Edition::Bedrock))
                    return Status::BadArguments;
                next.emplace_back().text = std::move(text);
            }
            doc.pages = std::move(next);
            editor.page = 0;
            editor.scroll = {};
            editor.carets.clear();
            editor.Focus(0);
            form.signature.clear();
            return Status::Ok;
        }
        case Op::FormFieldOptions: {
            auto q = r.read<abi::FormFieldOptionsRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || form.book || form.answeredUntil ||
                form.closing || form.queuedChoice || !q.token || q.token != form.formToken)
                return Status::Unavailable;
            if (q.field >= form.model.elements.size())
                return Status::BadArguments;
            auto& e = form.model.elements[q.field];

            w.write(abi::FormFieldOptionsResponse{e.options, e.visible, e.disabled, e.placeholder});
            return Status::Ok;
        }
        case Op::BookDraftRead: {
            auto q = r.read<abi::BookDraftReadRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || !form.book || form.saveDraft ||
                form.book->signing || !form.book->pendingUrl.empty())
                return Status::Unavailable;
            auto& editor = *form.book;
            auto& doc = editor.document;
            if (!live->ServerUi().BookOpen(doc.token, live->World().Serial()))
                return Status::Unavailable;
            if (!doc.editable || q.token != doc.token)
                return Status::Denied;

            abi::BookDraftReadResponse out;
            out.title = doc.title;
            for (const auto& page : doc.pages)
                out.pages.push_back(page.text);
            w.write(out);
            return Status::Ok;
        }
        case Op::BookSign: {
            auto q = r.read<abi::BookSignRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || !form.book || form.saveDraft ||
                form.book->signing || !form.book->pendingUrl.empty())
                return Status::Unavailable;
            auto& editor = *form.book;
            auto& doc = editor.document;
            if (!live->ServerUi().BookOpen(doc.token, live->World().Serial()))
                return Status::Unavailable;
            if (!doc.editable || q.token != doc.token)
                return Status::Denied;

            if (!book::ValidTitle(q.title, doc.edition))
                return Status::BadArguments;
            doc.title = std::move(q.title);
            form.signDraft = true;
            form.saveDraft = doc.token;
            return Status::Ok;
        }
        case Op::SceneStateGet: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live)
                return Status::Unavailable;
            w.write(abi::SceneStateGetResponse{live->World().Serial(), inSingleplayer,
                                               live->Observers().replayMode, live->Loading().Initialized(),
                                               live->World().IsEmbeddedPaused(),
                                               live->Connection().InGame()});
            return Status::Ok;
        }
        case Op::UpdateStatusGet: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto u = update::Current();
            w.write(abi::UpdateStatusGetResponse{update::Supported(), update::BuildLabel(),
                                                 update::BuildNumber(), static_cast<uint32_t>(u.state),
                                                 u.progress, u.latest, u.manual, update::InstallPending()});
            return Status::Ok;
        }
        case Op::UpdateChoicesGet: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::UpdateChoicesGetResponse out;
            for (const auto& [id, label] : update::Choices())
                out.choices.push_back({id, label});
            w.write(out);
            return Status::Ok;
        }
        case Op::GpuFrameTrace: {
            auto q = r.read<abi::GpuFrameTraceRequest>();
            if (!r.Ok() || r.Remaining() || !q.limit || q.limit > 256)
                return Status::BadArguments;
            if (!pluginProfiler)
                return Status::Unavailable;
            abi::GpuFrameTraceResponse out;
            pluginProfiler->Trace(
                q.after, q.limit, [](const char*) {},
                [&](const frame::Profiler::Sample& entry) {
                    out.samples.push_back({entry.sequence, entry.ms, entry.gpuMs});
                });
            w.write(out);
            return Status::Ok;
        }
        case Op::FormButtonsGet: {
            const auto q = r.read<abi::FormButtonsGetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!FormTaken(q.token))
                return Status::Unavailable;
            abi::FormButtonsGetResponse out;
            if (form.model.type == ui::FormModel::Type::Modal)
                out.buttons = {{form.model.button1, {}, {}, false}, {form.model.button2, {}, {}, false}};
            for (const auto& button : form.model.buttons)
                out.buttons.push_back({button.text, button.imageData, button.imageType,
                                       button.imageType == "url" ? ui::FormImageReady(button.imageData)
                                                                 : !button.imageData.empty()});
            w.write(out);
            return Status::Ok;
        }
        case Op::FormTextSet: {
            auto q = r.read<abi::FormTextSetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!FormTaken(q.token) || form.ddui)
                return Status::Unavailable;
            auto& model = form.model;
            const bool modal = model.type == ui::FormModel::Type::Modal;
            if (!q.buttons.empty() && q.buttons.size() != (modal ? 2 : model.buttons.size()))
                return Status::BadArguments;
            if (!q.title.empty())
                model.title = std::move(q.title);
            if (!q.body.empty())
                model.content = std::move(q.body);
            if (modal && !q.buttons.empty()) {
                model.button1 = std::move(q.buttons[0]);
                model.button2 = std::move(q.buttons[1]);
            } else {
                for (size_t i = 0; i < q.buttons.size(); ++i)
                    model.buttons[i].text = std::move(q.buttons[i]);
            }
            form.signature.clear();
            return Status::Ok;
        }
        case Op::FormValues: {
            const auto q = r.read<abi::FormValuesRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || form.book || form.answeredUntil ||
                form.closing || form.queuedChoice || !q.token || q.token != form.formToken)
                return Status::Unavailable;
            abi::FormValuesResponse result;
            for (const auto& e : form.model.elements)
                result.entries.push_back(
                    {static_cast<uint32_t>(e.kind), e.min, e.max, e.step, e.number, e.index, e.flag});
            w.write(result);
            return Status::Ok;
        }
        case Op::FormEditField: {
            const auto q = r.read<abi::FormEditFieldRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || form.book || form.answeredUntil ||
                form.closing || form.queuedChoice || !q.token || q.token != form.formToken)
                return Status::Unavailable;
            if (q.field >= form.model.elements.size())
                return Status::BadArguments;
            auto& e = form.model.elements[q.field];
            if (e.disabled || !e.visible)
                return Status::Denied;
            using Kind = ui::FormElement::Kind;
            auto next = e;
            switch (e.kind) {
            case Kind::Toggle:
                next.flag = q.enabled;
                break;
            case Kind::Input:
                if (q.text.size() > 500 || !book::ValidText(q.text, 500, false, false))
                    return Status::BadArguments;
                next.value = q.text;
                break;
            case Kind::Slider:
                if (!std::isfinite(q.number) || !(e.step > 0 && q.number >= e.min && q.number <= e.max))
                    return Status::BadArguments;
                next.number =
                    std::clamp(e.min + std::round((q.number - e.min) / e.step) * e.step, e.min, e.max);
                if (!std::isfinite(next.number))
                    return Status::BadArguments;
                break;
            case Kind::Dropdown:
            case Kind::StepSlider:
                if (q.index < 0 || static_cast<size_t>(q.index) >= e.options.size())
                    return Status::BadArguments;
                next.index = q.index;
                break;
            default:
                return Status::Denied;
            }
            if (form.ddui) {
                auto value = ui::DduiControlValue(next);
                if (e.wirePath.empty() || value.IsNull())
                    return Status::Unavailable;
                if (!live->SendDduiUpdate(*form.ddui, e.wirePath, value))
                    return Status::Failed;
            }
            e = std::move(next);
            form.model.focus = -1;
            form.model.openDropdown = -1;
            form.signature.clear();
            return Status::Ok;
        }
        case Op::FormSubmit: {
            const auto q = r.read<abi::FormSubmitRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || form.book || form.answeredUntil ||
                form.closing || form.queuedChoice || !q.token || q.token != form.formToken)
                return Status::Unavailable;
            if (form.ddui || form.model.type != ui::FormModel::Type::Custom)
                return Status::Unavailable;
            form.queuedChoice = -2;
            return Status::Ok;
        }
        case Op::FormPress: {
            const auto q = r.read<abi::FormPressRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || form.book || form.answeredUntil ||
                form.closing || form.queuedChoice || !q.token || q.token != form.formToken)
                return Status::Unavailable;
            if (q.field >= form.model.elements.size())
                return Status::BadArguments;
            auto& e = form.model.elements[q.field];
            if (e.disabled || !e.visible)
                return Status::Denied;
            using Kind = ui::FormElement::Kind;
            if (!form.ddui || e.kind != Kind::Button || e.wirePath.empty())
                return Status::Unavailable;
            return live->SendDduiUpdate(*form.ddui, e.wirePath, json::Value(true)) ? Status::Ok
                                                                                   : Status::Failed;
        }
        case Op::BookEditState: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || !form.book || form.saveDraft ||
                form.book->signing || !form.book->pendingUrl.empty())
                return Status::Unavailable;
            auto& editor = *form.book;
            auto& doc = editor.document;
            if (!live->ServerUi().BookOpen(doc.token, live->World().Serial()))
                return Status::Unavailable;
            if (!doc.editable)
                return Status::Unavailable;
            w.write(abi::BookEditStateResponse{doc.token, static_cast<uint32_t>(editor.page),
                                               static_cast<uint32_t>(doc.pages.size()),
                                               static_cast<uint32_t>(book::PageLimit(doc.edition))});
            return Status::Ok;
        }
        case Op::BookPageSet: {
            const auto q = r.read<abi::BookPageSetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || !form.book || form.saveDraft ||
                form.book->signing || !form.book->pendingUrl.empty())
                return Status::Unavailable;
            auto& editor = *form.book;
            auto& doc = editor.document;
            if (!live->ServerUi().BookOpen(doc.token, live->World().Serial()))
                return Status::Unavailable;
            if (!doc.editable || q.token != doc.token)
                return Status::Denied;
            if (q.page > doc.pages.size() || q.page >= book::kMaxPages ||
                !book::ValidText(q.text, book::PageLimit(doc.edition), true,
                                 doc.edition == book::Edition::Bedrock))
                return Status::BadArguments;
            if (q.page == doc.pages.size())
                doc.pages.emplace_back();
            auto& page = doc.pages[q.page];
            if (!page.actions.empty())
                return Status::Denied;
            page.text = q.text;
            editor.page = editor.spread ? q.page - (q.page % 2) : q.page;
            editor.Focus(static_cast<int>(q.page));
            form.signature.clear();
            return Status::Ok;
        }
        case Op::BookSave: {
            const auto q = r.read<abi::BookSaveRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || !form.book || form.saveDraft ||
                form.book->signing || !form.book->pendingUrl.empty())
                return Status::Unavailable;
            auto& editor = *form.book;
            auto& doc = editor.document;
            if (!live->ServerUi().BookOpen(doc.token, live->World().Serial()))
                return Status::Unavailable;
            if (!doc.editable || q.token != doc.token)
                return Status::Denied;
            form.signDraft = false;
            form.saveDraft = doc.token;
            return Status::Ok;
        }
        case Op::BookStep: {
            const auto q = r.read<abi::BookStepRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto* live = OwnedSession();
            if (!live || live->Observers().replayMode || !form.IsOpen() || !form.book || form.saveDraft ||
                form.book->signing || !form.book->pendingUrl.empty())
                return Status::Unavailable;
            auto& editor = *form.book;
            auto& doc = editor.document;
            if (!live->ServerUi().BookOpen(doc.token, live->World().Serial()))
                return Status::Unavailable;
            if (q.token != doc.token || (q.direction != -1 && q.direction != 1))
                return Status::BadArguments;
            const auto old = editor.page;
            editor.Step(q.direction);
            if (old != editor.page)
                live->TurnBookPage(doc.token, editor.page);
            form.signature.clear();
            return Status::Ok;
        }
        case Op::FrameTraceRead: {
            const auto q = r.read<abi::FrameTraceReadRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (!q.limit || q.limit > 256)
                return Status::BadArguments;
            if (!pluginProfiler)
                return Status::Unavailable;
            abi::ClientTrace result;
            pluginProfiler->Trace(
                q.after, q.limit,
                [&](const char* name) {
                    result.stages.emplace_back(name);
                },
                [&](const frame::Profiler::Sample& sample) {
                    result.frames.push_back({sample.sequence,
                                             sample.ms,
                                             sample.measured,
                                             {sample.stages.begin(), sample.stages.end()}});
                });
            w.write(result);
            return Status::Ok;
        }
        case Op::BenchmarkStart: {
            const auto q = r.read<abi::BenchmarkStartRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;

#ifdef PERLIN_SINGLEPLAYER
            if (session || benchmark || queuedBenchmark || singleplayerServer.Running() ||
                !benchmarkCliStarted)
                return Status::Unavailable;
            if (!q.seconds || q.seconds > 300 || q.warmup > 120 || q.distance < 2 || q.distance > 128 ||
                q.actors > 10000)
                return Status::BadArguments;
            const auto preset = std::ranges::find_if(bench::presets, [&](const auto& v) {
                return q.scene == v.name;
            });
            if (preset == std::end(bench::presets))
                return Status::NotFound;
            bench::Settings settings;
            settings.scene = preset->id;
            settings.seed = q.seed;
            settings.seconds = q.seconds;
            settings.warmupSeconds = q.warmup;
            settings.requestedDistance = static_cast<int>(q.distance);
            settings.sceneActors = static_cast<int>(q.actors);
            queuedBenchmark = std::move(settings);
#else
            (void)q;
            return Status::Unavailable;
#endif

            return Status::Ok;
        }
        case Op::BenchmarkGet: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            auto result = pluginBenchmark;
            if (queuedBenchmark)
                result = {1};
            if (benchmark) {
                const auto& run = benchmark->Current();
                result.phase = static_cast<uint32_t>(run.Current());
                result.elapsed = run.Elapsed();
                result.frames = run.FrameTimes().size();
            }
            w.write(result);
            return Status::Ok;
        }
        case Op::LocalWorldStatus: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::LocalWorldInfo result;
#ifdef PERLIN_SINGLEPLAYER
            const auto status = singleplayerServer.Status();
            result = {singleplayerServer.Running(), status.starting, status.text, status.progress,
                      Clock::now() < pluginPauseUntil};
#endif
            w.write(result);
            return Status::Ok;
        }
        case Op::LocalWorldPause: {
            const auto q = r.read<abi::LocalWorldPauseRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;

#ifdef PERLIN_SINGLEPLAYER
            auto* live = OwnedSession();
            if (!live || !inSingleplayer || !singleplayerServer.Running() || live->Observers().replayMode ||
                !live->Connection().InGame())
                return Status::Unavailable;
            if (q.ticks > 200)
                return Status::BadArguments;
            pluginPauseUntil = Clock::now() + std::chrono::milliseconds(q.ticks * 50);

#else
            (void)q;
            return Status::Unavailable;
#endif

            return Status::Ok;
        }
        case Op::LocalWorldCommand: {
            const auto q = r.read<abi::LocalWorldCommandRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;

#ifdef PERLIN_SINGLEPLAYER
            auto* live = OwnedSession();
            if (!live || !inSingleplayer || !singleplayerServer.Running() || live->Observers().replayMode ||
                !live->Connection().InGame())
                return Status::Unavailable;
            auto command = q.command;
            if (command.starts_with('/'))
                command.erase(0, 1);
            if (command.empty() || command.size() > 512 ||
                command.find_first_of("\r\n\0", 0, 3) != std::string::npos)
                return Status::BadArguments;
            if (!live->SendCommand(command))
                return Status::Failed;

#else
            (void)q;
            return Status::Unavailable;
#endif

            return Status::Ok;
        }
        case Op::InstalledPacks: {
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            abi::InstalledPacksResponse result;
            for (const auto& name : LocalPacks())
                result.packs.push_back({name, std::ranges::contains(options.texturePacks, name)});
            w.write(result);
            return Status::Ok;
        }
        case Op::PackStackSet: {
            const auto q = r.read<abi::PackStackSetRequest>();
            if (!r.Ok() || r.Remaining())
                return Status::BadArguments;
            if (q.names.size() > 128)
                return Status::BadArguments;
            const auto found = LocalPacks();
            std::set<std::string> seen;
            for (const auto& name : q.names)
                if (!found.contains(name) || !seen.insert(name).second)
                    return Status::BadArguments;
            packManager.CommitTexturePacks(q.names);
            pause.packUi.pendingInit = false;
            return Status::Ok;
        }
        default:
            if (const auto done = pluginScreenOp(op, r, w); done != Status::UnknownOp)
                return done;
            return pluginSystemOp(op, r, w);
        }
    }
}
