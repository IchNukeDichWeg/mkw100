#pragma once

#include <cstdint>
#include <vector>

// rank_compose.cpp: position icons drawn at run time from digit glyphs (rank_icons/rank_glyphs.bin),
// for places that have no rankNNN.tpl file. Plain C++, no runtime dependencies.
namespace RankCompose {

// Reads the glyph file's bytes; false (and nothing loaded) when they are not a valid glyph file.
bool LoadGlyphs(const std::vector<uint8_t>& file);
bool Loaded();

// The icon for `place` as generate.py draws it: 180x128 RGBA (straight alpha, row-major), and the
// same as a one-image RGB5A3 TPL like the game's own. Empty when no glyphs are loaded. With `total`
// the place is drawn smaller, with "/<total>" under it.
std::vector<uint8_t> Rgba(uint32_t place, uint32_t total = 0);
std::vector<uint8_t> Tpl(uint32_t place, uint32_t total = 0);

} // namespace RankCompose
