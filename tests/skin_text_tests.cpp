#include "game/ui/language.h"
#include "game/weapons/skins.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

// Synthetic labels only. No game installation, network or specific IME is needed.
int main() {
    const auto folder = fs::temp_directory_path() / ("ValEngine-skin-text-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder / "zh-CN");
    const auto base = folder / "sample.skins", text = folder / "zh-CN" / base.filename();
    std::ofstream(base) << "Moon Light\tplain\tone\nMoon Light (Variant 1 Blue)\tblue\ttwo\nAnother\tother\tthree\n";
    int errors = 0;
    const auto check = [&](bool ok, const char* name) {
        if (!ok) {
            std::printf("FAIL %s\n", name);
            ++errors;
        }
    };
    setLanguage(Language::Chinese);
    const auto original = loadSkins(base);
    check(needsSkinText(base) && original.size() == 3 && original[1].title() == "Moon Light", "missing translations");
    // IDs, rather than the order or the title, determine which colour a label belongs to.
    std::ofstream(text) << "blue\t月光\t炫彩1 蓝色\tyueguang yg\txuancai1lanse xcls\t\n"
                        << "unused\t忽略\t\thulue hl\t\t\n"
                        << "plain\t月光\t\tyueguang yg\t\t\n"
                        << "other\tincomplete\n";
    fs::last_write_time(text, fs::last_write_time(base));
    const auto skins = loadSkins(base);
    check(!needsSkinText(base) && skins.size() == original.size(), "matching optional labels");
    if (skins.size() == 3 && original.size() == 3) {
        const auto& blue = skins[1];
        check(blue.title() == "月光" && blue.variantName() == "炫彩1 蓝色", "Chinese display");
        check(blue.color == original[1].color && blue.level == original[1].level && blue.family() == skins[0].family(), "stable paths and family");
        check(skins[2].displayName() == "Another" && SkinQuery("another").matches(&skins[2]), "partial translation fallback");
        for (auto language : {Language::Chinese, Language::English}) {
            setLanguage(language);
            for (const char* query : {"月光", "月 光", "Moon Light", "MOONLIGHT", "YueGuang", "yg", "月光 BLUE", "light 蓝色", "YG lanse", "other, 月光"})
                check(SkinQuery(query).matches(&blue), query);
            check(!SkinQuery("月光 蓝色").matches(&skins[0]), "specific variant");
            check(!SkinQuery("月光 -blue").matches(&blue), "exclude colour");
            check(!SkinQuery("unknown").matches(&blue), "no match");
        }
        check(blue.title() == "Moon Light" && blue.variantName() == "Variant 1 Blue", "English display after switching");
    }
    fs::last_write_time(base, fs::last_write_time(text) + std::chrono::seconds(5));
    const auto stale = loadSkins(base);
    check(needsSkinText(base) && stale.size() == 3 && !SkinQuery("月光").matches(&stale.front()), "ignore outdated translations");
    fs::remove(text);
    fs::remove(base);
    fs::remove(folder / "zh-CN");
    fs::remove(folder);
    return errors ? 1 : 0;
}
