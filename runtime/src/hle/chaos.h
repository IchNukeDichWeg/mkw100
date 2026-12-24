#pragma once

#include <array>
#include <cstdint>
#include <string_view>

struct CpuContext;

// mkw100 chaos options: speed, gravity, size and weight of the karts, items and more, for offline races. Everything is at its
// normal value by default, and then nothing here touches the game. The ranges are wide on purpose: what is far out may well
// break a race (docs/mkw100/race-studio.md). F10 "Chaos", Config.toml [chaos], and --chaos=<name>:<value>,... for one run.
namespace Chaos {

enum Option : uint32_t {
    kCc, kGravity, kSize, kMySize, kSizeMix, kSizeWave, kWeight, kHandling, kAcceleration, kGrip, kOffRoad, kItem, kEveryone,
    kEveryoneAgain, kRandomHits, kGo, kRain, kOptions
};
struct Entry {
    const char* key;     // in Config.toml and --chaos
    int low, high, normal;
    const char* label;
    const char* help;
};
extern const std::array<Entry, kOptions> kEntries;

void DrawSettings();                       // F10
bool ParseArgument(std::string_view arg);  // --chaos=

// Game thread.
void OnInitRace(uint32_t racedata);        // a race is set up: takes the settings for it (cc200.cpp)
int Cc();                                  // the engine class of this race, 0 for the game's own
float SpeedFactor(int cc);                 // against 150cc
float Gravity();                           // 1.0 normal
void Stats(uint32_t stats);                // a kart's stats, just made
uint32_t ItemFor(uint32_t item);           // the item a box gives
int OnlyItem();  // the one item of every box, -1 without that option
bool AlwaysAccelerate();
void RacerFrame(CpuContext* ctx, uint32_t itemPlayer);  // each racer's items, once a frame (item_cycler.cpp)

} // namespace Chaos
