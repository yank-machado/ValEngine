#include "game/mods/mod_file.h"
#include "engine/core/safe_file.h"
#include "game/settings/keys.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {
    std::string trimmed(const std::string& t) {
        const size_t a = t.find_first_not_of(" \t\r"), b = t.find_last_not_of(" \t\r");
        return a == t.npos ? "" : t.substr(a, b - a + 1);
    }

    std::vector<std::string> split(const std::string& t, char by) {
        std::vector<std::string> r;
        std::stringstream s(t);
        for (std::string part; std::getline(s, part, by);) r.push_back(trimmed(part));
        return r;
    }

    std::string lower(std::string t) {
        for (char& c : t) c = char(std::tolower(static_cast<unsigned char>(c)));
        return t;
    }

    bool number(const std::string& t, float& to) {
        char* end = nullptr;
        const float v = std::strtof(t.c_str(), &end);
        if (end == t.c_str() || *end || !std::isfinite(v)) return false;
        to = v;
        return true;
    }

    int keyOf(const std::string& name) {
        for (int k = 1; k < kKeyCount; k++)
            if (lower(keyName(k)) == lower(name)) return k;
        if (name.size() == 1 && std::isalnum(static_cast<unsigned char>(name[0]))) return std::toupper(static_cast<unsigned char>(name[0]));
        return 0;
    }

    std::string utf8(const fs::path& p) {
        const std::u8string t = p.u8string();
        return {t.begin(), t.end()};
    }

    // One line of a file of ours: what would end it or split it is written with a bar.
    std::string escaped(const std::string& t) {
        std::string r;
        for (const char c : t) c == '\n' ? r += "\\n" : c == '\r' ? r += "\\r" : c == '\t' ? r += "\\t" : c == '\\' ? r += "\\\\" : r += c;
        return r;
    }
    std::string plain(const std::string& t) {
        std::string r;
        for (size_t i = 0; i < t.size(); i++)
            if (t[i] == '\\' && i + 1 < t.size()) {
                const char c = t[++i];
                r += c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c;
            } else r += t[i];
        return r;
    }

    // "Size | 1 | 0.5 | 2", by the kind of the option
    std::string fill(ModOption& o, const std::string& text) {
        const std::vector<std::string> p = split(text, '|');
        if (p.empty() || p[0].empty()) return "has no name";
        o.name = p[0];
        if (o.kind == ModOption::Key) {
            if (p.size() > 1 && !p[1].empty() && !(o.standard = float(keyOf(p[1])))) return "has a key nobody knows, \"" + p[1] + "\"";
        } else if (o.kind == ModOption::Switch) o.standard = p.size() > 1 && lower(p[1]) == "on" ? 1.f : 0.f;
        else if (o.kind == ModOption::Number) {
            if (p.size() != 4 || !number(p[1], o.standard) || !number(p[2], o.least) || !number(p[3], o.most) || o.least >= o.most) return "has to be: name | value | least | most";
            o.standard = std::clamp(o.standard, o.least, o.most);
        } else {
            if (p.size() != 3) return "has to be: name | value | one, another";
            o.choices = split(p[2], ',');
            const auto at = std::find(o.choices.begin(), o.choices.end(), p[1]);
            if (at == o.choices.end()) return "starts with something that is not in its list";
            o.standard = float(at - o.choices.begin());
            o.most = float(o.choices.size() - 1);
        }
        return "";
    }
}

int keyCalled(const std::string& name) { return keyOf(name); }

const ModOption* ModFile::option(const std::string& wanted) const {
    for (const ModOption& o : options)
        if (o.id == wanted) return &o;
    return nullptr;
}

ModFile readMod(const fs::path& folder) {
    ModFile m;
    m.folder = folder;
    m.id = m.name = utf8(folder.filename());
    std::ifstream f(folder / "mod.txt");
    if (!f) {
        m.error = "mod.txt is missing";
        return m;
    }
    std::error_code e;
    int line = 0;
    const auto fails = [&](const std::string& why) {
        if (m.error.empty()) m.error = "mod.txt:" + std::to_string(line) + ": " + why;
    };
    for (std::string l; std::getline(f, l);) {
        line++;
        if (line == 1 && l.starts_with("\xEF\xBB\xBF")) l.erase(0, 3);
        l = trimmed(l);
        if (l.empty() || l[0] == '#') continue;
        const size_t is = l.find('=');
        if (is == l.npos) {
            fails("a line has to be: what = value");
            continue;
        }
        const std::string what = trimmed(l.substr(0, is)), value = trimmed(l.substr(is + 1));
        static constexpr const char* kKinds[]{"key", "switch", "number", "choice"};
        const size_t space = what.find(' ');
        const auto kind = std::find(std::begin(kKinds), std::end(kKinds), what.substr(0, space));
        if (what == "name") m.name = value.empty() ? m.id : value.substr(0, 60);
        else if (what == "author") m.author = value.substr(0, 60);
        else if (what == "version") m.version = value.substr(0, 20);
        else if (what == "about") m.about = value.substr(0, 400);
        else if (what == "api") {
            if (float n = 0; !number(value, n) || n < 1) fails("api has to be a number");
            else if (n > float(ModFile::kApi)) fails("it was made for a newer ValEngine");
        } else if (kind != std::end(kKinds) && space != what.npos) {
            ModOption o;
            o.kind = ModOption::Kind(kind - std::begin(kKinds));
            o.id = trimmed(what.substr(space));
            if (o.id.empty() || std::any_of(o.id.begin(), o.id.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '_'; })) fails("an option is called with letters, numbers and _");
            else if (m.option(o.id)) fails("there are two options called " + o.id);
            else if (const std::string why = fill(o, value); !why.empty()) fails("the option " + o.id + " " + why);
            else m.options.push_back(std::move(o));
        } else fails("nobody knows what \"" + what + "\" is");
    }
    if (m.error.empty() && !fs::is_regular_file(folder / "main.lua", e)) m.error = "main.lua is missing";
    return m;
}

std::vector<ModFile> listMods(const fs::path& folder) {
    std::vector<ModFile> r;
    std::error_code e;
    for (const auto& f : fs::directory_iterator(folder, e))
        if (f.is_directory(e)) r.push_back(readMod(f.path()));
    std::sort(r.begin(), r.end(), [](const ModFile& a, const ModFile& b) { return a.name != b.name ? lower(a.name) < lower(b.name) : a.id < b.id; });
    return r;
}

fs::path modPath(const fs::path& folder, const std::string& name) {
    if (name.empty() || name.size() > 200 || name.find_first_of("\\:*?\"<>|") != name.npos || name[0] == '/') return {};
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 32) return {};
    for (const std::string& part : split(name, '/'))
        if (part.empty() || part.back() == '.' || part[0] == '.') return {};
    std::error_code e;
    const fs::path file = folder / fs::path(std::u8string(name.begin(), name.end()));
    // a link inside the folder could still lead out of it
    const fs::path home = fs::weakly_canonical(folder, e), real = fs::weakly_canonical(file, e);
    const fs::path way = real.lexically_relative(home);
    return e || way.empty() || *way.begin() == ".." ? fs::path{} : file;
}

fs::path newModFolder(const fs::path& folder, const std::string& name) {
    std::string id;
    for (const char c : lower(name))
        if (std::isalnum(static_cast<unsigned char>(c)) && static_cast<unsigned char>(c) < 128) id += c;
        else if (!id.empty() && id.back() != '-') id += '-';
    while (!id.empty() && id.back() == '-') id.pop_back();
    id = id.substr(0, 40);
    if (id.empty()) id = "mod";
    for (const char* taken : {"con", "nul", "aux", "prn"})  // Windows keeps them
        if (id == taken) id += "-mod";
    std::error_code e;
    fs::path r = folder / id;
    for (int n = 2; fs::exists(r, e); n++) r = folder / (id + '-' + std::to_string(n));
    return r;
}

float ModChoices::value(const ModFile& m, const ModOption& o) const {
    const auto one = mods.find(m.id);
    if (one == mods.end()) return o.standard;
    const auto v = one->second.options.find(o.id);
    if (v == one->second.options.end()) return o.standard;
    if (o.kind == ModOption::Key) return std::clamp(std::floor(v->second), 0.f, float(kKeyCount - 1));
    if (o.kind == ModOption::Switch) return v->second > 0 ? 1.f : 0.f;
    return std::clamp(o.kind == ModOption::Choice ? std::floor(v->second) : v->second, o.least, o.most);
}

bool ModChoices::read(const fs::path& file) {
    std::ifstream f(file);
    if (!f) return false;
    for (std::string l; std::getline(f, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        std::vector<std::string> p;
        std::stringstream s(l);
        for (std::string part; std::getline(s, part, '\t');) p.push_back(plain(part));
        if (l.ends_with('\t')) p.emplace_back();
        if (p.size() < 2) continue;
        if (p[0] == "author") author = p[1];
        else if (p[0] == "given") given.push_back(p[1]);
        else if (p[0] == "mod" && p.size() > 2) mods[p[1]].on = p[2] == "on";
        else if (float v = 0; p[0] == "option" && p.size() > 3 && number(p[3], v)) mods[p[1]].options[p[2]] = v;
        else if (p[0] == "saved" && p.size() > 4) {
            ModValue& to = mods[p[1]].saved[p[2]];
            if (p[3] == "text") to = p[4];
            else if (p[3] == "is") to = p[4] == "true";
            else to = std::strtod(p[4].c_str(), nullptr);
        }
    }
    return true;
}

bool ModChoices::write(const fs::path& file) const {
    std::error_code e;
    fs::create_directories(file.parent_path(), e);
    fs::path fresh = file;
    fresh.replace_extension(".tmp");
    std::ofstream f(fresh);
    f.precision(15);
    if (!author.empty()) f << "author\t" << escaped(author) << '\n';
    for (const std::string& g : given) f << "given\t" << escaped(g) << '\n';
    for (const auto& [id, m] : mods) {
        const std::string name = escaped(id);
        f << "mod\t" << name << '\t' << (m.on ? "on" : "off") << '\n';
        for (const auto& [o, v] : m.options) f << "option\t" << name << '\t' << o << '\t' << v << '\n';
        for (const auto& [k, v] : m.saved) {
            f << "saved\t" << name << '\t' << escaped(k) << '\t';
            if (const bool* is = std::get_if<bool>(&v)) f << "is\t" << (*is ? "true" : "false") << '\n';
            else if (const double* n = std::get_if<double>(&v)) f << "number\t" << *n << '\n';
            else f << "text\t" << escaped(std::get<std::string>(v)) << '\n';
        }
    }
    f.close();
    return f && settleFile(fresh, file);
}
