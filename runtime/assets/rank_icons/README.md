# Position icons 13th and up

`rank013.tpl` … `rank255.tpl` are the race HUD's position counter past 12th
(`runtime/src/hle/rank_icons.cpp`). Places past them (256th and up, branch racers-1024) are
drawn at run time from `rank_glyphs.bin`, the ten digits and four suffixes as 4× ink masks, by
`runtime/src/hle/rank_compose.cpp`, with the same steps as `generate.py`: 1.5 MB instead of a
47 KB picture per place. The build copies this folder next to the executable as `rank_icons/`;
without it the HUD falls back to the overlay's vector digits.

They have the size and format of the game's own 1st–12th (`Race_E.szs`,
`tt_position_no_st_64x64_NN.tpl`): 180×128, RGB5A3, one image. The digits fill the height as the
stock ones do; three- and four-digit places are narrowed rather than shortened. 13th–24th are
green, from 25th on blue. The script reproduces the 13th–255th files byte for byte (checked
2026-12-21); composed places differ from what it would render by about two levels a pixel.

`generate.py` renders them (Python 3 with Pillow; font: DejaVu Sans Condensed Bold Oblique from
`dejavu-fonts-ttf-2.37.zip`, not included, placed next to the script):

```
python generate.py --out Out180     # then copy Out180/TPL/*.tpl here
python generate.py --glyphs rank_glyphs.bin
```

History: until 2026-11-15 these were 64×64 RGBA8 (13th–24th by hammerbro101, "Wii - Mario Kart
Wii - Positions (24 Players)", 25th–255th from the MKW100 Rank128 pack). The HUD stretched them
into the stock 180×128 pane, which made them look short and soft next to 1st–12th.

**1st–12th** are the game's own textures and are not included.
