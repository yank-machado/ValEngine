// The look of everything written over the game: fonts, colors, shadow and the pieces every HUD is made of. Change it here and it
// changes everywhere. No boxes or backgrounds: the pieces float on the screen.
#pragma once
#include <imgui.h>
#include "game/ui/language.h"
#include <string>
#include <vector>

namespace hud {
    inline constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
    inline constexpr ImU32 kPale = IM_COL32(236, 230, 255, 255);  // names and phrases
    inline constexpr ImU32 kLilac = IM_COL32(196, 176, 255, 255);  // what comes with a main number
    inline constexpr ImU32 kRed = IM_COL32(255, 74, 82, 255);
    inline constexpr ImU32 kGold = IM_COL32(255, 206, 84, 255);
    inline constexpr ImU32 kBlue = IM_COL32(110, 200, 255, 255);

    enum class Font { Text, Number };  // light for names and phrases, heavy for numbers
    void loadFonts();
    ImFont* codeFont();  // with every letter as wide, for code
    bool canDisplay(Language language);
    std::vector<std::string> languageNames();
    void mergeChinese(float size, bool bold = false, ImFont* input = nullptr);
    void mergeSymbols(float size);  // gives the last font the letters and symbols it lacks

    // Everything goes to the background list, over the world and under the windows, unless another list is given.
    float paragraph(ImDrawList* list, ImFont* font, float size, ImVec2 at, float wrap, const std::string& text, ImU32 color);
    void draw(Font font, ImVec2 center, float size, ImU32 color, const char* text, ImDrawList* list = nullptr);
    void drawLeft(Font font, ImVec2 left, float size, ImU32 color, const char* text);  // left: where it starts, at half its height
    std::string shortened(std::string text, float size, float width);  // cut with "..." where it would pass the width

    // Pieces side by side on the same line of writing, such as the points and the accuracy.
    struct Piece {
        std::string text;
        float size = 0;
        ImU32 color = kWhite;
        Font font = Font::Number;
        float gap = 0;  // space before it
    };
    void drawRow(ImVec2 center, const std::vector<Piece>& pieces);
    // A main number and what comes with it, smaller and in lilac.
    void drawPair(ImVec2 center, float size, const std::string& main, const std::string& with, ImU32 color = kWhite);

    // Numbers with their names under them.
    struct Stat {
        std::string value;
        const char* name;
        ImU32 color = kWhite;
    };
    void drawStats(ImVec2 center, const std::vector<Stat>& stats, float size, float spacing, float nameSize);
}
