// mkw100: a My Stuff folder like Riivolution's on a Wii. Files the player drops in <stage>\MyStuff
// (next to WiiCompiled.exe; [paths] my_stuff in Config.toml names another folder) are loaded in
// place of the disc's or the mod pack's files: courses (.szs), UI and texture archives (.szs),
// music (.brstm), kart and character archives, sound banks.
//
// dvd.cpp applies the folder at DVDInit, after the Riivolution overlays (Retro Rewind, Item Fever,
// 8P) and the CPU skins, so My Stuff wins over all of them. Each
// file is matched two ways:
//   - by path: MyStuff\Race\Course\castle_course.szs replaces /Race/Course/castle_course.szs only;
//   - by name: any other file (MyStuff\castle_course.szs, or one in a folder that is no disc path)
//     replaces every disc or mod file of that name, as Riivolution's My Stuff does.
// Only files the game already has are replaced; a new name adds nothing (the game's code would not
// load it). Names compare without case. The folder is read once at start: changes apply from the
// next start. Every replacement is logged as "[my-stuff] /disc/path <- host file".
//
// On by default: an empty or missing folder changes nothing. [local_vs] my_stuff = false (or the
// checkbox in F10 > Screen and sound) switches it off; MKW100_MY_STUFF=<folder> or =0 overrides both.

#include "hle/my_stuff.h"

#include "runtime_config.h"
#include "runtime_log.h"
#include "settings_menu.h"


#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace MyStuff {
namespace {

namespace fs = std::filesystem;

bool ConfiguredOn() {
    return RuntimeConfigFile::Get().localVsMyStuff.value_or(true);
}

// The setting at start: the folder is applied once, at DVDInit.
bool BootOn() {
    static const bool on = [] {
        if (const char* v = std::getenv("MKW100_MY_STUFF")) return std::string(v) != "0";
        return ConfiguredOn();
    }();
    return on;
}

fs::path Folder() {
    if (const char* v = std::getenv("MKW100_MY_STUFF"); v && std::string(v) != "0" && std::string(v) != "1") {
        return RuntimeConfigFile::PathFromUtf8(v);
    }
    const auto& configured = RuntimeConfigFile::Get().myStuffFolder;
    if (configured && !configured->empty()) return RuntimeConfigFile::ResolveRelativeToConfig(*configured);
    const auto exe = RuntimeConfigFile::ExecutableDirectory();
    return exe ? *exe / "MyStuff" : fs::path{};
}

std::atomic<int> g_chosen{-1};
std::atomic<unsigned> g_replaced{0};
std::atomic<unsigned> g_unmatched{0};
std::atomic<bool> g_applied{false};
std::map<std::string, fs::path> g_files;  // disc path in small letters -> the file there; game thread
bool g_listed = false;

} // namespace
} // namespace MyStuff

std::optional<std::filesystem::path> MyStuff::ActiveFolder() {
    if (!BootOn()) {
        RT_LOGF("my-stuff", "My Stuff folder is off\n");
        return std::nullopt;
    }
    const fs::path folder = Folder();
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec)) return std::nullopt;
    g_applied = true;
    return folder;
}

namespace MyStuff {
namespace {

// Archives of the menus and of the picture over the race change no race.
bool ChangesRaces(const std::string& discPath) {
    std::string name = discPath.substr(discPath.rfind('/') + 1);
    const size_t dot = name.rfind('.');
    const std::string extension = dot == std::string::npos ? std::string() : name.substr(dot);
    if (extension != ".szs" && extension != ".arc" && extension != ".bin" && extension != ".rel") return false;
    if (discPath.starts_with("/mkw100/")) return false;  // the skins of computer racers, each player's own choice
    if (discPath.starts_with("/scene/model/")) return false;  // the karts and drivers in the menus
    static constexpr std::array<std::string_view, 12> kPictures = {"race",  "title", "menusingle", "menumulti", "menuother", "channel",
                                                                   "event", "globe", "present",    "award",     "font",      "competition"};
    name = name.substr(0, dot);
    name = name.substr(0, name.find('_'));  // without the language
    return std::find(kPictures.begin(), kPictures.end(), name) == kPictures.end();
}

uint64_t Mix(uint64_t hash, const char* data, size_t size) {  // FNV-1a
    for (size_t i = 0; i < size; ++i) hash = (hash ^ uint8_t(data[i])) * 0x100000001B3ull;
    return hash;
}

} // namespace
} // namespace MyStuff

uint64_t MyStuff::RaceFilesHash() {
    if (!g_listed) ListReplaced();
    uint64_t hash = 0xCBF29CE484222325ull;
    size_t count = 0;
    std::vector<char> chunk(1 << 20);
    for (const auto& [discPath, path] : g_files) {  // in the same order everywhere
        if (!ChangesRaces(discPath)) continue;
        ++count;
        hash = Mix(hash, discPath.c_str(), discPath.size() + 1);
        std::ifstream file(path, std::ios::binary);
        while (file) {
            file.read(chunk.data(), std::streamsize(chunk.size()));
            hash = Mix(hash, chunk.data(), size_t(file.gcount()));
        }
    }
    if (count == 0) return 0;
    RT_LOGF("my-stuff", "%zu files there change races: online, everybody needs the same ones (%016llx)\n", count, (unsigned long long)hash);
    return hash != 0 ? hash : 1;
}

void MyStuff::SetReplaced(unsigned replaced, unsigned unmatched, std::map<std::string, std::filesystem::path> files) {
    g_replaced = replaced;
    g_unmatched = unmatched;
    g_files = std::move(files);
    g_listed = true;
}

void MyStuff::BindSettings() {
    SettingsMenu::Bind("local_vs.my_stuff", {
        .get = [] { return g_chosen.load() < 0 ? int(BootOn()) : g_chosen.load(); },
        .set = [](int to) {
            g_chosen = to;
            RuntimeConfigFile::WriteSetting("local_vs", "my_stuff", to != 0 ? "true" : "false");
        },
        .normal = 1,
        .note = [] {
            const std::string folder = RuntimeConfigFile::PathToUtf8(Folder());
            if (g_chosen.load() == 0 || (g_chosen.load() < 0 && !BootOn())) return std::string("Off: the game and its mod load only their own files.");
            if (!g_applied.load()) return "Put .szs, .brstm and other game files in " + folder;
            std::string text = std::to_string(g_replaced.load()) + " files replaced from " + folder;
            if (g_unmatched.load() != 0) text += "\n" + std::to_string(g_unmatched.load()) + " files there match no game file and are not used (see the log).";
            return text;
        }});
}
