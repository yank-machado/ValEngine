// UI text only. Keep asset names, file formats and user text in their original form.
#pragma once
#include <cstring>
#include <span>
#include <string>
#include <string_view>

// The menu uses this order. Preferences use locale codes. A new one is a file in locales/ and a line in language.cpp (docs/TRANSLATING.md).
enum class Language { English, Chinese, Portuguese, Spanish, French, Count };

struct Translation {
    const char *key, *text;
};

struct Locale {
    const char *code, *name;
    std::span<const Translation> labels;
};

const Locale& localeInfo(Language choice);
Language languageFor(std::string_view tag);
void setLanguage(Language choice);
bool inEnglish();
bool inChinese();

// An untranslated label keeps its English spelling and lifetime.
const char* tr(const char* english);
// Of a text that only gets to tr() later, through a table or a variable: tools/translations.ps1 finds it by this name.
constexpr const char* trLater(const char* english) { return english; }
// "path" or "paths", from the English singular. The plural is a text of its own in the languages that have one.
std::string trPlural(const char* singular, size_t n);
// Also the accented letters, as in "músicas" and "équiper".
std::string upperCase(std::string text);
std::string trCount(const char* english, int count);
std::string doorPrompt(int seconds);
inline std::string tr(const std::string& english) { return tr(english.c_str()); }

// Text inputs have a byte limit. Never split a UTF-8 character in a longer imported name.
template<size_t N> void copyLabel(char (&buffer)[N], const std::string& text) {
    size_t n = text.size() < N ? text.size() : N - 1;
    while (n && n < text.size() && (text[n] & 0xC0) == 0x80) n--;
    std::memcpy(buffer, text.data(), n);
    buffer[n] = 0;
}
