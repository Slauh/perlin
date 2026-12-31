#pragma once
#include "client/systems/input/InputManager.hpp"
#include "network/java/JavaChat.hpp"
#include "client/ui/Scrollbar.hpp"
#include "client/ui/JsonUi.hpp"
#include "client/systems/hud/CommandInfo.hpp"
#include "client/systems/hud/HudState.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace perlin::ui {
    class McFont;
    class ChatLog {
        const McFont& font;

    public:
        ChatLog();
        explicit ChatLog(const McFont& font);
        static constexpr int kWidth = 320;
        static constexpr int kMaxLines = 100;
        static constexpr int kMaxHistory = 100;
        static constexpr int kMaxInput = 256;

        struct Layout {
            int width = kWidth;
            float scale = 1.0f;
            int lineHeight = 9;
            int focusedLines = 20;
            int scrollSpeed = 1;
            int unfocusedLines = 10;
            float textAlpha = 1.0f;
            float backgroundAlpha = 0.5f;
            bool heads = false;
        };
        void SetLayout(const Layout& next);
        void SetChatPresentation(const std::vector<std::string>& expressions,
                                 std::shared_ptr<const Node> rows = {});

        void AddMessage(const std::string& text, uint64_t tick, std::string senderUuid = {});
        void AddRichMessage(java::RichChat message, uint64_t tick);
        // The picture of a sender, for when the player list no longer has it.
        void SetHead(const std::string& senderUuid, std::string key);

        // For plugins. An id can be reserved on any thread before its message is added.
        uint64_t ReserveId() {
            return ++messageId;
        }
        void AddLocalMessage(uint64_t id, java::RichChat message, uint64_t tick);
        bool EditMessage(uint64_t id, java::RichChat message);
        bool RemoveMessage(uint64_t id);
        struct MessageView {
            uint64_t id = 0, serial = 0, added = 0;
            std::string text;
            int row = 0, rows = 0; // wrapped lines from the bottom, without the scroll position
            float width = 0;
        };
        // Newest first.
        std::vector<MessageView> Messages() const;
        // The text of the messages added after `serial`, oldest first. Updates `serial`.
        std::vector<MessageView> AddedAfter(uint64_t& serial) const;
        uint64_t Revision() const {
            return rowRevision;
        }
        const Layout& CurrentLayout() const {
            return layout;
        }
        using LineViews = std::unordered_map<uint64_t, ChatLineView>;
        void SetLineViews(LineViews views) {
            lineViews = std::move(views);
        }
        const std::string& Input() const {
            return input;
        }
        size_t Caret() const {
            return caret;
        }
        void SetInput(const std::string& text, size_t caretByte);
        // Offered instead of the completions of the game while they match the text before the caret.
        void SetOffers(std::vector<std::string> values, size_t from);
        // An argument that a plugin completes. `before` is all text in front of the word.
        struct Question {
            std::string before, name, args, word;
            size_t index = 0;
            bool operator==(const Question&) const = default;
        };
        std::optional<Question> TakeQuestion() {
            return std::exchange(question, std::nullopt);
        }
        void Answer(const std::string& before, std::vector<std::string> values);
        // Scrolls to a line above the newest ones, which can take some time and stop between lines.
        void ScrollTo(float target, uint64_t durationMs, uint64_t nowMs);
        void UpdateScroll(uint64_t nowMs);
        float ScrollPosition() const {
            return static_cast<float>(scroll) + scrollPart;
        }
        int MaxScroll() const {
            return std::max(0, static_cast<int>(lines.size()) - PageLines());
        }
        void Clear() {
            lines.clear();
            messages.clear();
            heads.clear();
            InvalidateRows();
            scroll = 0;
            StopScroll();
        }
        std::vector<std::string> RecentLines(size_t count) const {
            std::vector<std::string> out;
            const size_t from = lines.size() > count ? lines.size() - count : 0;
            for (size_t i = from; i < lines.size(); i++)
                out.push_back(lines[i].text);
            return out;
        }
        void SetCommands(std::vector<CommandInfo> list) {
            commands = std::move(list);
            Recompute();
        }
        void SetPlayers(std::vector<std::string> names);
        void SetLocalPlayer(std::string_view name) {
            if (localPlayer != name) {
                localPlayer = name;
                colorsDirty = true;
            }
        }
        bool ChooseVisibleSuggestion(size_t row);
        struct Coordinate {
            size_t begin = 0, end = 0;
            std::string command, x, y, z;
        };
        static std::vector<Coordinate> FindCoordinates(const std::string& line);
        static std::vector<std::string> FindUrls(const std::string& text);

        void Open(const std::string& prefill, uint64_t nowMs);
        void Close();
        bool IsOpen() const {
            return open;
        }
        void UseServerCompletion(bool enabled) {
            if (serverCompletion != enabled) {
                serverCompletion = enabled;
                Recompute();
            }
        }
        void ApplyServerCompletion(const std::string& requested, std::vector<std::string> values);

        struct Result {
            bool close = false;
            bool send = false;
            std::string text;
            std::string completion;
        };
        Result Type(const std::vector<InputManager::Typed>& typed, float wheel);
        bool DragHistory(float guiH, float x, float y, bool pressed, bool down);
        // The clickable text under the pointer while the chat is open.
        const java::ChatAction* HoveredAction() const;
        void Insert(const std::string& text);
        void CancelHistoryDrag() {
            historyDrag.Reset();
        }

        void Fill(HudState& hud, uint64_t tick, uint64_t nowMs, bool preview = false) const;

        std::vector<std::string> Wrap(const std::string& text, int width) const;

    private:
        struct UrlSpan {
            size_t begin = 0, end = 0;
            std::string url;
        };
        struct Line {
            std::string sender;
            std::string text;
            uint64_t added;
            // The time of its first picture, 0 before that.
            mutable uint64_t shownMs = 0;
            uint64_t message = 0;
            mutable int delay = 0;
            mutable float priorAge = 0;
            mutable bool rapid = false;
            std::vector<UrlSpan> urls;
            std::vector<java::ChatAction> actions;
            mutable uint32_t fontVersion = 0;
            mutable bool coordinateClicksReady = false;
            mutable std::vector<HudState::ChatLine::Click> urlClicks, coordinateClicks;
            ChatImage image;
            bool centered = false;
        };
        bool ApplyOffers();
        void StopScroll() {
            scrollPart = 0;
            glideMs = 0;
        }
        const CommandInfo* LocalCommand() const;
        std::optional<Question> question;
        Question lastQuestion;
        std::string answeredBefore;
        std::vector<std::string> answers;
        std::vector<std::string> offers;
        size_t offersFrom = 0;
        LineViews lineViews;
        float scrollPart = 0;
        float glideFrom = 0, glideTo = 0;
        uint64_t glideStart = 0, glideMs = 0;
        uint64_t addedMessages = 0;
        int WrapWidth() const {
            return std::max(1, static_cast<int>(layout.width / layout.scale));
        }
        int PageLines() const {
            return std::max(1, layout.focusedLines);
        }
        void AppendWrapped(const std::string& text, uint64_t tick,
                           const std::vector<java::ChatAction>& actions, const std::string& senderUuid, bool centered = false);
        void Rewrap();
        void FillRawHistory(HudState& hud, uint64_t tick) const;
        void FillSuggestions(HudState& hud) const;
        uint64_t wrappingMessage = 0;
        void RebuildClickTargets(const Line& line) const;
        float TextOffset(const Line& line) const;
        void Recall(int direction);
        void Recompute();
        void UpdateColors() const;
        bool ApplySuggestion(size_t index);
        std::vector<CommandInfo> commands;
        std::vector<std::string> players;
        std::string localPlayer;
        std::vector<std::string> suggestions;
        size_t suggestIndex = 0, suggestWordStart = 0;
        mutable size_t suggestOffset = 0;
        std::string hint;
        bool cycling = false;
        bool serverCompletion = false;
        bool mentionSuggestions = false;
        mutable bool colorsDirty = true;
        mutable std::string inputColors;

        Layout layout;
        struct Message {
            std::string text, raw;
            uint64_t added, id;
            std::vector<java::ChatAction> actions;
            std::vector<uint8_t> signature;
            std::string senderUuid;
            uint64_t serial = 0; // counts the added messages
        };
        void OnMessageAdded();
        void AppendMessage(const Message& message);
        std::shared_ptr<const Node> chatRows;
        std::atomic<uint64_t> messageId = 0;
        std::vector<std::string> visibilityExpressions;
        void InvalidateRows();
        uint64_t rowRevision = 0;
        std::deque<Message> messages;
        std::unordered_map<std::string, std::string> heads; // by the UUID of the sender
        std::deque<Line> lines;
        std::vector<std::string> history;
        int historyIndex = -1;
        std::string draft;
        std::string input;
        size_t caret = 0;
        int scroll = 0;
        ScrollbarDrag historyDrag;
        float pointerX = -1, pointerY = -1, pointerGuiH = 0;
        bool open = false;
        uint64_t openedAtMs = 0;
    };
}
