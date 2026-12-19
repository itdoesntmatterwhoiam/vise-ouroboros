vise-ouroboros.asi Alpha build 1 (was vise-classic-combat)  -  weapons & combat everywhere, with switches in the VISE menu
==========================================================================================
KILL ANYONE. DON'T GO DOWN WITHOUT A FIGHT.
Removes the gun restrictions from story mode. Alpha: not complete yet.
The death / partner switching part is optional, a work-in-progress proof of concept, and open to improvements.
It is off by default; turn on "Disable Wasted screen / respawn", then the switches under it, to try it.
No moral / karma system (that stays in vise-classic-mode).

INSTALL  delete vise-classic-combat.asi from VISE's plugins folder and put vise-ouroboros.asi there.
         Your settings carry over from vise-classic-combat.ini. If the old file is still there, Ouroboros
         stays off and says so (same mod, never hooked twice). Needs VISE 0.6.0+.

VISE menu > Extensions & Custom Menus > Ouroboros   (saved in plugins\vise-ouroboros.ini)
  The "Status" line at the top must say "running". If it says "off: delete the old vise-classic-combat.asi",
  the old mod is the one running (it has no death options): delete it.
  -- Death / Wasted screen --   (first section on the page)
  Disable Wasted screen / respawn    off  No red screen, no Wasted, no respawn when one lead dies. The one who
                                          dies really dies: down, bleed-out, a body you can pick up. You carry on
                                          as the other one and can't switch to the body.
                                          Off = the game's normal death and Wasted.
  When you die: switch to partner    off  you are killed while the other lead is alive: you become them at once,
                                          and the one you were playing dies where they fell
  Slow-motion death camera           off  a short slow-motion camera on the one who died, then back to you
  Both down: free camera, A / X      off  nobody left: free camera (move / look sticks, sprint = faster) with a
                                          "Press A / X (Jump)" hint; on the press the game's own Wasted screen,
                                          fade and respawn play as normal
  Record a death trace (for fixing)  off  when a lead dies, the game-script calls of the next 12 s are written to
                                          plugins\ouroboros-death-trace.log
  How it works: the character you play keeps the game's companion "can't die" state, so a lethal hit leaves them
  at the bottom of the health bar - that's when Ouroboros switches you. The Wasted / fail flow is run by the
  game's scripts; while you are alive they are told the dead partner is alive (IS_ENTITY_DEAD and the other
  death checks), the "player is dead" state change is refused, and switching to a body is refused. vise.log
  says each time ("no-wasted: ...").
  -- Combat --
  Free combat (weapons everywhere)   ON   guns, aiming and firing everywhere, missions included: no-weapon
                                          areas, calm/safe zones, mission firing blocks, disabled combat
                                          controls and "friendly" aim gates are lifted
  Weapons at all times               ON   the weapon wheel and firing are never greyed out: missions, soft
                                          cutscenes and scripted scenes too (every block reason except being
                                          dead). vise.log lists each one it lifted ("weapons at all times:").
  Keep no-weapon zones               off  on = keep only the area/zone weapon locks
  Kill important / story NPCs        ON   story characters, companions, characters made invincible or
                                          death-locked for a mission
  Partner friendly fire              ON   the other lead (Jason when you play Lucia, and the reverse)
  Kill mission allies                ON   allies fighting on your side in a mission
  The kill switches need Free combat on. You are always protected. Changes apply within a second.

CHECK  Save first, then shoot your partner: if you can kill them, the mod is working.
       Or go to 919 (NINE1NINE, Downtown Vice City) and pull out your gun.
       If neither works, look in vise.log for: "vise-ouroboros 2.4.0" (the internal number of Alpha build 1), "no-wasted script hooks placed: 12/12" and "ouroboros: hooks placed: 52/52, call sites redirected: 11/11, ..."
       Death lines start with "ouroboros: death:" - send them if something goes wrong.

TESTED  stand-in VISE + game memory: 52/52 hooks, 12/12 script hooks, 11/11 call sites, 11 menu switches,
the script answers (dead partner reported alive to game scripts only, state-dead refused while you live, no
switch to a body, the truth again once you really die), and a simulated game for: shooting your partner dead
(a body, no switch), you killed with the partner alive (switch at once, the old one dies, slow-mo camera), both
dead (free cam, A / X, real Wasted, respawn), plugin reload. Also tested in the real game with the latest VISE (18 December 2026).
GPL-3.0-or-later, port of BBC Mods classic-mode (0.7.29) combat part. Source in source\.

CREDITS  Special thanks to Hyphen for making BBC Mods (github.com/fxceless/bbc-mods);
the combat part is ported from its Classic Mode.
VISE by letilav0 (github.com/letilav0/VISE): plugin host, hook engine, menu and SDK.
vi-natives by ragetools (rage.tools) and reditec (SparkIV / OpenRage): sources of the SDK native list.
