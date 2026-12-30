#include "client/ui/ChatLog.hpp"
#include "client/ui/ChatRows.hpp"
#include "client/ui/ChatMentions.hpp"
#include "client/ui/UiExpr.hpp"
#include "client/systems/text/FormatCodes.hpp"
#include "client/systems/text/WrapFormattedText.hpp"
#include "client/systems/text/McFont.hpp"
#include "client/ui/TextEdit.hpp"
#include "util/Strings.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <set>

namespace perlin::ui {
    namespace {
        constexpr size_t kVisibleSuggestions = 10;
        constexpr size_t kMaxCommandSuggestions = 300;
        constexpr size_t kMaxServerSuggestionBytes = 1024;
        constexpr float kChatBottomInset = 60.0f;

        bool NamesCommand(const CommandInfo& command, const std::string& lowerName) {
            return str::CompareFolded(command.name, lowerName) == 0 ||
                   std::ranges::any_of(command.aliases, [&](const auto& alias) {
                       return str::CompareFolded(alias, lowerName) == 0;
                   });
        }

        std::string StripJunk(const std::string& in) {
            std::string out;
            out.reserve(in.size());
            for (size_t i = 0; i < in.size();) {
                const size_t start = i;
                uint32_t cp = 0;
                if (!McFont::Next(in, i, cp))
                    break;
                const bool junk = (cp < 0x20 && cp != '\n') || (cp >= 0x7F && cp < 0xA0) || cp == 0xFFFD ||
                                  (cp >= 0xFFF0 && cp <= 0xFFFF) || (cp >= 0x200B && cp <= 0x200F) ||
                                  (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x206F) ||
                                  cp == 0xFEFF || (cp >= 0xD800 && cp <= 0xDFFF);
                if (!junk)
                    out.append(in, start, i - start);
            }
            return out;
        }
    }

    ChatLog::ChatLog() : ChatLog(McFont::Instance()) {}

    ChatLog::ChatLog(const McFont& font) : font(font) {}

    std::vector<std::string> ChatLog::Wrap(const std::string& text, int width) const {
        return WrapFormattedText(font, text, width);
    }

    namespace {
        std::string ColorMentions(const std::string& text, std::string_view localPlayer) {
            if (localPlayer.empty() || !text.contains('@'))
                return text;
            std::string out;
            FormatState state;
            for (size_t i = 0; i < text.size();) {
                const size_t begin = i;
                uint32_t cp = 0;
                if (!McFont::Next(text, i, cp))
                    break;
                if (cp == 0xA7) {
                    uint32_t code = 0;
                    if (McFont::Next(text, i, code))
                        state.Apply(code);
                } else if (cp == '@') {
                    if (const size_t len = mentions::MatchAt(text, begin, localPlayer)) {
                        out += "\xC2\xA7"
                               "e";
                        out.append(text, begin, len);
                        out += "\xC2\xA7"
                               "r";
                        out += state.Codes();
                        i = begin + len;
                        continue;
                    }
                }
                out.append(text, begin, i - begin);
            }
            return out;
        }
    }

    void ChatLog::AddMessage(const std::string& original, uint64_t tick, std::string senderUuid) {
        std::string text = StripJunk(original);
        if (text.contains(" is at ") && !text.starts_with('<') &&
            !text.contains("\xC2\xA7"
                           "a[")) {
            const auto found = FindCoordinates(text);
            for (auto it = found.rbegin(); it != found.rend(); ++it)
                text.replace(it->begin, it->end - it->begin,
                             "\xC2\xA7"
                             "a[" +
                                 it->x + ", " + it->y + ", " + it->z +
                                 "]\xC2\xA7"
                                 "r");
        }
        text = ColorMentions(text, localPlayer);
        messages.push_back({text, original, tick, ++messageId, {}, {}, std::move(senderUuid)});
        OnMessageAdded();
    }

    void ChatLog::AddRichMessage(java::RichChat message, uint64_t tick) {
        // The component spans refer to the formatted source. Do not rewrite it after parsing.
        if (message.deleted && !message.signature.empty()) {
            const auto found = std::ranges::find(messages, message.signature, &Message::signature);
            if (found != messages.end()) {
                messages.erase(found);
                Rewrap();
            }

            return;
        }

        messages.push_back({message.text, message.text, tick, ++messageId, std::move(message.actions),
                            std::move(message.signature), std::move(message.senderUuid)});
        OnMessageAdded();
    }

    void ChatLog::InvalidateRows() {
        // A HUD can be reused across sessions, including at the same tick.
        static std::atomic<uint64_t> next{1};
        rowRevision = next.fetch_add(1, std::memory_order_relaxed);
    }

    void ChatLog::OnMessageAdded() {
        InvalidateRows();
        messages.back().serial = ++addedMessages;
        while (messages.size() > kMaxLines)
            messages.pop_front();
        AppendMessage(messages.back());
        while (lines.size() > kMaxLines)
            lines.pop_front();
        scroll = std::min(scroll, std::max(0, static_cast<int>(lines.size()) - PageLines()));
    }

    void ChatLog::AddLocalMessage(uint64_t id, java::RichChat message, uint64_t tick) {
        messages.push_back({message.text, message.text, tick, id, std::move(message.actions), {}});
        OnMessageAdded();
    }

    bool ChatLog::EditMessage(uint64_t id, java::RichChat message) {
        const auto found = std::ranges::find(messages, id, &Message::id);
        if (found == messages.end())
            return false;
        found->text = found->raw = std::move(message.text);
        found->actions = std::move(message.actions);
        const int kept = scroll;
        Rewrap();
        scroll = std::min(kept, MaxScroll());
        return true;
    }

    bool ChatLog::RemoveMessage(uint64_t id) {
        const auto found = std::ranges::find(messages, id, &Message::id);
        if (found == messages.end())
            return false;
        messages.erase(found);
        const int kept = scroll;
        Rewrap();
        scroll = std::min(kept, MaxScroll());
        return true;
    }

    std::vector<ChatLog::MessageView> ChatLog::Messages() const {
        std::vector<MessageView> out;
        out.reserve(messages.size());
        std::unordered_map<uint64_t, size_t> places;
        for (auto it = messages.rbegin(); it != messages.rend(); ++it) {
            places.emplace(it->id, out.size());
            out.push_back({it->id, it->serial, it->added, it->raw});
        }
        for (size_t i = 0; i < lines.size(); ++i) {
            const Line& line = lines[lines.size() - 1 - i];
            const auto place = places.find(line.message);
            if (place == places.end())
                continue;
            MessageView& view = out[place->second];
            if (!view.rows++)
                view.row = static_cast<int>(i);
            view.width = std::max(view.width, line.image.texture.empty() ? font.Width(line.text)
                                                                         : line.image.x + line.image.width);
        }
        return out;
    }

    std::vector<ChatLog::MessageView> ChatLog::AddedAfter(uint64_t& serial) const {
        std::vector<MessageView> out;
        for (const Message& message : messages)
            if (message.serial > serial)
                out.push_back({message.id, message.serial, message.added, message.raw});
        serial = addedMessages;
        return out;
    }

    void ChatLog::SetInput(const std::string& text, size_t caretByte) {
        if (!open)
            return;
        TextEdit::Focused().Reset();
        input = text;
        caret = std::min(caretByte, input.size());
        while (caret < input.size() && (static_cast<unsigned char>(input[caret]) & 0xC0) == 0x80)
            ++caret;
        historyIndex = -1;
        Recompute();
    }

    void ChatLog::SetOffers(std::vector<std::string> values, size_t from) {
        offers = std::move(values);
        offersFrom = from;
        Recompute();
    }

    bool ChatLog::ApplyOffers() {
        if (offers.empty() || offersFrom > caret)
            return false;
        const std::string_view typed = std::string_view(input).substr(offersFrom, caret - offersFrom);
        std::vector<std::string> fitting;
        for (const std::string& value : offers)
            if (value != typed && mentions::StartsWith(value, typed))
                fitting.push_back(value);
        if (fitting.empty())
            return false;
        suggestions = std::move(fitting);
        suggestWordStart = offersFrom;
        hint.clear();
        return true;
    }

    const CommandInfo* ChatLog::LocalCommand() const {
        if (!input.starts_with('/'))
            return nullptr;
        const size_t end = input.find(' ');
        if (end == std::string::npos || end >= caret)
            return nullptr;
        const std::string name = str::Lower(input.substr(1, end - 1));
        const auto found = std::ranges::find_if(commands, [&](const CommandInfo& command) {
            return command.local && NamesCommand(command, name);
        });
        return found == commands.end() ? nullptr : &*found;
    }

    void ChatLog::Answer(const std::string& before, std::vector<std::string> values) {
        if (!open || caret < before.size() || input.compare(0, before.size(), before) != 0 ||
            input.find(' ', before.size()) < caret)
            return;
        answeredBefore = before;
        answers = std::move(values);
        if (!cycling)
            Recompute();
    }

    void ChatLog::ScrollTo(float target, uint64_t durationMs, uint64_t nowMs) {
        glideFrom = ScrollPosition();
        glideTo = std::clamp(target, 0.0f, static_cast<float>(MaxScroll()));
        glideStart = nowMs;
        glideMs = std::max<uint64_t>(durationMs, 1);
        if (!durationMs)
            UpdateScroll(nowMs + 1);
    }

    void ChatLog::UpdateScroll(uint64_t nowMs) {
        if (!glideMs)
            return;
        const float t = std::min(1.0f, static_cast<float>(nowMs - std::min(nowMs, glideStart)) /
                                           static_cast<float>(glideMs));
        const float eased = 1.0f - (1.0f - t) * (1.0f - t);
        const float at =
            std::clamp(glideFrom + (glideTo - glideFrom) * eased, 0.0f, static_cast<float>(MaxScroll()));
        scroll = static_cast<int>(at);
        scrollPart = at - static_cast<float>(scroll);
        if (t >= 1.0f)
            glideMs = 0;
    }

    void ChatLog::SetLayout(const Layout& next) {
        const int oldWrap = WrapWidth();
        const bool headsChanged = layout.heads != next.heads;
        layout = next;
        layout.scale = std::max(0.05f, layout.scale);
        if (!headsChanged && WrapWidth() == oldWrap)
            return;
        Rewrap();
    }

    void ChatLog::SetChatPresentation(const std::vector<std::string>& expressions,
                                      std::shared_ptr<const Node> rows) {
        if (expressions == visibilityExpressions && rows == chatRows)
            return;
        chatRows = std::move(rows);
        visibilityExpressions = expressions;
        Rewrap();
    }

    void ChatLog::Rewrap() {
        InvalidateRows();
        lines.clear();
        scroll = 0;
        for (const Message& m : messages)
            AppendMessage(m);
        while (lines.size() > kMaxLines)
            lines.pop_front();
    }

    void ChatLog::AppendMessage(const Message& message) {
        wrappingMessage = message.id;
        if (chatRows && message.actions.empty()) {
            auto row = ResolveChatRow(*chatRows, message.raw, static_cast<float>(WrapWidth()));
            if (!row.text.empty()) {
                std::vector<java::ChatAction> actions;
                if (!row.tooltip.empty() || !row.command.empty())
                    actions.push_back({row.begin, row.end, std::move(row.command),
                                       std::make_shared<java::ChatHover>(std::move(row.tooltip))});
                AppendWrapped(row.text, message.added, actions, message.senderUuid, row.centered);
                return;
            }
            if (!row.image.texture.empty()) {
                if (scroll > 0)
                    ++scroll;
                Line line{};
                line.added = message.added;
                line.message = wrappingMessage;
                line.image = std::move(row.image);
                lines.push_back(std::move(line));
                return;
            }
        }
        if (ChatMessageVisible(visibilityExpressions, message.raw))
            AppendWrapped(message.text, message.added, message.actions, message.senderUuid);
    }

    namespace {
        // Plain command examples have no click event. Only offer to fill the
        // input, never to send text supplied by another player. Keep arguments
        // for standalone commands and quoted examples, not surrounding prose.
        std::vector<java::ChatAction> CommandExamples(const std::string& text) {
            std::vector<java::ChatAction> out;
            constexpr size_t limit = 16;
            for (size_t i = 0; i < text.size() && out.size() < limit; ++i) {
                if (text[i] != '/' || i + 1 == text.size() ||
                    !std::isalpha(static_cast<unsigned char>(text[i + 1])))
                    continue;
                const bool colored = i >= 3 && IsFormatCode(text, i - 3);
                const char before = i == 0 ? '\n' : text[i - 1];
                const bool quoted = before == '`' || before == '"';
                if (!colored && !quoted && before != ' ' && before != '\n' && before != '(' && before != '[')
                    continue;
                size_t end = i + 1;
                while (end < text.size()) {
                    const auto c = static_cast<unsigned char>(text[end]);
                    if (!std::isalnum(c) && c != '_' && c != '-' && c != ':')
                        break;
                    ++end;
                }
                if (quoted || before == '\n' || colored) {
                    const auto stop = text.find_first_of("\r\n`\"\xC2", end);
                    if (!quoted || (stop != std::string::npos && text[stop] == before))
                        end = std::min(stop, text.size());
                    while (end > i && text[end - 1] == ' ')
                        --end;
                }
                if (end - i <= ChatLog::kMaxInput)
                    out.push_back({i, end, "java:suggest:" + text.substr(i, end - i)});
                i = end - 1;
            }
            return out;
        }

        struct WrappedUrlCursor {
            size_t index = 0;
            size_t consumed = 0;

            // Match a whole URL or the longest prefix ending at this line break.
            size_t Start(const std::string& piece, size_t offset, const std::string& url) {
                if (const size_t start = piece.find(url, offset); start != std::string::npos) {
                    consumed = url.size();
                    return start;
                }

                constexpr size_t minPrefixBytes = 4;
                for (size_t length = std::min(url.size() - 1, piece.size()); length >= minPrefixBytes;
                     --length) {
                    const size_t start = piece.size() - length;
                    if (piece.compare(start, length, url, 0, length) == 0) {
                        consumed = length;
                        return start;
                    }
                }
                return std::string::npos;
            }

            size_t MatchContinuation(const std::string& piece, size_t offset, const std::string& url) {
                size_t length = 0;
                while (consumed + length < url.size() && offset + length < piece.size() &&
                       piece[offset + length] == url[consumed + length])
                    ++length;
                if (length == 0) {
                    consumed = 0;
                    return std::string::npos;
                }
                consumed += length;
                return offset;
            }
        };
    }

    void ChatLog::AppendWrapped(const std::string& text, uint64_t tick,
                                const std::vector<java::ChatAction>& explicitActions, const std::string& senderUuid,
                                bool centered) {
        const auto examples =
            explicitActions.empty() ? CommandExamples(text) : std::vector<java::ChatAction>{};
        const auto& actions = explicitActions.empty() ? examples : explicitActions;
        const std::vector<std::string> urls = FindUrls(text);
        WrappedUrlCursor cursor;
        std::vector<WrappedSourceRange> ranges;
        const bool showHead = layout.heads && !centered && !senderUuid.empty();
        const int width = std::max(1, WrapWidth() - (showHead ? 10 : 0));
        const auto pieces = WrapFormattedText(font, text, width, actions.empty() ? nullptr : &ranges);
        for (size_t row = 0; row < pieces.size(); ++row) {
            const auto& piece = pieces[row];
            if (scroll > 0)
                scroll++;
            Line line{};
            line.text = piece;
            if (row == 0 && showHead)
                line.sender = senderUuid;
            line.added = tick;
            line.message = wrappingMessage;
            line.centered = centered;
            size_t offset = 0;
            while (cursor.index < urls.size() && offset < piece.size()) {
                const auto& url = urls[cursor.index];
                // Wrapped rows may start with formatting carried over from the previous row.
                while (offset + 3 <= piece.size() && piece.compare(offset, 2, "\xC2\xA7") == 0)
                    offset += 3;
                const size_t previous = cursor.consumed;
                const size_t begin = previous == 0 ? cursor.Start(piece, offset, url)
                                                   : cursor.MatchContinuation(piece, offset, url);
                if (begin == std::string::npos)
                    break;
                offset = begin + (cursor.consumed - previous);
                line.urls.push_back({begin, offset, url});
                if (cursor.consumed < url.size())
                    break;
                ++cursor.index;
                cursor.consumed = 0;
            }
            if (!actions.empty()) {
                const auto& source = ranges[row];
                for (const auto& action : actions) {
                    const size_t begin = std::max(source.begin, action.begin);
                    const size_t end = std::min(source.end, action.end);
                    if (begin < end)
                        line.actions.push_back({begin - source.begin + source.carry,
                                                end - source.begin + source.carry, action.command,
                                                action.hover, action.insertion, action.color});
                }
                // Explicit component actions take precedence over detected URLs.
                std::erase_if(line.urls, [&](const UrlSpan& url) {
                    return std::ranges::any_of(line.actions, [&](const auto& action) {
                        return !action.command.empty() && action.begin < url.end && action.end > url.begin;
                    });
                });
            }
            lines.push_back(std::move(line));
        }
    }

    void ChatLog::SetPlayers(std::vector<std::string> names) {
        if (players == names)
            return;
        players = std::move(names);
        if (open)
            Recompute();
    }

    void ChatLog::Open(const std::string& prefill, uint64_t nowMs) {
        TextEdit::Focused().Reset();
        open = true;
        openedAtMs = nowMs;
        input = prefill;
        caret = input.size();
        historyIndex = -1;
        scroll = 0;
        Recompute();
    }

    void ChatLog::Close() {
        historyDrag.Reset();
        TextEdit::Focused().Reset();
        cycling = false;
        colorsDirty = true;
        open = false;
        pointerX = pointerY = -1;
        input.clear();
        caret = 0;
        scroll = 0;
        StopScroll();
        offers.clear();
        answers.clear();
        answeredBefore.clear();
        question.reset();
        lastQuestion = {};
        historyIndex = -1;
        suggestions.clear();
        hint.clear();
    }

    void ChatLog::Recall(int direction) {
        if (history.empty())
            return;
        if (historyIndex == -1) {
            if (direction > 0)
                return;
            draft = input;
            historyIndex = static_cast<int>(history.size());
        }
        const int next = std::clamp(historyIndex + direction, 0, static_cast<int>(history.size()));
        if (next == historyIndex)
            return;
        historyIndex = next;
        if (historyIndex >= static_cast<int>(history.size())) {
            input = draft;
            historyIndex = -1;
        } else {
            input = history[static_cast<size_t>(historyIndex)];
        }
        caret = input.size();
    }

    std::vector<std::string> ChatLog::FindUrls(const std::string& text) {
        constexpr size_t maxUrls = 8;
        std::vector<std::string> out;
        const auto prefixLength = [&](size_t offset) -> size_t {
            const bool afterCode = offset >= 3 && text.compare(offset - 3, 2, "\xC2\xA7") == 0;
            if (!afterCode && offset > 0 &&
                (std::isalnum(static_cast<unsigned char>(text[offset - 1])) || text[offset - 1] == '/'))
                return 0;
            const auto remaining = std::string_view(text).substr(offset);
            for (std::string_view prefix : {"https://", "http://", "www."})
                if (remaining.starts_with(prefix))
                    return prefix.size();
            return 0;
        };
        for (size_t begin = 0; begin < text.size();) {
            const size_t prefix = prefixLength(begin);
            if (!prefix) {
                ++begin;
                continue;
            }
            size_t end = begin;
            while (end < text.size() && static_cast<unsigned char>(text[end]) > 0x20 &&
                   static_cast<unsigned char>(text[end]) != 0x7f &&
                   static_cast<unsigned char>(text[end]) != 0xC2 && text[end] != '"' && text[end] != '<' &&
                   text[end] != '>')
                ++end;
            while (end > begin && std::strchr(".,;:!?)]}'*", text[end - 1]))
                --end;
            if (end > begin + prefix && out.size() < maxUrls)
                out.push_back(text.substr(begin, end - begin));
            begin = std::max(end, begin + 1);
        }
        return out;
    }

    std::vector<ChatLog::Coordinate> ChatLog::FindCoordinates(const std::string& line) {
        std::vector<Coordinate> out;
        const size_t length = line.size();
        const auto isDigit = [&](size_t offset) {
            return offset < length && std::isdigit(static_cast<unsigned char>(line[offset]));
        };
        const auto skipSpace = [&](size_t offset) {
            while (offset < length && line[offset] == ' ')
                offset++;
            return offset;
        };
        const auto number = [&](size_t offset, std::string& text) -> size_t {
            size_t end = offset;
            if (end < length && line[end] == '-')
                end++;
            if (!isDigit(end))
                return std::string::npos;
            while (isDigit(end))
                end++;
            text = line.substr(offset, end - offset);
            return end;
        };
        for (size_t begin = 0; begin < length;) {
            if (!(isDigit(begin) || (line[begin] == '-' && isDigit(begin + 1))) ||
                (begin > 0 &&
                 (isDigit(begin - 1) || std::isalpha(static_cast<unsigned char>(line[begin - 1]))))) {
                begin++;
                continue;
            }
            std::string x, y = "~", z;
            const size_t afterX = number(begin, x);
            const size_t firstComma = skipSpace(afterX);
            if (firstComma >= length || line[firstComma] != ',') {
                begin = afterX;
                continue;
            }
            const size_t yStart = skipSpace(firstComma + 1);
            size_t afterY = std::string::npos;
            std::string yValue;
            if (yStart < length && line.compare(yStart, 4, "(y?)") == 0) {
                afterY = yStart + 4;
            } else if (yStart < length && line[yStart] == '~') {
                afterY = yStart + 1;
            } else {
                afterY = number(yStart, yValue);
                if (afterY != std::string::npos)
                    y = yValue;
            }
            if (afterY == std::string::npos) {
                begin = afterX;
                continue;
            }
            const size_t secondComma = skipSpace(afterY);
            if (secondComma >= length || line[secondComma] != ',') {
                begin = afterX;
                continue;
            }
            const size_t zStart = skipSpace(secondComma + 1);
            const size_t end = number(zStart, z);
            if (end == std::string::npos) {
                begin = afterX;
                continue;
            }
            Coordinate coordinate;
            coordinate.begin = begin;
            coordinate.end = end;
            coordinate.x = x;
            coordinate.y = y;
            coordinate.z = z;
            coordinate.command = "/tp @s " + x + " " + y + " " + z;
            out.push_back(std::move(coordinate));
            begin = end;
        }
        return out;
    }

    namespace {
        struct CommandArgument {
            std::string_view name;
            size_t index = 0;
        };

        // Completion counts space-separated words. Coloring groups quoted and nested arguments.
        CommandArgument ArgumentContext(std::string_view input, size_t wordStart) {
            CommandArgument context;
            size_t offset = 1; // Skip the slash.
            while (offset < wordStart) {
                while (offset < wordStart && input[offset] == ' ')
                    ++offset;
                const size_t begin = offset;
                while (offset < wordStart && input[offset] != ' ')
                    ++offset;
                if (offset == begin)
                    break;
                if (context.name.empty())
                    context.name = input.substr(begin, offset - begin);
                else
                    ++context.index;
            }
            return context;
        }

        bool Matches(std::string_view candidate, std::string_view prefix) {
            if (mentions::StartsWith(candidate, prefix))
                return true;
            const size_t colon = candidate.find(':');
            return colon != std::string_view::npos &&
                   mentions::StartsWith(candidate.substr(colon + 1), prefix);
        }
    }

    void ChatLog::Recompute() {
        colorsDirty = true;
        suggestions.clear();
        hint.clear();
        suggestIndex = 0;
        suggestOffset = 0;
        suggestWordStart = caret;
        cycling = false;
        mentionSuggestions = false;
        if (open && ApplyOffers())
            return;
        if (!open || input.empty() || caret == 0)
            return;
        if (input.front() != '/') {
            auto found = mentions::Complete(input, caret, players);
            if (!found.values.empty()) {
                mentionSuggestions = true;
                suggestWordStart = found.start;
                suggestions = std::move(found.values);
            }
            return;
        }
        const size_t space = input.find_last_of(' ', caret - 1);
        const size_t wordStart = space == std::string::npos ? 1 : space + 1;
        if (wordStart > caret)
            return;
        suggestWordStart = wordStart;
        const std::string prefix = str::Lower(input.substr(wordStart, caret - wordStart));
        if (serverCompletion && !LocalCommand())
            return;
        std::vector<std::string> found;
        if (wordStart == 1) {
            for (const CommandInfo& command : commands) {
                if (Matches(command.name, prefix))
                    found.push_back(command.name);
                for (const auto& alias : command.aliases)
                    if (Matches(alias, prefix))
                        found.push_back(alias);
            }
        } else {
            const auto context = ArgumentContext(input, wordStart);
            if (context.name.empty())
                return;
            const auto name = str::Lower(std::string(context.name));
            std::set<std::string> seen;
            const auto offer = [&](const std::string& value) {
                if (Matches(value, prefix) && seen.insert(value).second)
                    found.push_back(value);
            };
            for (const CommandInfo& command : commands) {
                if (!NamesCommand(command, name))
                    continue;
                for (const auto& overload : command.overloads) {
                    const bool rest = !overload.empty() && overload.back().rest;
                    if (context.index >= overload.size() && !rest)
                        continue;
                    const CommandParam& parameter = overload[std::min(context.index, overload.size() - 1)];
                    if (hint.empty())
                        hint = parameter.optional ? "[" + parameter.name + "]" : "<" + parameter.name + ">";
                    for (const auto& value : parameter.values)
                        offer(value);
                    if (parameter.players)
                        for (const auto& player : players)
                            offer(!player.contains(' ') ? player : "\"" + player + "\"");
                    if (parameter.asked) {
                        const std::string before = input.substr(0, wordStart);
                        if (answeredBefore == before)
                            for (const auto& value : answers)
                                offer(value);
                        const size_t args = std::min(before.size(), 2 + context.name.size());
                        Question next{before, command.name, before.substr(args) + input.substr(wordStart),
                                      input.substr(wordStart, caret - wordStart), context.index};
                        if (next != lastQuestion)
                            question = lastQuestion = std::move(next);
                    }
                    if (!parameter.target)
                        continue;
                    for (const char* selector : {"@s", "@p", "@a", "@r", "@e", "@initiator"})
                        offer(selector);
                    for (const auto& player : players)
                        offer(!player.contains(' ') ? player : "\"" + player + "\"");
                }
            }
        }
        std::ranges::sort(found, [&](const std::string& a, const std::string& b) {
            const bool directA = mentions::StartsWith(a, prefix);
            const bool directB = mentions::StartsWith(b, prefix);
            if (directA != directB)
                return directA;
            return str::CompareFolded(a, b) < 0;
        });
        if (found.size() > kMaxCommandSuggestions)
            found.resize(kMaxCommandSuggestions);
        if (found.size() == 1 && str::CompareFolded(found[0], prefix) == 0)
            found.clear();
        suggestions = std::move(found);
        if (!suggestions.empty())
            hint.clear();
    }

    void ChatLog::ApplyServerCompletion(const std::string& requested, std::vector<std::string> values) {
        if (!serverCompletion || !open || requested != input.substr(0, caret))
            return;
        const size_t space = requested.find_last_of(' ');
        suggestWordStart = space == std::string::npos ? 0 : space + 1;
        // Vanilla returns complete replacement words, including the slash for commands.
        if (values.size() > kMaxCommandSuggestions)
            values.resize(kMaxCommandSuggestions);
        std::erase_if(values, [](const auto& v) {
            return v.empty() || v.size() > kMaxServerSuggestionBytes ||
                   v.find_first_of("\r\n") != std::string::npos;
        });
        suggestions = std::move(values);
        hint.clear();
        suggestIndex = suggestOffset = 0;
        cycling = false;
        mentionSuggestions = false;
        if (!suggestions.empty() && ApplySuggestion(0))
            cycling = true;
    }
    bool ChatLog::ApplySuggestion(size_t index) {
        if (index >= suggestions.size() || suggestWordStart > caret || caret > input.size())
            return false;
        const std::string& value = suggestions[index];
        size_t end = caret;
        if (mentionSuggestions && !cycling) {
            end = mentions::ReplacementEnd(input, suggestWordStart, caret, value);
            // If the cursor is inside another complete roster name, replace that whole name.
            for (const auto& player : players) {
                const size_t match = mentions::MatchAt(input, suggestWordStart, player);
                if (match)
                    end = std::max(end, suggestWordStart + match);
            }
        }
        if (mentions::CharacterCount(input) -
                mentions::CharacterCount(
                    std::string_view(input).substr(suggestWordStart, end - suggestWordStart)) +
                mentions::CharacterCount(value) >
            kMaxInput)
            return false;
        TextEdit::Focused().ReplaceRange(input, caret, suggestWordStart, end, value);
        colorsDirty = true;
        return true;
    }

    bool ChatLog::ChooseVisibleSuggestion(size_t row) {
        if (!open || row >= kVisibleSuggestions || suggestOffset + row >= suggestions.size())
            return false;
        suggestIndex = suggestOffset + row;
        if (!ApplySuggestion(suggestIndex))
            return false;
        cycling = true;
        return true;
    }

    bool ChatLog::DragHistory(float guiH, float x, float y, bool pressed, bool down) {
        if (!open) {
            historyDrag.Reset();
            return false;
        }
        pointerX = x;
        pointerY = y;
        pointerGuiH = guiH;
        const int total = static_cast<int>(lines.size()), page = PageLines();
        const int range = std::max(0, total - page);
        const auto bar = ChatHistoryScrollbar(total, page, scroll, static_cast<float>(layout.lineHeight),
                                              layout.scale, guiH - kChatBottomInset);
        int offset = range - scroll;
        const bool consumed = historyDrag.Update(bar, x, y, pressed, down, offset);
        if (consumed) {
            scroll = std::clamp(range - offset, 0, range);
            StopScroll();
        }
        return consumed;
    }

    ChatLog::Result ChatLog::Type(const std::vector<InputManager::Typed>& typed, float wheel) {
        Result r;
        if (std::isfinite(wheel) && wheel != 0.0f) {
            const int step = static_cast<int>(std::copysign(
                std::clamp(std::round(std::abs(wheel) * std::clamp(layout.scrollSpeed, 1, 12)), 1.f, 10000.f),
                wheel));
            StopScroll();
            scroll = std::clamp(scroll + step, 0, std::max(0, static_cast<int>(lines.size()) - PageLines()));
        }
        for (const auto& t : typed) {
            if (!t.character && (t.key == Key::Tab) && !suggestions.empty()) {
                if (cycling)
                    suggestIndex = t.shift ? (suggestIndex + suggestions.size() - 1) % suggestions.size()
                                           : (suggestIndex + 1) % suggestions.size();
                if (ApplySuggestion(suggestIndex))
                    cycling = true;
                continue;
            }
            if (!t.character && t.key == Key::Tab && serverCompletion && !LocalCommand()) {
                if (caret)
                    r.completion = input.substr(0, caret);
                continue;
            }
            if (!t.character && (t.key == Key::Up || t.key == Key::Down) && suggestions.size() > 1) {
                const size_t n = suggestions.size();
                suggestIndex = t.key == Key::Down ? (suggestIndex + 1) % n : (suggestIndex + n - 1) % n;
                continue;
            }
            cycling = false;
            {
                TextLimits limits;
                limits.maxChars = kMaxInput;
                limits.accept = [](uint32_t cp) {
                    return cp != 0xA7;
                };
                if (TextEdit::Focused().Apply(t, input, caret, limits)) {
                    Recompute();
                    continue;
                }
            }
            switch (t.key) {
            case Key::Escape:
                r.close = true;
                return r;
            case Key::Enter: {
                r.close = true;
                r.send = !input.empty();
                r.text = input;
                if (r.send) {
                    if (history.empty() || history.back() != input)
                        history.push_back(input);
                    while (history.size() > kMaxHistory)
                        history.erase(history.begin());
                }
                return r;
            }
            case Key::Up:
                Recall(-1);
                break;
            case Key::Down:
                Recall(1);
                break;
            case Key::PageUp:
                StopScroll();
                scroll = std::clamp(scroll + PageLines() - 1, 0,
                                    std::max(0, static_cast<int>(lines.size()) - PageLines()));
                break;
            case Key::PageDown:
                StopScroll();
                scroll = std::clamp(scroll - PageLines() + 1, 0,
                                    std::max(0, static_cast<int>(lines.size()) - PageLines()));
                break;
            default:
                break;
            }
            Recompute();
        }
        return r;
    }

    namespace {
        size_t CommandWordEnd(std::string_view input, size_t offset) {
            int depth = 0;
            bool quoted = false;
            while (offset < input.size() && (quoted || depth > 0 || input[offset] != ' ')) {
                const char ch = input[offset++];
                if (ch == '"')
                    quoted = !quoted;
                else if (!quoted && (ch == '[' || ch == '{'))
                    ++depth;
                else if (!quoted && (ch == ']' || ch == '}') && depth > 0)
                    --depth;
            }
            return offset;
        }

        void ColorCommand(const std::string& input, const std::vector<CommandInfo>& commands,
                          std::string& colors) {
            constexpr std::string_view argumentColors = "bead6";
            constexpr char invalid = 'c';
            const size_t start = std::min(input.find_first_not_of(' ', 1), input.size());
            size_t offset = CommandWordEnd(input, start);
            const std::string name = str::Lower(input.substr(start, offset - start));
            size_t maxArgs = 0;
            bool known = commands.empty();
            for (const auto& command : commands) {
                if (!NamesCommand(command, name))
                    continue;
                known = true;
                for (const auto& overload : command.overloads)
                    maxArgs = std::max(maxArgs, !overload.empty() && overload.back().rest ? input.size()
                                                                                          : overload.size());
            }
            if (!known) {
                std::fill(colors.begin() + 1, colors.end(), invalid);
                return;
            }
            size_t index = 0;
            while (offset < input.size()) {
                const size_t begin = input.find_first_not_of(' ', offset);
                if (begin == std::string::npos)
                    break;
                offset = CommandWordEnd(input, begin);
                const char color = !commands.empty() && index >= maxArgs
                                       ? invalid
                                       : argumentColors[index % argumentColors.size()];
                std::fill(colors.begin() + begin, colors.begin() + offset, color);
                ++index;
            }
        }
    }

    void ChatLog::UpdateColors() const {
        if (!colorsDirty)
            return;
        colorsDirty = false;
        inputColors.assign(input.size(), 'r');
        if (input.starts_with('/')) {
            ColorCommand(input, commands, inputColors);
            return;
        }
        if (open && input.contains('@')) {
            for (size_t i = 0; i < input.size(); ++i) {
                if (input[i] != '@' || !mentions::Boundary(input, i))
                    continue;
                size_t n = mentions::MatchAt(input, i, localPlayer);
                for (const auto& name : players)
                    n = std::max(n, mentions::MatchAt(input, i, name));
                if (n) {
                    std::fill_n(inputColors.begin() + i, n, 'e');
                    i += n - 1;
                }
            }
            if (mentionSuggestions && suggestWordStart <= caret)
                std::fill(inputColors.begin() + suggestWordStart, inputColors.begin() + caret, 'e');
        }
    }

    void ChatLog::FillRawHistory(HudState& hud, uint64_t tick) const {
        constexpr size_t maxRawMessages = 50;
        constexpr double hudTicksPerSecond = 20.0;
        constexpr double maxAgeSeconds = 60.0;
        size_t rawCount = 0;
        for (auto it = messages.rbegin(); it != messages.rend() && rawCount < maxRawMessages; ++it) {
            if (it->added > tick)
                continue; // restored history is not a new HUD notification
            const double ageSeconds = static_cast<double>(tick - it->added) / hudTicksPerSecond;
            if (ageSeconds > maxAgeSeconds)
                continue;
            if (rawCount == hud.rawChat.size())
                hud.rawChat.emplace_back();
            auto& row = hud.rawChat[rawCount++];
            if (row.id != it->id || row.text != it->raw) {
                row.text = it->raw;
                row.id = it->id;
            }
            row.age = ageSeconds;
        }
        hud.rawChat.resize(rawCount);
    }

    namespace {
        uint32_t ClickMetricsVersion(const McFont& font) {
            constexpr uint32_t javaMetricsBit = 0x40000000u;
            return font.Version() ^ (McFont::JavaMetrics() ? javaMetricsBit : 0u);
        }
    }

    void ChatLog::RebuildClickTargets(const Line& line) const {
        line.urlClicks.clear();
        line.coordinateClicks.clear();
        line.coordinateClicksReady = false;
        for (const UrlSpan& span : line.urls) {
            const std::string full = span.url.starts_with("www.") ? "https://" + span.url : span.url;
            line.urlClicks.push_back({font.Width(line.text.substr(0, span.begin)),
                                      font.Width(line.text.substr(span.begin, span.end - span.begin)),
                                      "url:" + full});
        }
        for (const auto& action : line.actions) {
            const float x = font.Width(line.text.substr(0, action.begin));
            const float end = font.Width(line.text.substr(0, action.end));
            if (end > x && !action.command.empty())
                line.urlClicks.push_back({x, end - x, action.command});
        }
        line.fontVersion = ClickMetricsVersion(font);
    }

    float ChatLog::TextOffset(const Line& line) const {
        if (!line.sender.empty())
            return 10.f;
        return line.centered ? std::max(0.0f, (WrapWidth() - font.Width(line.text)) * 0.5f) : 0.0f;
    }

    const java::ChatAction* ChatLog::HoveredAction() const {
        const float y = (pointerGuiH - kChatBottomInset - pointerY) / layout.scale;
        const int row = static_cast<int>(std::ceil(y / layout.lineHeight + scrollPart)) - 1 + scroll;
        const int total = static_cast<int>(lines.size());
        if (!open || y <= 0 || row >= scroll + PageLines() || row >= total)
            return nullptr;
        const Line& line = lines[static_cast<size_t>(total - 1 - row)];
        const float x =
            (pointerX - (static_cast<int>(lines.size()) > PageLines() ? kChatGutter : 0.f)) / layout.scale -
            4.0f - TextOffset(line);
        const auto found = std::ranges::find_if(line.actions, [&](const auto& action) {
            return x >= font.Width(line.text.substr(0, action.begin)) &&
                   x < font.Width(line.text.substr(0, action.end));
        });
        return found == line.actions.end() ? nullptr : &*found;
    }

    void ChatLog::Insert(const std::string& text) {
        if (!open || input.size() + text.size() > kMaxInput)
            return;
        input.insert(std::min(caret, input.size()), text);
        caret = std::min(caret + text.size(), input.size());
        Recompute();
    }

    void ChatLog::FillSuggestions(HudState& hud) const {
        hud.chatSuggestions.clear();
        hud.chatSuggestSelected = -1;
        hud.chatSuggestStart = static_cast<int>(suggestWordStart);
        hud.chatHint = hint;
        hud.chatGhost.clear();
        hud.chatSuggestMore[0] = hud.chatSuggestMore[1] = false;
        if (open && !suggestions.empty()) {
            constexpr size_t window = kVisibleSuggestions;
            if (suggestIndex < suggestOffset)
                suggestOffset = suggestIndex;
            else if (suggestIndex >= suggestOffset + window)
                suggestOffset = suggestIndex - window + 1;
            suggestOffset =
                std::min(suggestOffset, suggestions.size() > window ? suggestions.size() - window : 0);
            const size_t first = suggestOffset;
            for (size_t i = first; i < suggestions.size() && i < first + window; i++)
                hud.chatSuggestions.push_back(suggestions[i]);
            hud.chatSuggestMore[0] = first > 0;
            hud.chatSuggestMore[1] = first + window < suggestions.size();
            const std::string typed = input.substr(suggestWordStart, caret - suggestWordStart);
            const std::string& chosen = suggestions[suggestIndex];
            if (chosen.size() > typed.size() && mentions::StartsWith(chosen, typed) && caret == input.size())
                hud.chatGhost = chosen.substr(typed.size());
            hud.chatSuggestSelected = static_cast<int>(suggestIndex - first);
        }
    }

    void ChatLog::Fill(HudState& hud, uint64_t tick, uint64_t nowMs, bool preview) const {
        const auto& config = hud.chatMotion;
        const auto& values = config.values;
        const bool moving = hud.animateChat && config.enabled && !open && !preview;
        hud.chatInMotion = moving;
        const int lifetime = moving ? values[motion::Lifetime] * 1000 : 10000;
        const double visibleTicks = lifetime / 50.0;
        constexpr double fadeRate = 10.0; // Fade over the last tenth of the visible time.
        constexpr uint64_t caretBlinkIntervalMs = 300;
        hud.chatOpen = open;
        hud.chatTooltip.clear();
        const int maxLines = open || preview ? PageLines() : std::max(1, layout.unfocusedLines);
        hud.chatScale = layout.scale;
        hud.chatWrapWidth = WrapWidth();
        hud.chatLineHeight = layout.lineHeight;
        hud.chatPageLines = maxLines;
        hud.chatTextAlpha = layout.textAlpha;
        hud.chatBackgroundAlpha = layout.backgroundAlpha;
        const int total = static_cast<int>(lines.size());
        const int shownLines = maxLines + (scrollPart > 0 ? 1 : 0); // both cut lines of a smooth scroll
        hud.chatScrollPart = scrollPart;
        // Only the rows follow the game tick. Pointer, editor and blink state still run every frame.
        HudState::ChatSnapshot key{rowRevision,
                                   tick,
                                   ClickMetricsVersion(font),
                                   scroll,
                                   shownLines,
                                   hud.chatWrapWidth,
                                   open,
                                   preview,
                                   hud.chatLines.size(),
                                   hud.rawChat.size()};
        key.lifetime = moving ? lifetime + (config.push && !hud.chatAtTop ? 1 : 0) : 0;
        if (!rowRevision || hud.chatSnapshot != key) {
            FillRawHistory(hud, tick);
            size_t visibleCount = 0;
            // Retain displaced rows until the incoming block has finished pushing them out.
            const int room = moving && config.push && !hud.chatAtTop ? 2 * maxLines : shownLines;
            for (int row = 0; row < room && row + scroll < total; row++) {
                const Line& line = lines[static_cast<size_t>(total - 1 - (row + scroll))];
                const double ageTicks = static_cast<double>(tick - std::min(tick, line.added));
                float alpha = 1.0f;
                if (!open && !preview) {
                    if (ageTicks >= visibleTicks + (moving ? values[motion::MaxDelay] / 50.0 : 0))
                        continue;
                    alpha =
                        static_cast<float>(std::clamp((1.0 - ageTicks / visibleTicks) * fadeRate, 0.0, 1.0));
                    alpha *= alpha;
                }
                if (visibleCount == hud.chatLines.size())
                    hud.chatLines.emplace_back();
                auto& visible = hud.chatLines[visibleCount++];
                visible.text = line.text;
                visible.sender = line.sender;
                visible.headKey.clear();
                visible.image = line.image;
                visible.textOffset = TextOffset(line);
                visible.alpha = alpha;
                visible.row = row;
                visible.message = line.message;
                if (line.fontVersion != key.metrics)
                    RebuildClickTargets(line);
                visible.clicks = line.urlClicks;
                visible.paints.clear();
                for (const auto& action : line.actions)
                    if (action.color)
                        visible.paints.push_back({action.begin, action.end, action.color});
                if (open) {
                    if (!line.coordinateClicksReady) {
                        for (const Coordinate& coordinate : FindCoordinates(line.text)) {
                            size_t begin = coordinate.begin, end = coordinate.end;
                            if (begin > 0 && line.text[begin - 1] == '[')
                                begin--;
                            if (end < line.text.size() && line.text[end] == ']')
                                end++;
                            line.coordinateClicks.push_back({font.Width(line.text.substr(0, begin)),
                                                             font.Width(line.text.substr(begin, end - begin)),
                                                             coordinate.command});
                        }
                        line.coordinateClicksReady = true;
                    }
                    visible.clicks.insert(visible.clicks.end(), line.coordinateClicks.begin(),
                                          line.coordinateClicks.end());
                }
            }
            hud.chatLines.resize(visibleCount);
            key.visible = visibleCount;
            key.raw = hud.rawChat.size();
            hud.chatSnapshot = key;
        }
        // Schedule in reading order. Wrapped rows share their message's start and delay.
        for (auto it = hud.chatLines.rbegin(); it != hud.chatLines.rend(); ++it) {
            auto& visible = *it;
            const size_t index = static_cast<size_t>(total - 1 - (visible.row + scroll));
            const Line& line = lines[index];
            const auto view = lineViews.empty() ? lineViews.end() : lineViews.find(line.message);
            visible.view = view != lineViews.end() ? view->second : ChatLineView{};
            if (!moving) {
                visible.pose = {};
                visible.arrived = 1;
                continue;
            }
            const auto ageTicks = tick - std::min(tick, line.added);
            if (!line.shownMs) {
                line.shownMs = std::max<uint64_t>(1, nowMs);
                line.priorAge = ageTicks > 3 ? float(ageTicks) * 50.f : 0.f;
                if (index) {
                    const auto& previous = lines[index - 1];
                    if (previous.message == line.message && previous.shownMs) {
                        line.shownMs = previous.shownMs;
                        line.delay = previous.delay;
                        line.rapid = previous.rapid;
                    } else if (!line.priorAge && !previous.priorAge && previous.shownMs &&
                               line.added >= previous.added &&
                               line.added - previous.added <= 3 && line.shownMs >= previous.shownMs &&
                               line.shownMs - previous.shownMs < 155) {
                        line.rapid = true;
                        line.delay = std::clamp(previous.delay + values[motion::Stagger] -
                                                    int(line.shownMs - previous.shownMs),
                                                0, values[motion::MaxDelay]);
                    }
                }
            }
            const float elapsed = float(nowMs - std::min(nowMs, line.shownMs));
            // Rewrapping must not replay an entrance or reset the lifetime.
            const float shown = elapsed + line.priorAge;
            visible.pose = motion::Message(config, shown - line.delay, line.rapid, visible.row);
            visible.arrived = visible.pose.push;
            visible.alpha = 1;
        }
        if (const auto* action = HoveredAction(); action && action->hover) {
            // Each line of a tooltip is drawn alone, so repeat the formatting it starts with.
            for (const auto& row : WrapFormattedText(font, action->hover->text, 1 << 20))
                hud.chatTooltip += (hud.chatTooltip.empty() ? "" : "\n") + row;
            hud.chatTooltipX = static_cast<int>(pointerX);
            hud.chatTooltipY = static_cast<int>(pointerY);
        }
        hud.chatScrolled = scroll > 0;
        hud.chatTotalLines = total;
        hud.chatScroll = scroll;
        hud.chatInput = input;
        hud.chatCaret = static_cast<int>(caret);
        {
            size_t editorCaret = 0, selectionStart = 0, selectionEnd = 0;
            TextEdit::Focused().State(input, editorCaret, selectionStart, selectionEnd);
            hud.chatSelStart = static_cast<int>(selectionStart);
            hud.chatSelEnd = static_cast<int>(selectionEnd);
        }
        hud.chatCaretVisible = ((nowMs - openedAtMs) / caretBlinkIntervalMs) % 2 == 0;
        UpdateColors();
        hud.chatColors = inputColors;
        FillSuggestions(hud);
    }
}
