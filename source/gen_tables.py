#!/usr/bin/env python3
"""Generates fc_gen.h (hook RVAs, expected prologues, call sites) straight from BBC's classic-mode lib.rs,
so no address or byte is typed by hand.   Usage: gen_tables.py path/to/classic-mode/src/lib.rs > fc_gen.h"""
import re, sys
rs = open(sys.argv[1]).read()
def rconst(n): return int(re.search(r'const '+n+r': usize = (0x[0-9a-fA-F_]+);', rs).group(1).replace('_',''), 16)
def rarr(n):
    m = re.search(r'const '+n+r': \[u8; \d+\] = \[([^\]]*)\];', rs, re.S)
    return [int(x,16) for x in re.findall(r'0x[0-9a-fA-F]+', m.group(1))]
a = rs.index('pub fn install(base: usize)'); b = rs.index('// Part A: reputation') if '// Part A: reputation' in rs else a+60000
inst = rs[a:b]
items = re.findall(r'place\(\s*base,\s*"([^"]+)",\s*([A-Z0-9_]+),\s*&([A-Z0-9_]+),\s*([a-z_0-9]+) as \*const \(\) as usize,\s*&([A-Z_0-9]+)\s*,?\s*\)', inst)
skip = {"CanPedStealVehicle","SetVehicleDoorLockState","CanPedEnterVehicle","VehVolumeLockBit","IsDoorUnlockedForPed","IsPedLockedOutOfVehicle","GunFsmBlockedEnter"}
karma = {"Temp_ApplyEvent","Rel_ApplyEvent","Rel_ApplyEvent2","Rel_SetScore","Rel_Break","Rel_Lock","Temp_SaveLoad"}
rows=[]; ents={}
for name,rva,ent,hook,orig in items:
    if name in skip or name in karma: continue
    ents[ent]=rarr(ent); rows.append((name,rconst(rva),ent,hook,'orig_'+hook[5:]))
out=['/* GENERATED from BBC classic-mode lib.rs (bbc-mods 0.7.29) by gen_tables.py - do not edit */']
for e,bb in ents.items(): out.append('static const uint8_t %s[] = {%s};'%(e,','.join('0x%02x'%x for x in bb)))
hb = re.search(r'const HOLD_BACK_RVAS[^=]*=\s*\[(.*?)\n\];', rs, re.S).group(1)
hbs = re.findall(r'\((0x[0-9a-f_]+),\s*&\[([^\]]*)\],\s*"(\w+)"\)', hb)
for i,(rva,by,nm) in enumerate(hbs):
    out.append('static const uint8_t ENT_HOLD_BACK_%d[] = {%s};'%(i,','.join('0x%02x'%int(x,16) for x in re.findall(r'0x[0-9a-f]+',by))))
out.append('#define FC_HOOK_TABLE(X) \\')
for name,rva,ent,hook,orig in rows: out.append('  X("%s", 0x%08xu, %s, %s, %s) \\'%(name,rva,ent,hook,orig))
for i,(rva,by,nm) in enumerate(hbs): out.append('  X("%s", 0x%08xu, ENT_HOLD_BACK_%d, hook_hold_back_%d, orig_hold_back_%d) \\'%(nm,int(rva.replace('_',''),16),i,i,i))
out.append('  /* end */')
cs=[("GraderIsFriendly",rconst('GRADER_IS_FRIENDLY_CALLSITE_RVA'),rarr('GRADER_IS_FRIENDLY_CALLSITE_OLD'),'hook_grader_is_friendly_site'),
    ("FireAimAssistIsFriendly",rconst('FIRE_AIM_ASSIST_IS_FRIENDLY_CALLSITE_RVA'),rarr('FIRE_AIM_ASSIST_IS_FRIENDLY_CALLSITE_OLD'),'hook_fire_aim_assist_is_friendly_site')]
aim = re.search(r'const AIM_FRIENDLY_CALLSITES[^=]*=\s*&\[(.*?)\n\];', rs, re.S).group(1)
for i,(rva,by,nm) in enumerate(re.findall(r'\((0x[0-9a-f_]+),\s*\[([^\]]*)\],\s*"(\w+)"\)', aim)):
    cs.append((nm,int(rva.replace('_',''),16),[int(x,16) for x in re.findall(r'0x[0-9a-f]+',by)],'hook_aim_friendly_site_%d'%i))
out.append('#define FC_CALLSITE_TABLE(X) \\')
for nm,rva,old,h in cs: out.append('  X("%s", 0x%08xu, %s, %s) \\'%(nm,rva,','.join('0x%02x'%x for x in old),h))
out.append('  /* end */')
for h in ["INPUT_ID_OF_HASH_RVA","GET_WEAPON_USE_COMP_RVA","COMPANION_STATE_LOOKUP_RVA","COMPANION_SLOT_LOOKUP_RVA","COMPANION_ENTRY_TO_PED_RVA","IS_FRIENDLY_REL_RVA","IS_TARGETING_BLOCKED_WRAPPER_RVA","RESOLVE_ENTITY_HANDLE_RVA"]:
    out.append('#define %s 0x%08xu'%(h,rconst(h)))
out.append('#define VOLUMELOCK_CHECK_BIT_RVA 0x%08xu'%rconst('VOLUMELOCK_CHECK_BIT_RVA'))
print('\n'.join(out))
