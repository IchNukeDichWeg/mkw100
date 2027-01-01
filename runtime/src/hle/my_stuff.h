// mkw100: the My Stuff folder: replacement files the player drops next to the game (my_stuff.cpp).
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace MyStuff {

// The My Stuff folder when the setting is on and the folder exists, else nullopt. dvd.cpp applies
// it at DVDInit after every mod overlay, so its files win over the mod's and the disc's.
std::optional<std::filesystem::path> ActiveFolder();

// Over the files that can change how a race goes (courses, karts, items; not sounds, videos and menus): the same number for the same
// files in place of the same files of the game on every computer, wherever in the folder they are; 0 for none. Online, both games
// need the same.
uint64_t RaceFilesHash();

// "My Stuff folder" in the F10 menu (settings_menu.h).
void BindSettings();

// dvd.cpp reports what it replaced: how many files, for the settings page, and those the game can load, for RaceFilesHash (by disc
// path in small letters).
void SetReplaced(unsigned replaced, unsigned unmatched, std::map<std::string, std::filesystem::path> files);
// dvd.cpp: reports it now, before the disc is set up. A room from the command line opens that early.
void ListReplaced();

} // namespace MyStuff
