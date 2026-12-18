<p align="center">
  <img src="docs/banner.svg" alt="Ouroboros: a snake biting its own tail" width="100%">
</p>

# Ouroboros

A [VISE](https://github.com/letilav0/VISE) plugin for GTA VI story mode. When one lead dies, you carry on as the other instead of getting the Wasted screen. It also lets you use weapons everywhere, missions included.

**[Download Alpha build 1](../../raw/main/download/vise-ouroboros.asi)** · [Report a problem](../../issues)

> [!WARNING]
> This is **Alpha build 1**. It has been tested against a simulated game, not in GTA VI itself. Back up your saves first, and expect some missions to fail or break if you kill characters they depend on.

## What it does

### Death

| What happens | With Ouroboros |
| --- | --- |
| You are killed and your partner is alive | You become your partner straight away. The lead you were playing dies where they fell, with a short slow-motion camera. |
| Your partner is killed | They go down, bleed out and leave a body you can pick up. You keep playing, and can't switch to them. |
| Both leads are down | You get a free camera. Press A / X (Jump) or Space for the game's normal Wasted screen and respawn. |

### Combat

- Draw, aim and fire anywhere, including no-weapon areas, calm zones and missions.
- Hurt and kill story characters, mission allies and the other lead.
- These switches never apply to the character you are playing.

Every feature has its own switch. There is no karma or morality system.

## Requirements

- GTA VI build **1.0.2.1**. The mod checks the game's code before each hook and skips any that don't match, so on other builds some or all of it won't work.
- [VISE](https://github.com/letilav0/VISE/releases) **0.6.0 or newer**, with its menu (`vise-menu.asi`) if you want to change settings in game.

VISE is for offline single-player only, and so is this mod.

## Install

1. Download [`vise-ouroboros.asi`](../../raw/main/download/vise-ouroboros.asi).
2. Put it in VISE's `plugins` folder.
3. If you used `vise-classic-combat.asi`, delete it. Ouroboros is the same mod renamed, and stays off while the old file is there. Your old settings are copied over.
4. Start the game and open **VISE menu > Extensions & Custom Menus > Ouroboros**. The **Status** line should say `running`.

To uninstall, delete `vise-ouroboros.asi` and `vise-ouroboros.ini` from `plugins`.

## Settings

Changes apply within a second. They are saved in `plugins\vise-ouroboros.ini`, which you can also edit by hand (`1` = on, `0` = off).

### Death / Wasted screen

| Switch | Default | ini key | What it does |
| --- | :---: | --- | --- |
| Disable Wasted screen / respawn | On | `no_wasted` | Main switch for this section. Off restores the game's normal death. |
| When you die: switch to partner | On | `death_switch` | Makes you your partner when you are killed and they are alive. |
| Slow-motion death camera | On | `death_slowmo` | Shows the lead who was killed, then returns to you. |
| Both down: free camera, A / X for Wasted | On | `death_freecam` | Free camera when there is nobody to switch to. Sprint flies faster. |
| Record a death trace (for fixing) | On | `death_trace` | Logs 12 seconds of game-script calls when a lead dies, for bug reports. |

### Combat

| Switch | Default | ini key | What it does |
| --- | :---: | --- | --- |
| Free combat (weapons everywhere) | On | `free_combat` | Main switch for this section. |
| Weapons at all times | On | `weapons_always` | Keeps the weapon wheel and firing available in scripted scenes too. Turn it off if a scene breaks. |
| Keep no-weapon zones | Off | `keep_area_locks` | Respects the game's area weapon locks while leaving the rest free. |
| Kill important / story NPCs | On | `kill_story` | Includes companions and characters made invincible for a mission. |
| Partner friendly fire | On | `kill_partner` | Jason when you play Lucia, and the reverse. |
| Kill mission allies | On | `kill_allies` | Allies fighting on your side in a mission. |

## Troubleshooting

| Problem | What to do |
| --- | --- |
| Status says `off: delete the old vise-classic-combat.asi` | Delete that file from `plugins` and restart the game. |
| Status says `off: needs VISE 0.6.0 or newer` | Update VISE. |
| There is no Ouroboros menu | Check that `vise-menu.asi` is installed. You can still use the ini file. |
| Some features don't work | Look in `vise.log` for the lines below. Lower numbers mean some hooks were skipped, usually because of a different game build or a conflicting mod. |

Alpha build 1 identifies itself as `2.4.0` in `vise.log`. A full install logs these counts:

```text
no-wasted script hooks placed: 12/12
hooks placed: 52/52, call sites redirected: 11/11
```

When you [report a problem](../../issues), include your game build, VISE version and `vise.log`. If it involves dying or the Wasted screen, add `plugins\ouroboros-death-trace.log` as well.

## Build from source

You need MinGW-w64 with C++20 support. On Debian or Ubuntu:

```sh
sudo apt install mingw-w64
cd source
sh build.sh
```

This creates `source/vise-ouroboros.asi`. The VISE SDK headers are included.

<details>
<summary>Build the tests</summary>

Run these from the repository root after building the mod, then run both programs on Windows:

```sh
x86_64-w64-mingw32-gcc -w -Isource tests/test_ou.c source/death.o -static -lstdc++ -o test_ou.exe
x86_64-w64-mingw32-g++ -std=c++20 -Isource/vise-sdk tests/test_death.cpp source/death.cpp -static -o test_death.exe
```

</details>

| Path | Contents |
| --- | --- |
| `download/` | The ready-to-install plugin |
| `source/vise-ouroboros.c` | Combat hooks, settings, menu and the script answers that hold off Wasted |
| `source/death.cpp` | Partner switch, death camera and free camera |
| `source/gen_tables.py` | Generates the hook tables from the Classic Mode source |
| `source/vise-sdk/` | VISE 0.6.0 SDK headers |
| `tests/` | Tests against a stand-in VISE and a simulated game |

## Credits and thanks

Special thanks to **Hyphen** for making [BBC Mods](https://github.com/fxceless/bbc-mods), the inspiration and foundation for this mod.

Ouroboros exists because other people shared their work. Kudos to:

| Who | What Ouroboros owes it |
| --- | --- |
| **Hyphen**, for making [BBC Mods](https://github.com/fxceless/bbc-mods) | The combat part is a port of Classic Mode v0.2.3 from BBC Mods 0.7.29, and the combat hook tables are generated from its source. GPL-3.0-or-later. |
| [VISE](https://github.com/letilav0/VISE) by letilav0 | The plugin host, hook engine, menu and SDK that Ouroboros runs on. MIT. |
| [vi-natives](https://rage.tools/#/gta6/natives) by ragetools | Upstream source for the game function list in the VISE SDK. |
| reditec (SparkIV / OpenRage) | Also credited by the VISE SDK as a source for that list. |

If you reuse this mod, please keep these credits.

## License

Ouroboros is licensed under [GPL-3.0-or-later](LICENSE), like the Classic Mode code it is based on. The VISE SDK headers are under the [MIT License](source/vise-sdk/LICENSE).

This is an unofficial fan project, not affiliated with or endorsed by Rockstar Games or Take-Two Interactive.
