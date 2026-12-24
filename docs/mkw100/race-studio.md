# Starting a race straight away, race controls and chaos options

For offline races: pick everything in one window (or one command), then steer the race with keys or a small panel, and change how the
game plays. Everything here is off unless you ask for it.

## The start window

`Start-Race.cmd` in the MKW100 folder opens it: track, character, vehicle, racers (up to 10240), laps, your place on the grid, who drives (you
or the computer), the other racers, recording, and the chaos options below. "Copy as command" gives the same race as one line:

```
Start-Race.cmd -Track "Rainbow Road" -Character "Dry Bowser" -Vehicle "Piranha Prowler" -Racers 1024 -Driver computer -Record
Start-Race.cmd -Racers 1024 -Chaos "size:50,cc:400"
Start-Race.cmd -List
```

Names may be shortened as long as one entry fits. `-List` shows every track, character, vehicle and chaos option. `-Start` is a place, `first`
or `last`; `-Rivals` is `varied` or `standard`; `-ShowCommand` prints the game's own options instead of starting it; `-Game` names another
`WiiCompiled.exe` than `play\WiiCompiled.exe`. The window remembers its last choices (`UserData\race-studio.json`), the game's settings stay as they are.

What it passes to the game: `--race-studio` (a race to play or watch, not a test: it goes on to the results and the menus), `--race=<track>`,
`--race-players=`, `--race-laps=`, `--race-roster=`, `--race-player=0:<character>:<vehicle>`, `--race-start=<place>`, `--race-cpu` (the
game's own computer driver drives your racer; the camera and the display stay yours), `--race-record` (records this run without turning the setting on) and `--chaos=<name>:<number>,...`.

## Race controls (F9)

In an offline race, while the panel is open or after a start from the window:

| Key | What it does |
|---|---|
| 1 to 9 | gives you a star, mega, Bullet Bill, Bob-omb, golden mushroom, Spiny Shell, lightning, triple red shells, POW block |
| 0 | keeps an item going: off, star, mega, Bullet Bill, the three in turn, star with Bob-ombs |
| B (hold) | looks back |
| N | looks back now and then: 2.5 seconds of every 12 |
| C | a simple driver drives for you, or stops (in a race you started as the driver; it is no match for the game's own) |

The panel has the other items too, "Use it at once" (off: the item waits in your slot), and "Karts bump into each other". They use the game's own item
code: a Bullet Bill waits until you drive, nothing is given while you fall. A race with this help is not a clean result.

## Chaos options (F10, Chaos)

They count from the next race on, for everybody in it, in Grand Prix, VS and battle; never online and not in time trials. Config.toml keeps them
in `[chaos]`. With everything at its normal value the game is not touched: the test races give the same results to the bit.

| Name | Range | Normal | What it does |
|---|---|---|---|
| `cc` | 0 to 9999 | 0 | engine class. 0: the race's own. 200 is 1.5 times 150cc, then it grows with the square root: 1000 is 3.4 times, 9999 is 10.6 times. Below 150 it takes the game's own 50cc or 100cc for the computer drivers |
| `size` | 5 to 1000 % | 100 | size of the karts, on screen and for hits. Speed stays. 50 is about as small as after lightning |
| `my_size` | 0 to 1000 % | 0 | your own; 0 is like the others. The camera moves away from a giant and closer to a small kart |
| `size_mix` | 0, 1 | 0 | every kart another size, from half to twice |
| `size_wave` | 0 to 60 s | 0 | karts grow and shrink, half to twice |
| `gravity` | 5 to 1000 % | 100 | |
| `weight` | 1 to 1000 % | 100 | how hard karts push each other |
| `handling` | 10 to 500 % | 100 | |
| `acceleration` | 5 to 1000 % | 100 | |
| `grip` | 5 to 200 % | 100 | turning on every kind of road; low is like ice |
| `off_road` | 0, 1 | 1 | 0: grass and sand do not slow you down |
| `item` | -2 to 18 | -1 | what item boxes give: -2 completely random, -1 as usual, else one item only, with enough of it for everybody (up to 255 at once) |
| `everyone` | 0 to 3 | 0 | everybody starts with a star, a mega or a Bullet Bill |
| `everyone_again` | 0 to 120 s | 0 | and again after so many seconds |
| `item_rain` | 0 to 60 a second | 0 | items fall round you |
| `random_hits` | 0, 1 | 0 | every hit does something else |
| `go` | 0, 1 | 0 | you never stop accelerating |

The ranges are wide on purpose. Extreme values and mixes can break a race: karts go through walls at a few times the normal speed, giant karts do not
fit on a small track. Each option was tried on its own in a short race, and six mixes of three to eight options for 1200 frames (build x33). They found one fault: from 200cc on,
`gravity` scaled an entry of the race's racer table instead of an airborne kart's gravity (a guest call in `cc200.cpp` overwrites r4), which ended the race before GO.

**Where the ideas are from.** Mario Kart Wii modders did most of this first; their work is described on the Custom Mario Kart Wiiki (mkwiiki.org),
among others 200cc in Pulsar and the 400cc and 999,999cc modes, Item Rain, No Friction, and Melg's Randomized Item & Object Collision. The code here is our own.

**How.** `runtime/src/hle/chaos.cpp`, with the hooks of `cc200.cpp`. Speed: the kart stats after `Kart::ComputeStats` and the game's speed
globals. Gravity: the value the game sets each frame before `Kart::Status::UpdateFromInput`, and the wheels'. Size: `+0x160` of the kart's movement
while `Kart::Movement::UpdateScale` (0x8058160C) runs, which makes both the drawn scale and the hit size from it. Items: the result of the item box's decision; the limit of
a single chosen item goes up (`item_limits.cpp`), or most boxes would give a mushroom. Camera: `EGG::LookAtCamera::DoUpdateMatrix` (0x80214770). Hits: the kind passed to `Kart::Damage::SetDamage`.

`MKW100_TEST_STUDIO=<race frame>:<command>,...` works the panel in tests (commands in `race_studio.cpp`). `MKW100_TEST_SHOW=panel` or `=chaos` starts with the
panel or the Chaos page open, for pictures of them.
