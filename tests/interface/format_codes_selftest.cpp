#include "client/systems/text/FormatCodes.hpp"
#include "client/systems/text/JavaFont189.hpp"
#include "network/java/JavaLegacyText.hpp"
#include "client/ui/Scene.hpp"

#include <gtest/gtest.h>
#include <cstdio>
#include <string>

using namespace perlin::ui;

namespace {
    std::string Spans(const std::string& text) {
        std::string out;
        char buf[32];
        for (const FormatRun& run : ParseFormatCodes(text, false)) {
            std::string style;
            if (run.hasColor) {
                std::snprintf(buf, sizeof buf, "#%06X", run.rgb & 0xFFFFFFu);
                style += buf;
            }
            if (run.bold)
                style += style.empty() ? "bold" : " bold";
            if (run.italic)
                style += style.empty() ? "italic" : " italic";
            out += style.empty() ? run.text : "[" + style + "]" + run.text + "[/]";
        }
        return out;
    }
}

TEST(FormatCodes, SplitsTextIntoRuns) {
    EXPECT_EQ(Spans("\xC2\xA7l\xC2\xA7"
                    "cA\xC2\xA7"
                    "aB\xC2\xA7rC"),
              "[#FF5555 bold]A[/][#55FF55 bold]B[/]C")
        << "colour keeps bold";

    EXPECT_EQ(Spans("ab\xC2\xA7"
                    "ecd"),
              "ab[#FFFF55]cd[/]")
        << "mid-word";

    EXPECT_EQ(Spans("\xC2\xA7mx\xC2\xA7nY"), "[#971607]x[/][#B4684D]Y[/]") << "m and n";
}

TEST(FormatCodes, PacksOverrideColors) {
    SetFormatColorOverrides({{'i', 0xD461FF}});
    EXPECT_EQ(Spans("\xC2\xA7ix"), "[#D461FF]x[/]") << "pack override";
    SetFormatColorOverrides({});
    EXPECT_EQ(Spans("\xC2\xA7ix"), "[#CECACA]x[/]") << "override cleared";
    EXPECT_EQ(Spans("\xC2\xA7ox"), "[italic]x[/]");
}

TEST(FormatCodes, SceneLabelsPreservePlainTextAndSampleFormattingOnEachDraw) {
    EXPECT_TRUE(ParseFormatRuns("", "").empty());
    const std::string plain = "  Lobby \u00bb \ue100  ";
    const auto runs = ParseFormatRuns(plain, "");
    ASSERT_EQ(runs.size(), 1u);
    EXPECT_EQ(runs[0].text, plain);
    EXPECT_TRUE(runs[0].color.empty());
    EXPECT_TRUE(runs[0].colored.empty());
    const auto score = ParseFormatRuns("102", "#ff5555");
    ASSERT_EQ(score.size(), 1u);
    EXPECT_EQ(score[0].color, "#ff5555");
    EXPECT_EQ(score[0].colored, "1");

    const std::string label = "A\r\n\u00a7i\u00a7lLobby";
    SetFormatColorOverrides({{'i', 0x0010ff}});
    const auto custom = ParseFormatRuns(label, "#ffffff", 0.5f, true);
    SetFormatColorOverrides({});
    ASSERT_EQ(custom.size(), 3u);
    EXPECT_EQ(custom[0].text, "A");
    EXPECT_EQ(custom[1].text, "\n");
    EXPECT_EQ(custom[1].color, "#ffffff");
    EXPECT_EQ(custom[2].text, "Lobby");
    EXPECT_EQ(custom[2].color, "#0010ff80");
    EXPECT_EQ(custom[2].weight, "bold");
    const auto normal = ParseFormatRuns(label, "", 1.f);
    ASSERT_EQ(normal.size(), 2u);
    EXPECT_EQ(normal[0].text, "A ");
    EXPECT_EQ(normal[1].color, "#cecacaff");
}

TEST(FormatCodes, StripsCodes) {
    EXPECT_EQ(StripFormatCodes("\xC2\xA7\xC3\xA9x"), "x") << "multibyte code strip";
    EXPECT_EQ(Spans("\xC2\xA7\xC3\xA9x"), "x") << "multibyte code";
    EXPECT_EQ(StripFormatCodes("a\xC2\xA7"
                               "bc"),
              "ac");
}

TEST(FormatCodes, StateCarriesOver) {
    FormatState st;
    st.Apply('l');
    st.Apply('C');
    EXPECT_TRUE(st.bold) << "state after bold + colour";
    EXPECT_TRUE(st.hasColor);
    EXPECT_EQ(st.rgb, 0xFF5555);
    EXPECT_EQ(st.Codes(), "\xC2\xA7"
                          "c\xC2\xA7l")
        << "codes to carry over a wrap";
    EXPECT_FALSE(st.Apply('z')) << "unknown code ignored";
    st.Apply('r');
    EXPECT_FALSE(st.bold);
    EXPECT_FALSE(st.hasColor);
    EXPECT_TRUE(st.Codes().empty());
}

TEST(FormatCodes, JavaCodes) {
    const auto javaRuns = ParseFormatCodes(perlin::java::LegacyDisplayText("\xc2\xa7"
                                                                           "9\xc2\xa7"
                                                                           "nA\xc2\xa7"
                                                                           "mB\xc2\xa7"
                                                                           "cC"),
                                           false);
    EXPECT_EQ(javaRuns.size(), 3) << "Java format spans";
    if (javaRuns.size() == 3) {
        EXPECT_EQ(javaRuns[0].rgb, 0x5555FF) << "Java blue underline";
        EXPECT_TRUE(javaRuns[0].underline);
        EXPECT_FALSE(javaRuns[0].strike);
        EXPECT_TRUE(javaRuns[1].underline);
        EXPECT_TRUE(javaRuns[1].strike);
        EXPECT_EQ(javaRuns[2].rgb, 0xFF5555) << "Java color clears styles";
        EXPECT_FALSE(javaRuns[2].underline);
        EXPECT_FALSE(javaRuns[2].strike);
    }
    const auto sceneRuns = ParseFormatRuns(perlin::java::LegacyDisplayText("\xc2\xa7"
                                                                           "mA\xc2\xa7"
                                                                           "nB"),
                                           "#ffffff");
    ASSERT_EQ(sceneRuns.size(), 2) << "Java decorations reach scene runs";
    EXPECT_TRUE(sceneRuns[0].strike);
    EXPECT_FALSE(sceneRuns[0].underline);
    EXPECT_TRUE(sceneRuns[1].strike);
    EXPECT_TRUE(sceneRuns[1].underline);
}

TEST(FormatCodes, BedrockBlue) {
    EXPECT_EQ(Spans("\xc2\xa7"
                    "9x"),
              "[#5555FF]x[/]")
        << "Bedrock blue matches the game palette";
}

TEST(FormatCodes, StateKeepsDecorations) {
    FormatState st;
    st.Apply('~');
    st.Apply('{');
    st.Apply('}');
    EXPECT_EQ(st.Codes(), "\xc2\xa7"
                          "~\xc2\xa7"
                          "{\xc2\xa7"
                          "}")
        << "decorations survive wrap";
}

TEST(FormatCodes, ObfuscatedReplacesSymbols) {
    const std::string text = "\xc2\xa7k###\xc2\xa7r Epic Victory! \xc2\xa7k# #";
    bool changed = false;
    for (int frame = 0; frame < 20; ++frame) {
        const auto runs = ParseFormatCodes(text, false);
        ASSERT_EQ(runs.size(), 3);
        EXPECT_EQ(runs[1].text, " Epic Victory! ");
        EXPECT_EQ(runs[2].text[1], ' ') << "spaces stay";
        changed |= runs[0].text != "###";
        for (const char c : runs[0].text)
            EXPECT_EQ(perlin::ui::font189::CharWidth(static_cast<uint8_t>(c)),
                      perlin::ui::font189::CharWidth('#'));
    }
    EXPECT_TRUE(changed);
}
