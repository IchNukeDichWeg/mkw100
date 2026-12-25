#pragma once

#include <cstdint>

struct CpuContext;

// mkw100: while the camera films another racer (tv_camera.h), the race display is that racer's: place, item, lap, time, speed and the
// "you" marker on the map. Only what is shown changes: the race goes on reading the player's own racer.
namespace RaceDisplay {

// Before the position counter's update: another racer's place is there at once, without the change of place (and its sound).
void PlaceCounter(CpuContext* ctx, uint32_t control, uint32_t ownRacer);

// While a map marker is placed: the racer shown looks like the local player on the map, and the player's own like the others.
class MapMarker {
public:
    MapMarker(CpuContext* ctx, uint32_t marker, uint32_t racer);
    ~MapMarker();
    MapMarker(const MapMarker&) = delete;
    MapMarker& operator=(const MapMarker&) = delete;
private:
    uint32_t m_type = 0, m_was = 0;
};

// While a part of the display is updated: the warnings of a shell on its way to the player are not for the racer shown.
class ItemWarning {
public:
    explicit ItemWarning(uint32_t control);
    ~ItemWarning();
    ItemWarning(const ItemWarning&) = delete;
    ItemWarning& operator=(const ItemWarning&) = delete;
private:
    uint32_t m_control = 0, m_paused = 0;
    uint8_t m_was = 0;
};

} // namespace RaceDisplay
