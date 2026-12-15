# Route Arrows

A [Kerosene](https://github.com/ACDevkit/Kerosene) add-on for GTA VI that lays the game's own race arrows on the road
along your GPS route, so you can follow the route without watching the minimap.

Version 0.7.6. It works with **one game build only** (Xbox Series title build 1794606036). On any other build it
does not start, and says why in its log.

## What it does

- Lays arrows along the route ahead of you, 3 to 10 m apart and up to 500 m ahead. The game has about 70 arrows to
  give, so 5 m apart they reach 335 m, and 500 m takes 8 m apart or more.
- The arrows lie on the road and follow its slope. They can also lean back towards you, tip up, by up to 80 degrees.
- They pulse in a wave that runs away from you. The wave can keep the same pace against you however fast you drive,
  run at one speed along the road, or be off.
- Ten colours, all taken from the game's own colour table, so they follow its colour-blind settings.
- When you change lanes, the first few arrows can start in front of you and lead you back onto the route.
- Dimmer arrows show where a later part of the route passes close by, such as the other side of a divided road.
- The arrows show only while you are in a vehicle, and fade out when you have stood still for 10 seconds. Both can be
  switched off.

## Settings

All settings are rows under **Addons > Route Arrows** in Kerosene's menu, and Kerosene keeps them between sessions.

| Row | Choices | Default |
|---|---|---|
| Show Arrows | on, off | on |
| Colour | Route, White, Yellow, Orange, Red, Pink, Purple, Blue, Green, Race pink | Route (the minimap route's colour) |
| Size | 1 to 5 | 2 (about 1.4 m wide) |
| Tilt | 0 to 80 degrees | 0 (flat on the road) |
| Pulse | Off, Matches Your Speed, Constant | Matches Your Speed |
| Distance | 50 to 500 m | 200 m |
| Spacing | 3 to 10 m | 5 m |
| Lane Changes | Nudge Me Over, Follow The Route, Calm | Nudge Me Over |
| Nearby Route Hints | on, off | on |
| Only In A Vehicle | on, off | on |
| Fade When Stopped | on, off | on |

**Lane Changes.** Nudge Me Over: the first few arrows start in front of you and lead you onto the route, and the rest
move when the game's route does. Follow The Route: they move when the game's route moves. Calm: they wait until the
route has stayed in its new lane for two seconds, then glide over.

## Status

Driven in the game and working: the arrows along a waypoint's route, following the road's slope, the tilt, the lane
change nudge, and a reach of 335 m.

Not yet driven: the Pulse row's Matches Your Speed (new in 0.7.6). Not yet tried: a mission's own route. The arrows
follow the game's first route slot, and it is not known yet whether a mission's route lies there.

Beyond about 200 m the game often has no road loaded yet. Arrows placed there lie at the route's height and are set
down on the road when it loads.

## Install

There is no built file to download yet, so you have to build it (below).

You need Kerosene installed and working. Copy `RouteArrows.asi` into the folder that holds `Kerosene.asi`, then
restart the game or press **Insert**. Kerosene's own guide covers where that folder is for each loader:
[Using addons](https://github.com/ACDevkit/Kerosene/blob/main/docs/ADDONS.md).

It is built and tested against Kerosene 0.12.1-alpha. An older Kerosene may show it as rejected.

## What it touches

- It reads the GPS route from the game's memory, and asks the game for the ground's height and slope under each arrow.
- It creates, moves and removes arrows through the game's own icon functions, and moves an arrow by writing its
  position into the icon the game made for it. Those functions and the route sit at fixed addresses, which is why it
  works with one build only. Before it starts it checks the game's build number, and before it calls the game's icon
  functions it checks that the bytes it expects are at their addresses.
- It changes the colours of a spare arrow type that the game does not use, and puts them back when it is switched off.
- It writes a log, `RouteArrows.log`, in `Kerosene/addons/io.github.spysyweeb.route-arrows/` under the mods folder.

## Build

The build is a cross-build on Linux: `./build.sh` first runs the tests of the add-on's logic natively
(`test_core.cpp`, about 15 million checks), then builds `build/RouteArrows.asi` with clang-cl and lld-link.

It needs LLVM, a checkout of [Kerosene](https://github.com/ACDevkit/Kerosene) for the add-on header and the ViceHook
SDK, and an MSVC sysroot in the layout clang-cl's `-winsysroot` takes. The top of `build.sh` says how to tell it where
they are.

A Windows build with Visual Studio, in the way of Kerosene's own example add-ons, should also work but has not been
tried.

| File | What it holds |
|---|---|
| `route_probe.cpp` | The add-on: the menu rows, the game calls, the tick |
| `probe_core.h` | The logic, free of game calls: the line ahead, placing, sliding and fading arrows, the nudge, the wave |
| `icons.inc` | The game's icon system as the add-on uses it |
| `test_core.cpp` | Tests of `probe_core.h` |

## Credits

- [Kerosene](https://github.com/ACDevkit/Kerosene) and its add-on API, and the ViceHook SDK that ships with it.
- [gta6-gps-hud](https://github.com/garuspl/gta6-gps-hud), a standalone plugin with the same aim. The tilt and taking
  the road's slope from the ground call were its ideas. No code was taken from it.

## Licence

MIT. See [LICENSE](LICENSE).
