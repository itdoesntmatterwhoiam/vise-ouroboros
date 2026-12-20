<p align="center">
  <img src="docs/banner.svg" alt="Ouroboros: a snake biting its own tail" width="100%">
</p>

# Ouroboros

**Kill anyone. Life goes on.**

Ouroboros removes the gun restrictions from GTA VI story mode. Draw, aim and fire anywhere, at anyone, missions included. It is a plugin for [VISE](https://github.com/letilav0/VISE).

**[Download the latest version](../../releases/latest/download/vise-ouroboros.asi)** · [All releases](../../releases) · [Report a problem](../../issues)

> [!WARNING]
> This is **Alpha build 1**, and it is not complete. Some restrictions may still get in your way. It has been tested in the real game with the latest version of VISE (as of 18 December 2026). Back up your saves first, and expect some missions to fail or break if you kill characters they depend on.

## What it does

- **Shoot anywhere.** No-weapon areas, calm zones and mission firing blocks are lifted.
- **Kill anyone.** Story characters, companions, mission allies and the other lead can all be hurt and killed.
- **Keep your weapons.** The weapon wheel and firing stay available in missions and scripted scenes.

Each of these has its own switch. They never apply to the character you are playing, and there is no karma or morality system.

### Optional: death and partner switching (work in progress)

This part is a proof of concept. It replaces the Wasted screen with a switch to your partner, and it is open to improvements. It is **off by default**. To try it, turn on **Disable Wasted screen / respawn** in the menu, then the switches under it that you want.

| What happens | What it tries to do |
| --- | --- |
| You are killed and your partner is alive | You become your partner straight away. The lead you were playing dies where they fell, with a short slow-motion camera. |
| Your partner is killed | They go down, bleed out and leave a body you can pick up. You keep playing, and can't switch to them. |
| Both leads are down | You get a free camera. Press A / X (Jump) or Space for the game's normal Wasted screen and respawn. |

## Requirements

- GTA VI build **1.0.2.1**. The mod checks the game's code before each hook and skips any that don't match, so on other builds some or all of it won't work.
- [VISE](https://github.com/letilav0/VISE/releases) **0.6.0 or newer**, with its menu (`vise-menu.asi`) if you want to change settings in game.

VISE is for offline single-player only, and so is this mod.

## Install

1. Download [`vise-ouroboros.asi`](../../releases/latest/download/vise-ouroboros.asi).
2. Put it in VISE's `plugins` folder. You can add [`vise-ouroboros.ini`](../../releases/latest/download/vise-ouroboros.ini) next to it, or let the mod create its own with the same settings.
3. If you used `vise-classic-combat.asi`, delete it. Ouroboros is the same mod renamed, and stays off while the old file is there. Your old settings are copied over, unless you add the new ini file.
   If you already have a `vise-ouroboros.ini`, replace it to get the new defaults.
4. Start the game.

### Check that it works

Save first, then try either of these with the default settings:

- **Shoot your partner.** If you can kill them, the mod is working.
- **Go to 919 (NINE1NINE), the club in Downtown Vice City, and pull out your gun.** If you can draw it inside, the mod is working.

If neither works, see [Troubleshooting](#troubleshooting).

To uninstall, delete `vise-ouroboros.asi`, `vise-ouroboros.ini` and `ouroboros-death-trace.log` from `plugins`.

## Antivirus warning

The previous copy of Alpha build 1 was flagged by one scanner out of 67: Symantec, with the label `ML.Attribute.HighConfidence`. That label is a machine-learning guess, not a match to a known virus. Microsoft, BitDefender, Kaspersky, ESET, Avast, AVG and the rest found nothing when it was scanned on 18 December 2026. [See the VirusTotal report](https://www.virustotal.com/gui/file/5154263f913de0b97f57d124c69fbb94f5598345d012059967a2bc975f85ac24).

The current file has the same code with different default settings. It has not been scanned yet, and may be flagged the same way.

**The likely cause** is how the mod works. It rewrites parts of the game's code in memory while the game runs, briefly pauses the game's threads to do that safely, and is built without debug names. Malware can do the same things.

**What the mod does on your PC:**

- It only works inside the game.
- It has no network code.
- It writes two files, both in VISE's `plugins` folder: its settings (`vise-ouroboros.ini`) and, only if you turn it on, the death trace log (`ouroboros-death-trace.log`). On first run it also reads your old `vise-classic-combat.ini`, if you have one. Its messages go to VISE's own `vise.log`.
- The full source is [in this repository](source), so you can check it or build it yourself.

The detection is being looked into, and a rebuild to fix it is planned.

**If your antivirus blocks it** and you are happy to trust it, add an exclusion for `vise-ouroboros.asi`, or for the `plugins` folder if your antivirus keeps removing it. A folder exclusion also covers every other plugin in there. Please report the false positive too: Symantec users at [symsubmit.symantec.com](https://symsubmit.symantec.com), Norton users at [submit.norton.com](https://submit.norton.com).

## Settings

Changes apply within a second. They are saved in `plugins\vise-ouroboros.ini`, which you can also edit by hand (`1` = on, `0` = off).

### Combat

| Switch | Default | ini key | What it does |
| --- | :---: | --- | --- |
| Free combat (weapons everywhere) | On | `free_combat` | Main switch for this section. |
| Weapons at all times | On | `weapons_always` | Keeps the weapon wheel and firing available in scripted scenes too. Turn it off if a scene breaks. |
| Keep no-weapon zones | Off | `keep_area_locks` | Respects the game's area weapon locks while leaving the rest free. |
| Kill important / story NPCs | On | `kill_story` | Includes companions and characters made invincible for a mission. |
| Partner friendly fire | On | `kill_partner` | Jason when you play Lucia, and the reverse. |
| Kill mission allies | On | `kill_allies` | Allies fighting on your side in a mission. |

### Death / Wasted screen (optional, work in progress)

| Switch | Default | ini key | What it does |
| --- | :---: | --- | --- |
| Disable Wasted screen / respawn | Off | `no_wasted` | Main switch for this section. The others do nothing without it. Off keeps the game's normal death. |
| When you die: switch to partner | Off | `death_switch` | Makes you your partner when you are killed and they are alive. |
| Slow-motion death camera | Off | `death_slowmo` | Shows the lead who was killed, then returns to you. |
| Both down: free camera, A / X for Wasted | Off | `death_freecam` | Free camera when there is nobody to switch to. Sprint flies faster. |
| Record a death trace (for fixing) | Off | `death_trace` | Logs 12 seconds of game-script calls when a lead dies, for bug reports. |

## Troubleshooting

| Problem | What to do |
| --- | --- |
| You can't kill your partner or draw a gun in 919 | Open **VISE menu > Extensions & Custom Menus > Ouroboros** and read the **Status** line. If it says `running`, check that **Free combat** and **Partner friendly fire** are on and **Keep no-weapon zones** is off. |
| Status says `off: delete the old vise-classic-combat.asi` | Delete that file from `plugins` and restart the game. |
| Status says `off: needs VISE 0.6.0 or newer` | Update VISE. |
| Your antivirus removes or blocks the file | See [Antivirus warning](#antivirus-warning). |
| There is no Ouroboros menu | Check that `vise-menu.asi` is installed. You can still use the ini file. |
| Some features don't work | Look in `vise.log` for the lines below. Lower numbers mean some hooks were skipped, usually because of a different game build or a conflicting mod. |

Alpha build 1 identifies itself as `2.4.0` in `vise.log`. A full install logs these counts:

```text
no-wasted script hooks placed: 12/12
hooks placed: 52/52, call sites redirected: 11/11
```

When you [report a problem](../../issues), include your game build, VISE version and `vise.log`. If it involves dying or the Wasted screen, turn on **Record a death trace**, make it happen again, and add `plugins\ouroboros-death-trace.log` as well.

## Help improve it

Ideas, bug reports and pull requests are welcome, especially for:

- places, missions or characters where you still can't draw, fire or kill
- the death and partner switching

Open an [issue](../../issues) or a [pull request](../../pulls).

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
| `download/` | The ready-to-install plugin and its settings file |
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
