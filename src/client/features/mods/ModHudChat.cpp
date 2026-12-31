#include "client/features/mods/ModHudState.hpp"

#include "client/systems/input/Input.hpp"
#include "client/systems/multiplayer/GameSession.hpp"
#include "client/ui/ChatLog.hpp"
#include "util/Clock.hpp"
#include "world/level/block/Blocks.hpp"
#include <perlin/host.hpp>

namespace perlin {
    using abi::Op;
    using abi::Status;
    using mods::CallContext;
    using namespace mods::hud_logic;

    namespace {
        constexpr uint64_t kShownTicks = 200; // a line fades out after this time while chat is closed
        constexpr size_t kMaxChatStyles = 512, kMaxOffers = 300, kMaxQuestions = 64;

        bool ValidOffers(const std::vector<std::string>& entries) {
            return entries.size() <= kMaxOffers &&
                   std::ranges::none_of(entries, [](const std::string& entry) {
                       return entry.empty() || entry.size() > ui::ChatLog::kMaxInput || HasControl(entry) ||
                              entry.contains('\n');
                   });
        }
    }

    void ModHost::ModHudState::SetupChat(ModHost& host) {
        auto& scope = host.scope;
        const auto open = [&host] {
            return host.CurrentScreen() == abi::Screen::Chat || host.deps.chat.IsOpen();
        };

        scope.Handle<Op::ChatShow>(
            [this, &host](CallContext& ctx,
                          const abi::ChatShowRequest& r) -> abi::host::Result<abi::ChatShowResponse> {
                if (!ChatText(r.parts, 0))
                    return std::unexpected(Status::BadArguments);
                const uint64_t id = host.deps.chat.ReserveId();
                {
                    std::lock_guard lock(mutex);
                    chatPending.insert(id);
                    if (std::ranges::contains(r.parts, abi::ChatClick::Plugin, &abi::ChatPart::click))
                        chatOwners[id] = ctx.plugin;
                }
                host.scope.PostMain([this, &host, id, text = *ChatText(r.parts, id)] {
                    host.deps.chat.AddLocalMessage(id, text, host.deps.hudTicks());
                    PublishChat(host);
                    std::lock_guard lock(mutex);
                    chatPending.erase(id);
                });
                return abi::ChatShowResponse{id};
            });

        scope.Handle<Op::ChatLinesGet>([this, &host](CallContext&, const abi::ChatLinesGetRequest& r) {
            abi::ChatLinesGetResponse out;
            std::lock_guard lock(mutex);
            const uint64_t now = host.deps.hudTicks();
            const float scale = chat.place.scale;
            for (const auto& line : chat.lines) {
                if (out.lines.size() >= r.count)
                    break;
                abi::ChatLineInfo info;
                info.id = line.id;
                info.text = line.text;
                info.sender = ChatSender(line.text);
                const uint64_t age = now - std::min(now, line.added);
                info.ageMs = static_cast<uint32_t>(std::min<uint64_t>(age * 50, UINT32_MAX));
                const auto scroll = static_cast<int>(chat.place.scroll);
                const int low = line.row - scroll;
                info.visible = line.rows > 0 && low + line.rows > 0 && low < chat.place.page &&
                               (chat.place.open || age < kShownTicks);
                info.x = chat.place.gutter;
                info.y = chat.place.RowTop(line.row + std::max(1, line.rows) - 1);
                info.width = (line.width + 8) * scale;
                info.height = static_cast<float>(std::max(1, line.rows)) * chat.place.RowHeight();
                out.lines.push_back(std::move(info));
            }
            return out;
        });

        scope.Handle<Op::ChatLineEdit>([this, &host](CallContext& ctx, const abi::ChatLineEditRequest& r) {
            auto text = ChatText(r.parts, r.id);
            if (!text)
                return Status::BadArguments;
            {
                std::lock_guard lock(mutex);
                if (!HasLine(r.id))
                    return Status::NotFound;
                if (std::ranges::contains(r.parts, abi::ChatClick::Plugin, &abi::ChatPart::click))
                    chatOwners[r.id] = ctx.plugin;
                else
                    chatOwners.erase(r.id);
            }
            host.scope.PostMain([this, &host, id = r.id, text = std::move(*text)] {
                host.deps.chat.EditMessage(id, text);
                PublishChat(host);
            });
            return Status::Ok;
        });

        scope.Handle<Op::ChatLineRemove>([this, &host](CallContext&, const abi::ChatLineRemoveRequest& r) {
            if (r.ids.size() > 1024)
                return Status::BadArguments;
            {
                std::lock_guard lock(mutex);
                if (!r.ids.empty() && std::ranges::none_of(r.ids, [&](uint64_t id) {
                        return HasLine(id);
                    }))
                    return Status::NotFound;
            }
            host.scope.PostMain([this, &host, ids = r.ids] {
                if (ids.empty())
                    host.deps.chat.Clear();
                for (const uint64_t id : ids)
                    host.deps.chat.RemoveMessage(id);
                PublishChat(host);
            });
            return Status::Ok;
        });

        scope.Handle<Op::ChatLineStylesSet>([this](CallContext& ctx, const abi::ChatLineStylesSetRequest& r) {
            if (r.styles.size() > kMaxChatStyles)
                return Status::BadArguments;
            for (const abi::ChatLineStyle& style : r.styles)
                if (!Finite(style.dx, style.dy, style.scale, style.alpha) || style.scale <= 0 ||
                    style.scale > 16)
                    return Status::BadArguments;
            std::lock_guard lock(mutex);
            if (r.styles.empty())
                chatStyles.erase(ctx.plugin);
            else
                chatStyles[ctx.plugin] = r.styles;
            chatStylesChanged = true;
            return Status::Ok;
        });

        scope.Handle<Op::ChatInputGet>([this](CallContext&) {
            std::lock_guard lock(mutex);
            return abi::ChatInputGetResponse{chat.place.open, chat.input, chat.caret, chat.selection};
        });

        scope.Handle<Op::ChatInputSet>([this, &host, open](CallContext&, const abi::ChatInputSetRequest& r) {
            if (r.text.size() > ui::ChatLog::kMaxInput || HasControl(r.text) || r.text.contains('\n') ||
                r.text.contains("\xC2\xA7"))
                return Status::BadArguments;
            {
                std::lock_guard lock(mutex);
                if (!r.open && !chat.place.open)
                    return Status::Unavailable;
                if (!host.modLive)
                    return Status::Unavailable;
            }
            host.scope.PostMain([this, &host, open, r] {
                ui::ChatLog& log = host.deps.chat;
                if (!open()) {
                    if (!r.open || !host.modLive || host.CurrentScreen() != abi::Screen::None)
                        return;
                    log.SetPlayers(host.modLive->ServerUi().PlayerNames());
                    log.Open("", detail::MsNow());
                    host.deps.input.SetTextMode(true);
                }
                log.SetInput(r.text, r.caret < 0 ? r.text.size() : static_cast<size_t>(r.caret));
                PublishChat(host);
            });
            return Status::Ok;
        });

        scope.Handle<Op::ChatViewGet>([this](CallContext&) {
            std::lock_guard lock(mutex);
            const ChatPlace& place = chat.place;
            abi::ChatView view;
            view.x = place.gutter;
            view.width = static_cast<float>(chat.width + 8) * place.scale;
            const int rows = place.atTop ? std::max(1, place.topRows) : place.page;
            view.height = static_cast<float>(rows) * place.RowHeight();
            view.y = place.atTop ? place.AreaTop() : place.AreaTop() + 180.0f - view.height;
            view.visibleLines = place.page;
            view.scroll = place.scroll;
            view.open = place.open;
            return view;
        });

        scope.Handle<Op::ChatScrollSet>([this, &host](CallContext&, const abi::ChatScrollSetRequest& r) {
            if (!Finite(r.lines) || r.lines < 0 || r.smoothMs > 60000)
                return Status::BadArguments;
            {
                std::lock_guard lock(mutex);
                if (!chat.place.open)
                    return Status::Unavailable;
            }
            host.scope.PostMain([&host, r] {
                if (host.deps.chat.IsOpen())
                    host.deps.chat.ScrollTo(r.lines, r.smoothMs, detail::MsNow());
            });
            return Status::Ok;
        });

        scope.Handle<Op::ChatSuggestionsSet>(
            [this, &host](CallContext& ctx, const abi::ChatSuggestionsSetRequest& r) {
                if (!ValidOffers(r.entries) || r.replaceFrom < 0 ||
                    r.replaceFrom > static_cast<int32_t>(ui::ChatLog::kMaxInput))
                    return Status::BadArguments;
                {
                    std::lock_guard lock(mutex);
                    if (!chat.place.open)
                        return Status::Unavailable;
                    offersOwner = r.entries.empty() ? std::string{} : ctx.plugin;
                }
                host.scope.PostMain([&host, r] {
                    host.deps.chat.SetOffers(r.entries, static_cast<size_t>(r.replaceFrom));
                });
                return Status::Ok;
            });

        scope.Handle<Op::CommandArguments>(
            [this, &host](CallContext& ctx, const abi::CommandArgumentsRequest& r) {
                if (r.name.empty() || r.name.size() > 64 || !ValidForms(r.forms))
                    return Status::BadArguments;
                if (std::ranges::none_of(host.deps.manager.Commands(), [&](const mods::PluginCommand& c) {
                        return c.plugin == ctx.plugin && c.name == r.name;
                    }))
                    return Status::NotFound;
                {
                    std::lock_guard lock(mutex);
                    if (r.forms.empty())
                        commands.erase(r.name);
                    else
                        commands[r.name] = {ctx.plugin, r.forms};
                }
                host.scope.PostMain([&host] {
                    host.commandsPublished = false;
                });
                return Status::Ok;
            });

        scope.Handle<Op::CommandSuggestReply>(
            [this, &host](CallContext& ctx, const abi::CommandSuggestReplyRequest& r) {
                if (!ValidOffers(r.entries))
                    return Status::BadArguments;
                std::string before;
                {
                    std::lock_guard lock(mutex);
                    const auto asked = questions.find(r.token);
                    if (asked == questions.end() || asked->second.plugin != ctx.plugin)
                        return Status::NotFound;
                    before = std::move(asked->second.before);
                    questions.erase(asked);
                }
                host.scope.PostMain([&host, before, r] {
                    host.deps.chat.Answer(before, r.entries);
                });
                return Status::Ok;
            });
    }

    void ModHost::ModHudState::PublishChat(ModHost& host) {
        const ui::ChatLog& log = host.deps.chat;
        const ui::HudState& hud = host.deps.hudState;
        const ui::ChatLog::Layout& layout = log.CurrentLayout();
        const bool changed = chatRevision != log.Revision() + 1;
        std::vector<ui::ChatLog::MessageView> lines;
        if (changed)
            lines = log.Messages();
        const uint64_t now = host.deps.hudTicks();

        std::lock_guard lock(mutex);
        if (changed) {
            chat.lines = std::move(lines);
            chatRevision = log.Revision() + 1;
            std::erase_if(chatOwners, [&](const auto& owner) {
                return !HasLine(owner.first);
            });
        }
        ChatPlace& place = chat.place;
        place.guiHeight = static_cast<float>(host.modGuiH);
        place.scale = layout.scale;
        place.lineHeight = static_cast<float>(layout.lineHeight);
        place.open = log.IsOpen();
        place.page = std::max(1, place.open ? layout.focusedLines : layout.unfocusedLines);
        place.gutter = place.open && log.MaxScroll() > 0 ? ui::kChatGutter : 0.0f;
        place.scroll = log.ScrollPosition();
        place.atTop = !host.deps.options.chat.bottom && !place.open;
        place.belowDoll = hud.chatBelowDoll;
        place.topRows = 0;
        for (const auto& line : chat.lines)
            if (line.rows > 0 && now - std::min(now, line.added) < kShownTicks)
                place.topRows = std::max(place.topRows, std::min(place.page, line.row + line.rows));
        chat.width = std::max(1, static_cast<int>(static_cast<float>(layout.width) / layout.scale));
        const bool hidden = mods::hud_logic::AsksPassword(log.Input());
        chat.input = hidden ? std::string() : log.Input();
        chat.caret = hidden ? 0 : static_cast<int>(log.Caret());
        chat.selection = chat.caret;
        if (!hidden && hud.chatSelEnd > hud.chatSelStart)
            chat.selection = hud.chatSelEnd == chat.caret ? hud.chatSelStart : hud.chatSelEnd;
    }

    void ModHost::ModHudState::RaiseChatEvents(ModHost& host) {
        auto& mm = host.deps.manager;
        ui::ChatLog& log = host.deps.chat;
        const auto added = log.AddedAfter(chatSerial);
        // Lines from before the first plugin are history.
        if (chatFollowed && mm.WantsEvent(abi::Event::ChatLineAdded))
            for (const auto& line : added)
                mm.Dispatch<abi::Event::ChatLineAdded>({line.id, line.text, ChatSender(line.text)});
        chatFollowed = true;

        if (log.IsOpen() ? !inputWasOpen || log.Input() != lastInput || log.Caret() != lastCaret
                         : inputWasOpen) {
            const bool changed = log.IsOpen() || !lastInput.empty();
            inputWasOpen = log.IsOpen();
            lastInput = log.Input();
            lastCaret = log.Caret();
            if (changed && mm.WantsEvent(abi::Event::ChatInputChanged) &&
                !mods::hud_logic::AsksPassword(lastInput))
                mm.Dispatch<abi::Event::ChatInputChanged>({lastInput, static_cast<int32_t>(lastCaret)});
        }

        if (auto question = log.TakeQuestion()) {
            abi::EventCommandSuggest event;
            std::string plugin;
            {
                std::lock_guard lock(mutex);
                const auto command = commands.find(question->name);
                if (command == commands.end())
                    return;
                plugin = command->second.plugin;
                event.token = ++nextQuestion;
                questions[event.token] = {plugin, question->before};
                if (questions.size() > kMaxQuestions)
                    questions.erase(questions.begin());
            }
            event.name = question->name;
            event.args = question->args;
            event.index = static_cast<int32_t>(question->index);
            event.word = question->word;
            mm.DispatchTo(plugin, abi::Event::CommandSuggest,
                          abi::host::Encode<abi::Event::CommandSuggest>(event));
        }
    }

    void ModHost::ModHudState::PumpChat(ModHost& host, GameSession*) {
        ui::ChatLog& log = host.deps.chat;
        log.UpdateScroll(detail::MsNow());
        std::optional<ui::ChatLog::LineViews> views;
        bool dropOffers = false;
        {
            std::lock_guard lock(mutex);
            if (std::exchange(chatStylesChanged, false)) {
                views.emplace();
                for (const auto& [plugin, styles] : chatStyles)
                    for (const abi::ChatLineStyle& style : styles)
                        (*views)[style.id] = Combine((*views)[style.id], style);
            }
            dropOffers = std::exchange(offersDropped, false);
        }
        if (views)
            log.SetLineViews(std::move(*views));
        if (dropOffers)
            log.SetOffers({}, 0);
        if (!host.deps.manager.HasPlugins()) {
            chatFollowed = false;
            return;
        }
        PublishChat(host);
        RaiseChatEvents(host);
    }

    void ModHost::ModHudState::DropChat(const std::string& plugin) {
        std::lock_guard lock(mutex);
        chatStylesChanged |= chatStyles.erase(plugin) > 0;
        std::erase_if(chatOwners, [&](const auto& owner) {
            return owner.second == plugin;
        });
        std::erase_if(commands, [&](const auto& command) {
            return command.second.plugin == plugin;
        });
        std::erase_if(questions, [&](const auto& question) {
            return question.second.plugin == plugin;
        });
        if (offersOwner == plugin && !plugin.empty()) {
            offersOwner.clear();
            offersDropped = true;
        }
    }

    std::vector<std::vector<ui::CommandParam>> ModHost::ModHudState::Forms(const mods::PluginCommand& command,
                                                                           GameSession* live) {
        std::vector<abi::CommandForm> forms;
        {
            std::lock_guard lock(mutex);
            const auto found = commands.find(command.name);
            if (found != commands.end() && found->second.plugin == command.plugin)
                forms = found->second.forms;
        }
        // Without forms the arguments are free text.
        if (forms.empty())
            return {{}};
        const auto needs = [&](abi::CommandArgKind kind) {
            return std::ranges::any_of(forms, [&](const abi::CommandForm& form) {
                return std::ranges::contains(form.args, kind, &abi::CommandArg::kind);
            });
        };
        std::vector<std::string> items, blocks;
        if (live && needs(abi::CommandArgKind::Item))
            items = live->ItemNameList();
        if (needs(abi::CommandArgKind::Block))
            blocks = BlockRegistry::Instance().GameNames();
        std::vector<std::vector<ui::CommandParam>> out;
        for (const abi::CommandForm& form : forms)
            out.push_back(CommandParams(form, {&items, &blocks}));
        return out;
    }

    bool ModHost::ClickModChat(const std::string& link, bool right, GameSession* live) {
        if (link.starts_with("run:")) {
            const std::string text = link.substr(4);
            if (right || !live || InterceptOutgoing(live, text))
                return true;
            if (text.starts_with('/'))
                live->SendCommand(text.substr(1));
            else
                live->SendChat(text);
            return true;
        }
        const size_t end = link.find(':', 5);
        if (!hudArea || !link.starts_with("call:") || end == std::string::npos)
            return false;
        const uint64_t id = std::strtoull(link.c_str() + 5, nullptr, 10);
        std::string plugin;
        {
            std::lock_guard lock(hudArea->mutex);
            const auto owner = hudArea->chatOwners.find(id);
            if (owner == hudArea->chatOwners.end())
                return false;
            plugin = owner->second;
        }
        deps.manager.DispatchTo(
            plugin, abi::Event::ChatClicked,
            abi::host::Encode<abi::Event::ChatClicked>({id, link.substr(end + 1), right}));
        return true;
    }
}
