#include "client/ui/ChatSender.hpp"
#include <optional>
#include "client/ui/ChatLog.hpp"
#include "client/ui/ChatRows.hpp"
#include "client/ui/ChatMentions.hpp"
#include "client/ui/TextEdit.hpp"
#include "client/systems/text/McFont.hpp"
#include "client/systems/text/FormatCodes.hpp"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <string>
#include <vector>
using namespace perlin;
using namespace perlin::ui;
namespace {
    auto key(int k, bool ctrl = false, bool shift = false) {
        return InputManager::Typed{false, k, ctrl, shift};
    }
    auto ch(int c) {
        return InputManager::Typed{true, c};
    }
    const std::vector<std::string> players{"Alice",
                                           "Alfred",
                                           "Alice Smith",
                                           "BOB",
                                           "alice",
                                           "bad\nname",
                                           "\xC2\xA7"
                                           "aFake",
                                           "Jean \xC3\x89"};
}

TEST(ChatMention, CompletesPlayerNames) {
    const auto all = mentions::Complete("@", 1, players);
    EXPECT_EQ(all.values.front(), "@here");
    EXPECT_EQ(all.values.size(), 6);
    EXPECT_EQ(mentions::Complete("hello @ali", 10, players).values.size(), 2);
    EXPECT_EQ(mentions::Complete("@Alice S", 8, players).values, std::vector<std::string>{"@Alice Smith"});
    EXPECT_TRUE(mentions::Complete("mail a@ali", 10, players).values.empty());
    EXPECT_TRUE(mentions::Complete("https://x/@ali", 14, players).values.empty());
    EXPECT_TRUE(mentions::Complete("/tp @", 5, players).values.empty());
    EXPECT_TRUE(mentions::Complete("hi @nobody", 10, players).values.empty());
    EXPECT_EQ(mentions::MatchAt("hi @Alice!", 3, "alice"), 6);
    EXPECT_EQ(mentions::MatchAt("hi @Alice2", 3, "alice"), 0);
    EXPECT_EQ(mentions::MatchAt("hi @Alice Smith", 3, "Alice Smith"), 12);
    EXPECT_EQ(mentions::MatchAt("@here", 0, "other"), 5);
    EXPECT_EQ(mentions::MatchAt("@Alice\xC2\xA7"
                                "r!",
                                0, "Alice"),
              6);
    EXPECT_EQ(mentions::MatchAt("x\xC2\xA7"
                                "a@Alice",
                                4, "Alice"),
              0);
    EXPECT_EQ(mentions::ReplacementEnd("hi @Alice then", 3, 6, "@Alice"), 9);
    EXPECT_EQ(mentions::ReplacementEnd("@Jean \xC3\x89", 0, 6, "@Jean \xC3\x89"), 8);
}

TEST(ChatMention, ImageRows) {
    Node message;
    auto panel = std::make_unique<Node>();
    panel->type = "panel";
    std::string error;
    EXPECT_TRUE(json::Value::Parse(R"({"visible":false,"size":["100% - 3px",9]})", panel->props, error));
    json::Value bindings;
    EXPECT_TRUE(json::Value::Parse(R"UI([
            {"binding_name":"#chat_text","binding_type":"collection","binding_name_override":"#text",
             "binding_collection_name":"chat_text_grid","binding_condition":"once"},
            {"binding_type":"view","source_property_name":"(('%.3s' * #text) = '\uE001')",
             "target_property_name":"#visible"}])UI",
                                   bindings, error));
    panel->bindings = bindings.ArrayOrEmpty();
    auto image = std::make_unique<Node>();
    image->type = "image";
    EXPECT_TRUE(
        json::Value::Parse(R"({"texture":"textures/ui/line","size":["100%",3]})", image->props, error));
    panel->children.push_back(std::move(image));
    message.children.push_back(std::move(panel));
    ChatLog rows;
    HudState state;
    rows.SetLayout({.width = 80});
    const std::string marker = "\uE001" + std::string(100, 'W');
    rows.AddMessage(marker, 1);
    rows.SetChatPresentation({}, TakeChatRows(message));
    rows.Fill(state, 1, 0);
    EXPECT_EQ(state.rawChat.front().text, marker);
    ASSERT_EQ(state.chatLines.size(), 1);
    EXPECT_TRUE(state.chatLines.front().text.empty());
    const auto& line = state.chatLines.front().image;
    EXPECT_EQ(line.texture, "textures/ui/line");
    EXPECT_EQ(line.width, 77);
    EXPECT_EQ(line.height, 3);
    EXPECT_EQ(line.y, 3);
    rows.SetLayout({.width = 120});
    rows.AddMessage("x\uE001", 2);
    rows.Fill(state, 2, 0);
    ASSERT_EQ(state.chatLines.size(), 2);
    EXPECT_EQ(state.chatLines[1].image.width, 117);
    EXPECT_EQ(state.chatLines[0].text, "x\uE001");
    EXPECT_TRUE(state.chatLines[0].image.texture.empty());
    rows.SetChatPresentation({});
    rows.Fill(state, 2, 0);
    ASSERT_GT(state.chatLines.size(), 2);
    EXPECT_TRUE(state.chatLines[1].image.texture.empty());
}

TEST(ChatMention, HoverRows) {
    McFont::Instance().UseBuiltin();
    Node message;
    auto label = std::make_unique<Node>();
    label->type = "label";
    std::string error;
    json::Value bindings;
    EXPECT_TRUE(json::Value::Parse(R"({"visible":false,"text":"#hp_display"})", label->props, error));
    EXPECT_TRUE(json::Value::Parse(R"UI([
            {"binding_name":"#text"},
            {"binding_type":"view","source_property_name":"(('%.1s' * #text) = '\u0001')","target_property_name":"#visible"},
            {"binding_type":"view","source_property_name":"('§rLead ')","target_property_name":"#hp_lead"},
            {"binding_type":"view","source_property_name":"('§aMoney Income')","target_property_name":"#hp_text"},
            {"binding_type":"view","source_property_name":"(#hp_lead + #hp_text + '§r!')","target_property_name":"#hp_display"},
            {"binding_type":"view","source_property_name":"('§rBreakdown\n§a42')","target_property_name":"#hp_hover"},
            {"binding_type":"view","source_property_name":"('/gang')","target_property_name":"#hp_command"},
            {"binding_type":"view","source_property_name":"#visible","target_property_name":"#hp_has_command"},
            {"binding_type":"view","source_property_name":"#visible","target_property_name":"#hp_has_hover"}])UI",
                                   bindings, error));
    label->bindings = bindings.ArrayOrEmpty();
    message.children.push_back(std::move(label));
    ChatLog rows;
    HudState state;
    rows.SetChatPresentation({}, TakeChatRows(message));
    rows.AddMessage("\1encoded metadata", 1);
    rows.Fill(state, 1, 0);
    ASSERT_EQ(state.chatLines.size(), 1);
    EXPECT_EQ(state.chatLines.front().text, "§rLead §aMoney Income§r!");
    EXPECT_TRUE(state.chatTooltip.empty());
    rows.Open("", 0);
    const auto hover = [&](float x, float y) {
        rows.DragHistory(240, x, y, false, false);
        rows.Fill(state, 1, 0);
        return state.chatTooltip;
    };
    EXPECT_TRUE(hover(5, 176).empty());
    EXPECT_EQ(hover(5 + McFont::Instance().Width("Lead "), 176), "§rBreakdown\n§a42");
    ASSERT_EQ(state.chatLines.front().clicks.size(), 1);
    EXPECT_EQ(state.chatLines.front().clicks.front().command, "/gang");
    rows.SetLayout({.width = 45});
    EXPECT_EQ(hover(5, 176), "§rBreakdown\n§a42");
    EXPECT_GT(state.chatLines.size(), 1);
    EXPECT_TRUE(hover(5, 181).empty());
    rows.Close();
    rows.Fill(state, 1, 0);
    EXPECT_TRUE(state.chatTooltip.empty());
}

TEST(ChatMention, CommandRows) {
    // A pack's button over a line is an edit box that types a command and a line break in chat.
    McFont::Instance().UseBuiltin();
    const auto node = [](const char* type, const char* props, const char* bindings) {
        auto result = std::make_unique<Node>();
        result->type = type;
        std::string error;
        json::Value list;
        EXPECT_TRUE(json::Value::Parse(props, result->props, error));
        EXPECT_TRUE(json::Value::Parse(bindings, list, error));
        result->bindings = list.ArrayOrEmpty();
        return result;
    };
    Node message;
    message.children.push_back(node("label", R"({"text":"#shown"})", R"UI([
            {"binding_name":"#text"},
            {"binding_type":"view","source_property_name":"(not ((#text - '#run') = #text))","target_property_name":"#visible"},
            {"binding_type":"view","source_property_name":"(#text - '#run')","target_property_name":"#shown"}])UI"));
    auto box = node("edit_box", R"({"text_box_name":"#message_text_box","text_control":"typed"})", R"UI([
            {"binding_name":"#text"},
            {"binding_type":"view","source_property_name":"(not ((#text - '#run') = #text))","target_property_name":"#visible"}])UI");
    auto typed = node("label", R"({"text":"#typed","property_bag":{"#typed":"/custom\r\n"}})", "[]");
    typed->name = "typed";
    box->children.push_back(std::move(typed));
    box->children.push_back(node("panel", R"({"property_bag":{"#hover_text":"Run /custom"}})", "[]"));
    message.children.push_back(std::move(box));
    ChatLog rows;
    HudState state;
    rows.SetChatPresentation({}, TakeChatRows(message));
    rows.AddMessage("Open rooms#run", 1);
    rows.AddMessage("Hello", 1);
    rows.Open("", 0);
    rows.DragHistory(240, 5, 167, false, false);
    rows.Fill(state, 1, 0);
    ASSERT_EQ(state.chatLines.size(), 2);
    EXPECT_TRUE(state.chatLines[0].clicks.empty());
    const auto& line = state.chatLines[1];
    EXPECT_EQ(line.text, "Open rooms");
    ASSERT_EQ(line.clicks.size(), 1);
    EXPECT_EQ(line.clicks[0].command, "/custom");
    EXPECT_GE(line.clicks[0].w, McFont::Instance().Width("Open rooms"));
    EXPECT_EQ(state.chatTooltip, "Run /custom");
}

TEST(ChatMention, ClipboardFiltering) {
    TextEdit editor;
    std::string name = "Steve";
    TextLimits limits{.maxBytes = 5, .maxChars = 5, .accept = [](uint32_t c) {
                          return c != ' ';
                      }};
    editor.Apply(key('A', true), name, limits);
    editor.Apply(ch(' '), name, limits);
    EXPECT_EQ(name, "Steve");
    std::string clip = "   ";
    TextEdit::SetClipboard(
        [&] {
            return clip;
        },
        {});
    editor.Apply(key('V', true), name, limits);
    EXPECT_EQ(name, "Steve");
    clip = " A lex ";
    editor.Apply(key('V', true), name, limits);
    EXPECT_EQ(name, "Alex");
    editor.Apply(key('Z', true), name, limits);
    EXPECT_EQ(name, "Steve");
    TextEdit::SetClipboard({}, {});
}

TEST(ChatMention, SessionHistory) {
    ChatLog session;
    HudState state;
    session.Open("/", 0);
    EXPECT_EQ(session.Type({ch('t'), ch('p'), key(Key::Enter)}, 0).text, "/tp");
    session.Close();
    session.AddMessage("Server A", 1);
    session.Open("", 20);
    EXPECT_EQ(session.Type({ch('T'), ch('t'), ch('/'), key(Key::Enter)}, 0).text, "Tt/");
    session.Close();
    session.Open("", 30);
    session.Fill(state, 500, 30);
    ASSERT_EQ(state.chatLines.size(), 1);
    EXPECT_EQ(state.chatLines.front().text, "Server A");
    session.Close();
    session.Clear();
    session.AddMessage("Server B", 500);
    session.Open("", 40);
    session.Fill(state, 500, 40);
    ASSERT_EQ(state.chatLines.size(), 1);
    EXPECT_EQ(state.chatLines.front().text, "Server B");
    ASSERT_EQ(state.rawChat.size(), 1);
    EXPECT_EQ(state.rawChat.front().text, "Server B");
}

TEST(ChatMention, NewLinesArrive) {
    ChatLog chat;
    HudState hud;
    hud.animateChat = true;
    chat.AddMessage("old", 10);
    chat.AddMessage("new", 100);
    chat.Fill(hud, 100, 5000);
    ASSERT_EQ(hud.chatLines.size(), 2);
    EXPECT_EQ(hud.chatLines[0].arrived, 0.0f);
    EXPECT_EQ(hud.chatLines[1].arrived, 1.0f) << "an older line stays in its place";
    chat.Fill(hud, 101, 5050);
    const float early = hud.chatLines[0].arrived;
    EXPECT_GT(early, 0.5f) << "fast at first";
    EXPECT_LT(early, 1.0f);
    chat.Fill(hud, 105, 5250);
    EXPECT_EQ(hud.chatLines[0].arrived, 1.0f);
    hud.animateChat = false;
    chat.AddMessage("off", 200);
    chat.Fill(hud, 200, 10000);
    EXPECT_EQ(hud.chatLines[0].arrived, 1.0f);
}

TEST(ChatMention, ChatClocks) {
    ChatLog chat;
    HudState hud;
    chat.AddMessage("earlier", 10);
    chat.Fill(hud, 190, 0);
    ASSERT_EQ(hud.chatLines.size(), 1);
    EXPECT_EQ(hud.chatLines.front().alpha, 1.0f);
    chat.Fill(hud, 200, 0);
    ASSERT_EQ(hud.chatLines.size(), 1);
    EXPECT_EQ(hud.chatLines.front().alpha, 0.25f);
    chat.Fill(hud, 210, 0);
    EXPECT_TRUE(hud.chatLines.empty());
    ASSERT_EQ(hud.rawChat.size(), 1);
    EXPECT_EQ(hud.rawChat.front().age, 10.0);
    chat.Fill(hud, 1210, 0);
    ASSERT_EQ(hud.rawChat.size(), 1);
    EXPECT_EQ(hud.rawChat.front().age, 60.0);
    chat.Fill(hud, 1211, 0);
    EXPECT_TRUE(hud.rawChat.empty());
    chat.Open("", 100);
    chat.Fill(hud, 9, 399);
    EXPECT_TRUE(hud.rawChat.empty());
    EXPECT_EQ(hud.chatLines.size(), 1);
    EXPECT_TRUE(hud.chatCaretVisible);
    chat.Fill(hud, 9, 400);
    EXPECT_FALSE(hud.chatCaretVisible);
    chat.Fill(hud, 9, 700);
    EXPECT_TRUE(hud.chatCaretVisible);
    chat.Close();
}

TEST(ChatMention, RichActions) {
    ChatLog chat;
    HudState hud;
    chat.AddRichMessage({"www.example.org", {{0, 15, "/action"}}, {1, 2}}, 0);
    chat.SetLayout({.width = 38});
    chat.Fill(hud, 0, 0);
    EXPECT_GT(hud.chatLines.size(), 1);
    for (const auto& line : hud.chatLines) {
        ASSERT_EQ(line.clicks.size(), 1);
        EXPECT_EQ(line.clicks.front().command, "/action");
    }
    chat.AddRichMessage({.signature = {1, 3}, .deleted = true}, 1);
    EXPECT_FALSE(chat.RecentLines(1).empty());
    chat.AddRichMessage({.signature = {1, 2}, .deleted = true}, 2);
    chat.Fill(hud, 2, 0);
    EXPECT_TRUE(hud.rawChat.empty());
    EXPECT_TRUE(hud.chatLines.empty());
}

TEST(ChatMention, RefilledRowsDropOldClicksImagesAndExpiredLines) {
    ChatLog chat;
    HudState hud;
    chat.AddMessage("Earlier", 0);
    chat.AddRichMessage({"Visit the store", {{0, 5, "/shop"}}}, 5);
    chat.Fill(hud, 5, 0);
    ASSERT_EQ(hud.chatLines.size(), 2u);
    ASSERT_EQ(hud.chatLines.front().clicks.size(), 1u);
    hud.chatLines.front().image.texture = "previous";
    hud.chatLines.front().textOffset = 12.f;
    chat.AddMessage("Later", 200);
    chat.Fill(hud, 200, 0);
    ASSERT_EQ(hud.chatLines.size(), 2u);
    EXPECT_EQ(hud.chatLines[0].text, "Later");
    EXPECT_EQ(hud.chatLines[0].row, 0);
    EXPECT_TRUE(hud.chatLines[0].clicks.empty());
    EXPECT_TRUE(hud.chatLines[0].image.texture.empty());
    EXPECT_EQ(hud.chatLines[0].textOffset, 0.f);
    ASSERT_EQ(hud.chatLines[1].clicks.size(), 1u);
    EXPECT_EQ(hud.chatLines[1].clicks[0].command, "/shop");
    EXPECT_EQ(hud.chatLines[1].row, 1);
    EXPECT_FLOAT_EQ(hud.chatLines[1].alpha, 0.0625f);
    chat.Fill(hud, 205, 0);
    ASSERT_EQ(hud.chatLines.size(), 1u);
    EXPECT_EQ(hud.chatLines.front().text, "Later");
}

TEST(ChatMention, HoveredText) {
    ChatLog chat;
    HudState hud;
    const auto shown = std::make_shared<const java::ChatHover>(java::ChatHover{"\xC2\xA7"
                                                                               "cOne\nTwo"});
    chat.AddRichMessage({"Steve joined", {{0, 5, "", shown, "Steve"}}}, 0);
    const auto point = [&](float x) {
        chat.DragHistory(240, x, 176, false, false);
        chat.Fill(hud, 0, 0);
    };
    point(6);
    EXPECT_FALSE(chat.HoveredAction());
    EXPECT_TRUE(hud.chatTooltip.empty()); // only an open chat reacts
    chat.Open("hi ", 0);
    point(6);
    EXPECT_EQ(hud.chatTooltip, "\xC2\xA7"
                               "cOne\n\xC2\xA7"
                               "cTwo");
    ASSERT_EQ(hud.chatLines.size(), 1);
    EXPECT_TRUE(hud.chatLines[0].clicks.empty());
    chat.Insert(chat.HoveredAction()->insertion);
    point(200);
    EXPECT_FALSE(chat.HoveredAction());
    EXPECT_TRUE(hud.chatTooltip.empty());
    EXPECT_EQ(hud.chatInput, "hi Steve");
    chat.Insert(std::string(ChatLog::kMaxInput, 'x'));
    point(200);
    EXPECT_EQ(hud.chatInput, "hi Steve");

    // Each line of a message is a row, and a click works on the rows it covers.
    ChatLog lines;
    lines.AddRichMessage({"\xC2\xA7"
                          "aInvite\n\nClick here\n",
                          {{11, 21, "java:run:/join"}}},
                         0);
    lines.Fill(hud, 0, 0);
    ASSERT_EQ(hud.chatLines.size(), 3);
    EXPECT_EQ(hud.chatLines[2].text, "\xC2\xA7"
                                     "aInvite");
    EXPECT_EQ(hud.chatLines[0].text, "\xC2\xA7"
                                     "aClick here");
    EXPECT_EQ(hud.chatLines[0].clicks.size(), 1);
    EXPECT_TRUE(hud.chatLines[2].clicks.empty());
}

TEST(ChatMention, PlainExamplesSuggestAndJavaComponentsKeepTheirAction) {
    ChatLog chat;
    HudState hud;
    chat.Open("", 0);
    chat.AddMessage("Try `/party invite Alex` now", 0);
    chat.AddMessage("https://example.org/help\n/settings", 0);
    chat.AddMessage("Use /spawn. Ignore a/b and //comment.", 0);
    chat.AddRichMessage(
        java::ReadRichChat(R"({"text":"/join","clickEvent":{"action":"run_command","value":"/join blue"}})"),
        0);
    chat.Fill(hud, 0, 0);
    ASSERT_EQ(hud.chatLines.size(), 5u);
    for (const auto& line : hud.chatLines)
        ASSERT_EQ(line.clicks.size(), 1u) << line.text;
    EXPECT_EQ(hud.chatLines[0].clicks.front().command, "java:run:/join blue");
    EXPECT_EQ(hud.chatLines[1].clicks.front().command, "java:suggest:/spawn");
    EXPECT_EQ(hud.chatLines[2].clicks.front().command, "java:suggest:/settings");
    EXPECT_EQ(hud.chatLines[3].clicks.front().command, "url:https://example.org/help");
    EXPECT_EQ(hud.chatLines[4].clicks.front().command, "java:suggest:/party invite Alex");

    chat.AddMessage("Type '/hub lobby' to leave", 0);
    chat.AddMessage("/msg Alex don't", 0);
    chat.Fill(hud, 0, 0);
    ASSERT_EQ(hud.chatLines[0].clicks.size(), 1u);
    EXPECT_EQ(hud.chatLines[0].clicks.front().command, "java:suggest:/msg Alex don't");
    ASSERT_EQ(hud.chatLines[1].clicks.size(), 1u);
    EXPECT_EQ(hud.chatLines[1].clicks.front().command, "java:suggest:/hub lobby");
}

TEST(ChatMention, CompletionAndClicksInTheChat) {
    ChatLog chat;
    chat.SetPlayers(players);
    chat.SetLocalPlayer("Alice Smith");
    HudState hud;
    chat.Open("hello @ali", 0);
    chat.Fill(hud, 0, 0);
    ASSERT_EQ(hud.chatSuggestions.size(), 2);
    EXPECT_EQ(hud.chatSuggestStart, 6);
    EXPECT_EQ(hud.chatColors.substr(6), "eeee");
    chat.Type({key(Key::Tab)}, 0);
    chat.Fill(hud, 0, 0);
    EXPECT_TRUE(mentions::StartsWith(hud.chatInput, "hello @Alice"));
    const std::string first = hud.chatInput;
    chat.Type({key(Key::Tab)}, 0);
    chat.Fill(hud, 0, 0);
    EXPECT_NE(hud.chatInput, first);
    chat.Type({key(Key::Tab, false, true)}, 0);
    chat.Fill(hud, 0, 0);
    EXPECT_EQ(hud.chatInput, first);
    chat.Type({key('Z', true)}, 0);
    chat.Fill(hud, 0, 0);
    EXPECT_NE(hud.chatInput, first);
    chat.Close();
    chat.Open("hello @", 0);
    chat.Fill(hud, 0, 0);
    EXPECT_TRUE(chat.ChooseVisibleSuggestion(0));
    auto send = chat.Type({key(Key::Enter)}, 0);
    EXPECT_TRUE(send.send);
    EXPECT_EQ(send.text, "hello @here");
    chat.Close();
    chat.Open("@Alice Smith hi", 0);
    chat.Type({key(Key::Home), key(Key::Right), key(Key::Right), key(Key::Right)}, 0);
    chat.Fill(hud, 0, 0);
    EXPECT_EQ(hud.chatCaret, 3);
    // Choose the complete name in the middle of existing text, retaining following prose.
    size_t row = 0;
    while (row < hud.chatSuggestions.size() && hud.chatSuggestions[row] != "@Alice Smith")
        ++row;
    EXPECT_LT(row, hud.chatSuggestions.size());
    EXPECT_TRUE(chat.ChooseVisibleSuggestion(row));
    send = chat.Type({key(Key::Enter)}, 0);
    EXPECT_EQ(send.text, "@Alice Smith hi");
    chat.Close();
    chat.Open("@Alice Smith hi", 0);
    chat.Type({key(Key::Home), key(Key::Right), key(Key::Right), key(Key::Right)}, 0);
    chat.Fill(hud, 0, 0);
    row = 0;
    while (row < hud.chatSuggestions.size() && hud.chatSuggestions[row] != "@Alfred")
        ++row;
    EXPECT_LT(row, hud.chatSuggestions.size());
    EXPECT_TRUE(chat.ChooseVisibleSuggestion(row));
    EXPECT_EQ(chat.Type({key(Key::Enter)}, 0).text, "@Alfred hi");
    chat.Close();
    chat.Open("@al", 0);
    chat.SetPlayers({"Bobby"});
    chat.Fill(hud, 0, 0);
    EXPECT_TRUE(hud.chatSuggestions.empty());
    chat.SetPlayers({"Ally"});
    chat.Fill(hud, 0, 0);
    EXPECT_EQ(hud.chatSuggestions, std::vector<std::string>{"@Ally"});
    chat.Close();
    chat.SetCommands(
        {CommandInfo{"joinfriend", "", {{CommandParam{.name = "player", .target = true}}}, {"jf"}},
         CommandInfo{"queue", "", {}, {"q"}}});
    chat.Open("/j", 0);
    chat.Fill(hud, 0, 0);
    EXPECT_EQ(hud.chatSuggestions, (std::vector<std::string>{"jf", "joinfriend"}));
    chat.Close();
    chat.Open("/q", 0);
    chat.Fill(hud, 0, 0);
    EXPECT_EQ(hud.chatSuggestions, (std::vector<std::string>{"q", "queue"}));
    chat.Close();
    chat.Open("/JF @", 0);
    chat.Fill(hud, 0, 0);
    EXPECT_NE(std::find(hud.chatSuggestions.begin(), hud.chatSuggestions.end(), "@s"),
              hud.chatSuggestions.end());
    chat.Close();
    chat.SetCommands({CommandInfo{"tp", "", {{CommandParam{.name = "target", .target = true}}}}});
    chat.Open("/tp @", 0);
    chat.Fill(hud, 0, 0);
    EXPECT_NE(std::find(hud.chatSuggestions.begin(), hud.chatSuggestions.end(), "@s"),
              hud.chatSuggestions.end());
    EXPECT_EQ(std::find(hud.chatSuggestions.begin(), hud.chatSuggestions.end(), "@here"),
              hud.chatSuggestions.end());
    chat.Close();
    chat.Open(std::string(254, 'x') + " @", 0);
    chat.Fill(hud, 0, 0);
    EXPECT_FALSE(chat.ChooseVisibleSuggestion(0));
    EXPECT_EQ(chat.Type({key(Key::Enter)}, 0).text.size(), 256);
    chat.Close();
    const std::string line = "\xC2\xA7"
                             "bHi @Alice Smith! @here";
    chat.AddMessage(line, 1);
    chat.Fill(hud, 1, 0);
    EXPECT_EQ(hud.rawChat[0].text, line);
    EXPECT_THAT(hud.chatLines[0].text, testing::HasSubstr("\xC2\xA7"
                                                          "e@Alice Smith\xC2\xA7"
                                                          "r\xC2\xA7"
                                                          "b"));
    EXPECT_THAT(hud.chatLines[0].text, testing::HasSubstr("\xC2\xA7"
                                                          "e@here"));
    EXPECT_EQ(StripFormatCodes(hud.chatLines[0].text), StripFormatCodes(line));
    chat.AddMessage("visit https://example.com [1, 2, 3]", 2);
    chat.Open("", 0);
    chat.Fill(hud, 2, 0);
    const auto clicks = hud.chatLines[0].clicks;
    ASSERT_FALSE(clicks.empty());
    for (int i = 0; i < 50; ++i) {
        chat.Fill(hud, 2, i);
        ASSERT_EQ(hud.chatLines[0].clicks.size(), clicks.size());
        for (size_t j = 0; j < clicks.size(); ++j) {
            EXPECT_EQ(hud.chatLines[0].clicks[j].x, clicks[j].x);
            EXPECT_EQ(hud.chatLines[0].clicks[j].w, clicks[j].w);
            EXPECT_EQ(hud.chatLines[0].clicks[j].command, clicks[j].command);
        }
    }
    McFont::Instance().UseBuiltin();
    chat.Fill(hud, 2, 0);
    EXPECT_EQ(hud.chatLines[0].clicks.size(), clicks.size());
}

TEST(ChatSnapshot, RefreshesAfterCoverMutationTickAndSessionChange) {
    McFont::Instance().UseBuiltin();
    ChatLog rows;
    HudState state;
    rows.AddMessage("Hello", 1);
    rows.Fill(state, 1, 0);
    ASSERT_EQ(state.chatLines.size(), 1u);
    state.chatLines.clear();
    rows.Fill(state, 1, 1);
    ASSERT_EQ(state.chatLines.size(), 1u);
    rows.AddMessage("World", 1);
    rows.Fill(state, 1, 2);
    ASSERT_EQ(state.chatLines.size(), 2u);
    rows.Fill(state, 191, 3);
    EXPECT_FLOAT_EQ(state.chatLines[0].alpha, 0.25f);
    ChatLog other;
    other.AddMessage("New", 191);
    other.Fill(state, 191, 4);
    ASSERT_EQ(state.chatLines.size(), 1u);
    EXPECT_EQ(state.chatLines.front().text, "New");
    other.Clear();
    other.Fill(state, 191, 5);
    EXPECT_TRUE(state.chatLines.empty());
    EXPECT_TRUE(state.rawChat.empty());
}

TEST(ChatSender, ServerIdentityPrecedesDecoratedNames) {
    struct Player {
        std::string uuid, xuid, name;
        std::optional<std::string> javaDisplayName;
    };
    std::vector<Player> roster{{"one", "101", "RealName", "§a[VIP] AirTymer"}, {"two", "102", "Bob", {}}};
    java::RichChat line{"§7AirTymer » hi"};
    auto resolve = [&] {
        return chat_sender::resolve(roster, line, StripFormatCodes);
    };
    EXPECT_EQ(resolve(), "one");
    line.senderUuid = "two";
    EXPECT_EQ(resolve(), "two");
    line.senderUuid.clear();
    line.senderXuid = "102";
    EXPECT_EQ(resolve(), "two");
    line.senderXuid = "999";
    EXPECT_TRUE(resolve().empty());
    line.senderXuid.clear();
    roster.back().javaDisplayName = "AirTymer";
    EXPECT_TRUE(resolve().empty());
    line.text = "[VIP] <bob> hey";
    EXPECT_EQ(resolve(), "two");
    line.text = "<[VIP] bob> hey";
    EXPECT_EQ(resolve(), "two");
    line.text = "A message mentioning Bob » hi";
    EXPECT_TRUE(resolve().empty());
}

// Lines as Swim, The Hive and other servers send them.
TEST(ChatSender, FindsPlayersBehindRanksIconsAndCustomNames) {
    struct Player {
        std::string uuid, xuid, name;
        std::optional<std::string> javaDisplayName;
    };
    const std::vector<Player> roster{{"one", "", "Alpha12", {}},
                                     {"two", "", "Two Words", {}},
                                     {"three", "", "Words", {}},
                                     {"four", "", "§7[§aRookie§7] §7Decorated§r", {}},
                                     {"five", "505", "RealName", {}}};
    const std::vector<std::pair<std::string, std::string>> shown{
        {"five", "§dNickname§8 [§aU§8]\n§6 Level 15"}};
    const auto sender = [&](const std::string& text, const std::string& xuid = {}) {
        java::RichChat line{text};
        line.senderXuid = xuid;
        return chat_sender::resolve(roster, line, StripFormatCodes, shown);
    };
    EXPECT_EQ(sender("§7(§9MVP§7)§9 Alpha12§r§7 » §fhello"), "one");
    EXPECT_EQ(sender("§b{NA} §7Alpha12 §r§7[§6Bronze II§r§7]§r§r§7 » §fhello"), "one");
    EXPECT_EQ(sender("\uE0F8  §7Alpha12 §7§l» §r§fhello"), "one");
    EXPECT_EQ(sender("\uE1C5 §d40 §iAlpha12§8 [§iU§8] §7§l» §rhello"), "one");
    EXPECT_EQ(sender("§cOwner §7~Alpha12§r: hello"), "one");
    EXPECT_EQ(sender("Party > [VIP] Alpha12: hello"), "one");
    EXPECT_EQ(sender("[Alpha12]: hello"), "one");
    EXPECT_EQ(sender("§7Two Words§r » hello"), "two") << "the longer name, not the one inside it";
    EXPECT_EQ(sender("§7[§bVIP§7] §7Decorated§r » hello"), "four");
    EXPECT_EQ(sender("§dNickname§8 [§aU§8] §7» hello"), "five");
    EXPECT_EQ(sender("§dNickname§8 [§aU§8] §7» hello", "505"), "five");
    EXPECT_TRUE(sender("§dNickname§8 [§aU§8] §7» hello", "606").empty()) << "the ID is of somebody else";
    EXPECT_EQ(sender("§7Alpha12 » hello", "606"), "one") << "the list has no ID to compare";

    EXPECT_TRUE(sender("» §7Alpha12§r crossed §7Decorated").empty());
    EXPECT_TRUE(sender("§a§l» §r§7Alpha12 joined. §8[12/12]").empty());
    EXPECT_TRUE(sender("Unknown » ask Alpha12: he knows").empty());
    EXPECT_TRUE(sender("[Alpha12] Unknown » hello").empty()) << "a clan with the name of a player";
    EXPECT_TRUE(sender("§c[-] §7Alpha12").empty());
}

TEST(ChatCommands, FiltersBranchesAndGroupsCoordinates) {
    ChatLog chat;
    HudState hud;
    const CommandParam biome{.name = "biome", .values = {"biome"}, .hardEnum = true};
    const CommandParam structure{.name = "structure", .values = {"structure"}, .hardEnum = true};
    const CommandParam region{.name = "name", .values = {"minecraft:plains"}};
    const CommandParam building{.name = "name", .values = {"village"}, .hardEnum = true};
    const CommandParam pos{.name = "position", .position = true};
    const CommandParam block{.name = "block", .values = {"stone"}, .hardEnum = true};
    const CommandParam target{.name = "target", .target = true};
    chat.SetCommands({{"locate", "", {{biome, region}, {structure, building}}},
                      {"fill", "", {{pos, pos, block}}},
                      {"give", "", {{target, block}}}});
    const auto check = [&](const std::string& input, const std::string& expected) {
        chat.Open(input, 0);
        chat.Fill(hud, 0, 0);
        EXPECT_EQ(hud.chatSuggestions, std::vector<std::string>{expected}) << input;
        chat.Close();
    };
    check("/locate biome ", "minecraft:plains");
    check("/locate STRUCTURE ", "village");
    check("/locate structure minecraft:v", "minecraft:village");
    check("/fill ~ ~ ~ 12 -4 11 st", "stone");
    check("/give \"Alice Smith\" st", "stone");
    check("/give @a[name=\"Alice Smith\", r=5] st", "stone");
}
