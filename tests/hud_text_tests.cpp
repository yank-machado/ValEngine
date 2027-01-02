#include "app/hud_style.h"
#include <cstdio>

// Exercise the real ImGui wrapping path without a window, renderer or game data.
int main() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1280, 720};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    setLanguage(Language::English);
    io.Fonts->AddFontDefault();
    ImFont* face = io.Fonts->Fonts.back();
    const int original = face->Sources.Size;
    hud::mergeChinese(16);
    if (face->Sources.Size != original) return 1;
    ImGui::NewFrame();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    constexpr float size = 18;
    int failures = 0;
    const auto paragraph = [&](const char* text, int lines) {
        const int before = draw->VtxBuffer.Size;
        const float height = hud::paragraph(draw, ImGui::GetFont(), size, {0, 0}, 500, text, IM_COL32_WHITE);
        if (height != lines * size) {
            std::printf("Expected %d lines, got %.1f pixels\n", lines, height);
            ++failures;
        }
        return draw->VtxBuffer.Size - before;
    };
    const int both = paragraph("Hello", 1) + paragraph("世界", 1);
    if (both == 0 || paragraph("Hello\n世界", 2) != both || paragraph("Hello\r\n\r\n世界", 3) != both)
        ++failures;
    paragraph("\n第一行\n\nVALORANT 123", 4);
    paragraph("第一行\n", 1);
    ImGui::EndFrame();
    // A minimal Windows installation may not have the optional Chinese fonts.
    if (hud::canDisplay(Language::Chinese)) {
        for (Language language : {Language::Chinese, Language::English}) {
            setLanguage(language);
            io.Fonts->ClearFonts();
            ImFont* current = io.Fonts->AddFontDefault();
            hud::mergeChinese(16);
            if (current->Sources.Size != original + int(inChinese())) ++failures;
            ImGui::NewFrame();
            if (inChinese() && !current->IsGlyphInFont(ImWchar(L'中'))) ++failures;
            ImGui::TextUnformatted(tr("GENERAL"));
            ImGui::EndFrame();
        }
    }
    ImGui::DestroyContext();
    return failures ? 1 : 0;
}
