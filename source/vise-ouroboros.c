/* ====================================================================================================
 * vise-ouroboros.asi 2.4 (was vise-classic-combat)  --  Free Combat + kill switches for VISE, switches in the VISE menu
 *
 * Port of bbc-mods 0.7.29 `mods/classic-mode` (v0.2.3) combat part, (c) its authors, GPL-3.0-or-later; this
 * port is GPL-3.0-or-later too. Game build 1.0.2.1. Uses VISE's own hook engine ("hooks", ABI 1.6).
 *   Free combat            weapons, aiming and firing allowed everywhere, missions included
 *   Keep no-weapon zones   optional: keep the area/zone weapon locks
 *   Kill important NPCs    story characters, companions, mission-invincible characters
 *   Partner friendly fire  the other lead (Jason / Lucia)
 *   Kill mission allies    allies on your side in a mission
 * VISE menu > Extensions & Custom Menus > Ouroboros; saved in plugins\vise-ouroboros.ini.
 * No moral / karma system here: that is vise-classic-mode.
 * ================================================================================================== */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "vise.h"

/* ---- state -------------------------------------------------------------------------------------- */
static const vise_host_api_v1 *g_host;
static uintptr_t g_base;
static volatile LONG g_free_combat = 1;
static volatile LONG g_lift_calm_zones = 1;
static volatile LONG g_weapons_always = 1;
static volatile LONG g_death_trace = 1, g_no_wasted = 1, g_death_switch = 1, g_death_slowmo = 1, g_death_freecam = 1;   /* "when you die" */
static volatile LONG g_kill_story_v = 1, g_kill_partner_v = 1, g_kill_allies_v = 1;

static DWORD g_tls_grade = TLS_OUT_OF_INDEXES;
static wchar_t g_ini[MAX_PATH];

#define g_kill_story     (g_kill_story_v != 0)
#define g_kill_partner   (g_kill_partner_v != 0)
#define g_kill_allies    (g_kill_allies_v != 0)
static inline int combat_on(void) { return g_free_combat != 0; }

/* ---- lock-free logging: detours run on game threads and must not call the host; the tick flushes -- */
#define RING 256
typedef struct { volatile LONG state; int level; char msg[216]; } ring_t;
static ring_t g_ring[RING];
static volatile LONG g_ring_w, g_log_count;
static volatile LONG64 g_seen[1024];

static void rlog(int level, const char *fmt, ...)
{
    LONG i = (InterlockedIncrement(&g_ring_w) - 1) & (RING - 1);
    ring_t *r = &g_ring[i];
    va_list ap;
    if (InterlockedCompareExchange(&r->state, 1, 0) != 0) return;   /* slot busy: drop */
    va_start(ap, fmt);
    _vsnprintf(r->msg, sizeof r->msg - 1, fmt, ap);
    va_end(ap);
    r->msg[sizeof r->msg - 1] = 0;
    r->level = level;
    InterlockedExchange(&r->state, 2);
}
static int seen_first(uint8_t tag, uint32_t key)
{
    LONG64 k = (((LONG64)tag << 32) | key) + 1;
    uint32_t i = (uint32_t)((((uint64_t)k) * 0x9E3779B97F4A7C15ull) >> 54) & 1023u;
    int n;
    for (n = 0; n < 32; n++, i = (i + 1) & 1023u) {
        LONG64 cur = g_seen[i];
        if (cur == k) return 0;
        if (cur == 0) {
            LONG64 old = InterlockedCompareExchange64(&g_seen[i], k, 0);
            if (old == 0) return 1;
            if (old == k) return 0;
        }
    }
    return 0;
}
static void log_once(uint8_t tag, uint32_t key, const char *fmt, ...)
{
    char buf[200];
    va_list ap;
    if (g_log_count >= 400 || !seen_first(tag, key)) return;
    InterlockedIncrement(&g_log_count);
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    buf[sizeof buf - 1] = 0;
    rlog(VISE_LOG_INFO, "%s", buf);
}
static void flush_ring(void)
{
    int i;
    for (i = 0; i < RING; i++) {
        ring_t *r = &g_ring[i];
        if (r->state == 2) {
            char line[240];
            vise_str_view_t v;
            int n = _snprintf(line, sizeof line - 1, "ouroboros: %s", r->msg);
            if (n < 0) n = (int)sizeof line - 1;
            v.data = line; v.len = (size_t)n;
            if (g_host && g_host->log) g_host->log(g_host->ctx, (vise_log_level_t)r->level, v);
            InterlockedExchange(&r->state, 0);
        }
    }
}
/* host log from non-detour code (init / tick / shutdown) */
static void hlog(int level, const char *fmt, ...)
{
    char buf[240]; char line[256];
    va_list ap; vise_str_view_t v; int n;
    va_start(ap, fmt); _vsnprintf(buf, sizeof buf - 1, fmt, ap); va_end(ap);
    buf[sizeof buf - 1] = 0;
    n = _snprintf(line, sizeof line - 1, "ouroboros: %s", buf);
    if (n < 0) n = (int)sizeof line - 1;
    v.data = line; v.len = (size_t)n;
    if (g_host && g_host->log) g_host->log(g_host->ctx, (vise_log_level_t)level, v);
}

/* ---- checked reads for the few global-pointer chases ------------------------------------------- */
static BOOL rdm(uintptr_t addr, void *out, SIZE_T n)
{
    SIZE_T got = 0;
    if (addr < 0x10000) return FALSE;
    return ReadProcessMemory(GetCurrentProcess(), (LPCVOID)addr, out, n, &got) && got == n;
}
static BOOL rd_up(uintptr_t a, uintptr_t *o) { return rdm(a, o, 8); }

/* ---- generated tables ---- */
/* GENERATED from BBC classic-mode lib.rs (bbc-mods 0.7.29) by gen_tables.py - do not edit */
static const uint8_t GET_WEAPON_BLOCK_REASON_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x28};
static const uint8_t DISABLE_PLAYER_FIRING_ENTRY[] = {0x53,0x48,0x83,0xec,0x20,0x89,0xd3};
static const uint8_t DISABLE_CONTROL_ACTION_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x30};
static const uint8_t DISABLE_RELATED_CONTROLS_ENTRY[] = {0x56,0x57,0x53,0x48,0x83,0xec,0x30,0x89,0xd6};
static const uint8_t CANNOT_FIRE_AT_PED_ENTRY[] = {0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x30};
static const uint8_t IS_ENTITY_IMMUNE_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x40};
static const uint8_t SET_ENTITY_INVINCIBLE_ENTRY[] = {0x56,0x53,0x48,0x83,0xec,0x48};
static const uint8_t SET_RESERVE_LOCKED_ENTRY[] = {0x56,0x57,0x53,0x48,0x83,0xec,0x50};
static const uint8_t CAN_BE_DAMAGED_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x38,0x48,0x89,0xce};
static const uint8_t VOLUMELOCK_CHECK_MASK_ENTRY[] = {0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0xb8,0x02,0x00,0x00};
static const uint8_t VOLUMELOCK_CHECK_BIT_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x58};
static const uint8_t CAN_EQUIP_WEAPON_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0xd8,0x00,0x00,0x00};
static const uint8_t VOLUMELOCK_ACCUMULATE_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xce};
static const uint8_t VOLUMELOCK_SPATIAL_ENTRY[] = {0x48,0x83,0xec,0x38,0xc5,0xf8,0x28,0x01,0x48,0x8d,0x4c,0x24,0x20};
static const uint8_t GET_WEAPON_BLOCK_INNER_ENTRY[] = {0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38};
static const uint8_t ZONE_COMBAT_BLOCK_ENTRY[] = {0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x80,0x00,0x00,0x00};
static const uint8_t CAN_FIRE_AT_TARGET_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xd6};
static const uint8_t CAN_ATTACK_TARGET_ENTRY[] = {0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x30,0x49,0x89,0xd6};
static const uint8_t DEFENSIVE_TEST_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x28};
static const uint8_t INPUT_DISABLE_ENTRY[] = {0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28};
static const uint8_t RETICLE_STATE_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x58,0x04,0x00,0x00};
static const uint8_t TARGETING_UPDATE_LOCKS_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x18,0x02,0x00,0x00};
static const uint8_t IS_TARGET_IN_NO_COMBAT_ZONE_ENTRY[] = {0x56,0x57,0x53,0x48,0x83,0xec,0x30};
static const uint8_t CAN_FIRE_AT_ENTITY_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x98,0x00,0x00,0x00};
static const uint8_t GET_WEAPON_USE_CODE_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x50};
static const uint8_t SHOULD_IGNORE_BULLET_HIT_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38};
static const uint8_t HEALTH_DATA_SET_INVINCIBLE_ENTRY[] = {0x38,0x91,0x89,0x00,0x00,0x00};
static const uint8_t HEALTH_SET_COMPANION_INVINCIBLE_ENTRY[] = {0x56,0x57,0x53,0x48,0x83,0xec,0x20};
static const uint8_t SET_COMPANION_INVINCIBLE_ENTRY[] = {0x56,0x57,0x53,0x48,0x83,0xec,0x20,0x89,0xd3};
static const uint8_t LOCK_ON_SCORE_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0xa8,0x00,0x00,0x00};
static const uint8_t LOCK_ON_IS_THREAT_ENTRY[] = {0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38};
static const uint8_t FIND_WEAPON_SAFETY_BLOCKED_TARGET_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x89,0xce};
static const uint8_t LOCK_ON_FRIENDLY_FILTER_ENTRY[] = {0x56,0x57,0x48,0x83,0xec,0x38};
static const uint8_t GUN_TASK_FRIENDLY_GATE_ENTRY[] = {0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x38};
static const uint8_t CAN_FIRE_FRIENDLY_GATE_ENTRY[] = {0x56,0x48,0x83,0xec,0x40,0xc5,0xf8,0x28,0x41,0x70};
static const uint8_t SET_COMPANION_PROOFS_ENTRY[] = {0x56,0x53,0x48,0x83,0xec,0x28,0x89,0xd3};
static const uint8_t CAN_BULLET_COLLIDE_ENTRY[] = {0x56,0x48,0x83,0xec,0x20,0x40,0xb6,0x01};
static const uint8_t BULLET_HIT_PREDICATE1_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x68};
static const uint8_t CAN_BULLET_DAMAGE_ENTITY_ENTRY[] = {0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28};
static const uint8_t CAN_ENTITY_TAKE_DAMAGE_ENTRY[] = {0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x38};
static const uint8_t WEAPON_DAMAGE_EVENT_APPLY_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x68,0x05,0x00,0x00};
static const uint8_t IS_TARGETING_BLOCKED_ENTRY[] = {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x20};
static const uint8_t CAN_FIRE_WEAPON_ENTRY[] = {0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0x60,0x01,0x00,0x00};
static const uint8_t CAN_FIRE_AT_VEHICLE_ENTRY[] = {0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x20,0x48,0x89,0xcf};
static const uint8_t APPLY_HEALTH_CONFIG_ENTRY[] = {0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x30,0x48,0x89,0xcf};
static const uint8_t SET_ENTITY_PROOF_BIT_ENTRY[] = {0x44,0x8b,0x51,0x10,0x41,0x0f,0xb6,0xc0,0x41,0xb9,0x01,0x00,0x00,0x00};
static const uint8_t ENT_HOLD_BACK_0[] = {0x53,0x48,0x83,0xec,0x20};
static const uint8_t ENT_HOLD_BACK_1[] = {0x56,0x57,0x53,0x48,0x83,0xec,0x20};
static const uint8_t ENT_HOLD_BACK_2[] = {0x56,0x57,0x53,0x48,0x83,0xec,0x20};
#define FC_HOOK_TABLE(X) \
  X("GetWeaponBlockReason", 0x00632380u, GET_WEAPON_BLOCK_REASON_ENTRY, hook_get_weapon_block_reason, orig_get_weapon_block_reason) \
  X("DISABLE_PLAYER_FIRING", 0x04512980u, DISABLE_PLAYER_FIRING_ENTRY, hook_disable_player_firing, orig_disable_player_firing) \
  X("DISABLE_CONTROL_ACTION", 0x04bed290u, DISABLE_CONTROL_ACTION_ENTRY, hook_disable_control_action, orig_disable_control_action) \
  X("DISABLE_RELATED_CONTROLS", 0x04bed5a0u, DISABLE_RELATED_CONTROLS_ENTRY, hook_disable_related_controls, orig_disable_related_controls) \
  X("CannotFireAtPed", 0x027fe400u, CANNOT_FIRE_AT_PED_ENTRY, hook_cannot_fire_at_ped, orig_cannot_fire_at_ped) \
  X("IsEntityImmuneToDamageEvent", 0x04626d50u, IS_ENTITY_IMMUNE_ENTRY, hook_is_entity_immune, orig_is_entity_immune) \
  X("SetEntityInvincible", 0x02b83ac0u, SET_ENTITY_INVINCIBLE_ENTRY, hook_set_entity_invincible, orig_set_entity_invincible) \
  X("Native_SetReserveLocked", 0x04be0ed0u, SET_RESERVE_LOCKED_ENTRY, hook_set_reserve_locked, orig_set_reserve_locked) \
  X("CanBeDamaged", 0x0195ac80u, CAN_BE_DAMAGED_ENTRY, hook_can_be_damaged, orig_can_be_damaged) \
  X("VolumeLock_CheckMaskAtPos", 0x005778d0u, VOLUMELOCK_CHECK_MASK_ENTRY, hook_volumelock_check_mask, orig_volumelock_check_mask) \
  X("VolumeLock_CheckBitAtPos", 0x04f68bd0u, VOLUMELOCK_CHECK_BIT_ENTRY, hook_volumelock_check_bit, orig_volumelock_check_bit) \
  X("CanEquipWeapon", 0x01466850u, CAN_EQUIP_WEAPON_ENTRY, hook_can_equip_weapon, orig_can_equip_weapon) \
  X("VolumeLock_AccumulateForPlayer", 0x040f3260u, VOLUMELOCK_ACCUMULATE_ENTRY, hook_volumelock_accumulate, orig_volumelock_accumulate) \
  X("VolumeLock_Spatial", 0x05289370u, VOLUMELOCK_SPATIAL_ENTRY, hook_volumelock_spatial, orig_volumelock_spatial) \
  X("GetWeaponBlockReasonInner", 0x0379e800u, GET_WEAPON_BLOCK_INNER_ENTRY, hook_get_weapon_block_inner, orig_get_weapon_block_inner) \
  X("ZoneCombatBlock", 0x008ec540u, ZONE_COMBAT_BLOCK_ENTRY, hook_zone_combat_block, orig_zone_combat_block) \
  X("CanFireWeaponAtTarget", 0x037b5720u, CAN_FIRE_AT_TARGET_ENTRY, hook_can_fire_at_target, orig_can_fire_at_target) \
  X("CanAttackTarget", 0x0379e6e0u, CAN_ATTACK_TARGET_ENTRY, hook_can_attack_target, orig_can_attack_target) \
  X("DefensiveTest", 0x0089f650u, DEFENSIVE_TEST_ENTRY, hook_defensive_test, orig_defensive_test) \
  X("InputDisable", 0x0198c8a0u, INPUT_DISABLE_ENTRY, hook_input_disable, orig_input_disable) \
  X("InputDisableRelated", 0x00e77590u, INPUT_DISABLE_ENTRY, hook_input_disable_related, orig_input_disable_related) \
  X("ReticleState", 0x027f23c0u, RETICLE_STATE_ENTRY, hook_reticle_state, orig_reticle_state) \
  X("TargetingUpdateLocks", 0x0103cd40u, TARGETING_UPDATE_LOCKS_ENTRY, hook_targeting_update_locks, orig_targeting_update_locks) \
  X("IsTargetInNoCombatZone", 0x00fb9530u, IS_TARGET_IN_NO_COMBAT_ZONE_ENTRY, hook_is_target_in_no_combat_zone, orig_is_target_in_no_combat_zone) \
  X("CanFireAtEntity", 0x00d1c240u, CAN_FIRE_AT_ENTITY_ENTRY, hook_can_fire_at_entity, orig_can_fire_at_entity) \
  X("GetWeaponUseCode", 0x017b34a0u, GET_WEAPON_USE_CODE_ENTRY, hook_get_weapon_use_code, orig_get_weapon_use_code) \
  X("ShouldIgnoreBulletHit", 0x01f86400u, SHOULD_IGNORE_BULLET_HIT_ENTRY, hook_should_ignore_bullet_hit, orig_should_ignore_bullet_hit) \
  X("HealthDataSetInvincible", 0x0151a710u, HEALTH_DATA_SET_INVINCIBLE_ENTRY, hook_health_data_set_invincible, orig_health_data_set_invincible) \
  X("HealthSetCompanionInvincible", 0x04bbc750u, HEALTH_SET_COMPANION_INVINCIBLE_ENTRY, hook_health_set_companion_invincible, orig_health_set_companion_invincible) \
  X("SetCompanionInvincible", 0x04bdfc80u, SET_COMPANION_INVINCIBLE_ENTRY, hook_set_companion_invincible, orig_set_companion_invincible) \
  X("LockOnScore", 0x027fe580u, LOCK_ON_SCORE_ENTRY, hook_lock_on_score, orig_lock_on_score) \
  X("LockOnScore_Pool", 0x02802490u, LOCK_ON_SCORE_ENTRY, hook_lock_on_score_pool, orig_lock_on_score_pool) \
  X("LockOnScore_Sec", 0x028016a0u, LOCK_ON_SCORE_ENTRY, hook_lock_on_score_sec, orig_lock_on_score_sec) \
  X("LockOnIsThreat", 0x027fea40u, LOCK_ON_IS_THREAT_ENTRY, hook_lock_on_is_threat, orig_lock_on_is_threat) \
  X("FindWeaponSafetyBlockedTarget", 0x0103b570u, FIND_WEAPON_SAFETY_BLOCKED_TARGET_ENTRY, hook_find_weapon_safety_blocked_target, orig_find_weapon_safety_blocked_target) \
  X("LockOnFriendlyFilter", 0x02813110u, LOCK_ON_FRIENDLY_FILTER_ENTRY, hook_lock_on_friendly_filter, orig_lock_on_friendly_filter) \
  X("GunTaskFriendlyGate", 0x036f9a80u, GUN_TASK_FRIENDLY_GATE_ENTRY, hook_gun_task_friendly_gate, orig_gun_task_friendly_gate) \
  X("CanFireFriendlyGate", 0x00d1b470u, CAN_FIRE_FRIENDLY_GATE_ENTRY, hook_can_fire_friendly_gate, orig_can_fire_friendly_gate) \
  X("SetCompanionProofs", 0x057638a0u, SET_COMPANION_PROOFS_ENTRY, hook_set_companion_proofs, orig_set_companion_proofs) \
  X("CanBulletCollideWithEntity", 0x01ba2310u, CAN_BULLET_COLLIDE_ENTRY, hook_can_bullet_collide, orig_can_bullet_collide) \
  X("BulletHitPredicate1", 0x025668c0u, BULLET_HIT_PREDICATE1_ENTRY, hook_bullet_hit_predicate1, orig_bullet_hit_predicate1) \
  X("CanBulletDamageEntity", 0x05893c80u, CAN_BULLET_DAMAGE_ENTITY_ENTRY, hook_can_bullet_damage_entity, orig_can_bullet_damage_entity) \
  X("CanEntityTakeDamage", 0x00540b00u, CAN_ENTITY_TAKE_DAMAGE_ENTRY, hook_can_entity_take_damage, orig_can_entity_take_damage) \
  X("CWeaponDamageEvent::Apply", 0x014046b0u, WEAPON_DAMAGE_EVENT_APPLY_ENTRY, hook_weapon_damage_event_apply, orig_weapon_damage_event_apply) \
  X("IsTargetingBlocked", 0x00d1bb00u, IS_TARGETING_BLOCKED_ENTRY, hook_is_targeting_blocked, orig_is_targeting_blocked) \
  X("CanFireWeapon", 0x003497a0u, CAN_FIRE_WEAPON_ENTRY, hook_can_fire_weapon, orig_can_fire_weapon) \
  X("CanFireAtVehicle", 0x00d1cc80u, CAN_FIRE_AT_VEHICLE_ENTRY, hook_can_fire_at_vehicle, orig_can_fire_at_vehicle) \
  X("ApplyHealthConfig", 0x0151a630u, APPLY_HEALTH_CONFIG_ENTRY, hook_apply_health_config, orig_apply_health_config) \
  X("SetEntityProofBit", 0x003dd960u, SET_ENTITY_PROOF_BIT_ENTRY, hook_set_entity_proof_bit, orig_set_entity_proof_bit) \
  X("HoldBack_f610", 0x0089f610u, ENT_HOLD_BACK_0, hook_hold_back_0, orig_hold_back_0) \
  X("HoldBack_ea20", 0x0089ea20u, ENT_HOLD_BACK_1, hook_hold_back_1, orig_hold_back_1) \
  X("HoldBack_fb720", 0x040fb720u, ENT_HOLD_BACK_2, hook_hold_back_2, orig_hold_back_2) \
  /* end */
#define FC_CALLSITE_TABLE(X) \
  X("GraderIsFriendly", 0x016b23b3u, 0xe8,0x68,0xdd,0x92,0x03, hook_grader_is_friendly_site) \
  X("FireAimAssistIsFriendly", 0x02528432u, 0xe8,0xe9,0x7c,0xab,0x02, hook_fire_aim_assist_is_friendly_site) \
  X("AimFriendlyCheck_04e952a", 0x004e952au, 0xe8,0xf1,0x6b,0xaf,0x04, hook_aim_friendly_site_0) \
  X("AimTaskFriendly_1240ff1", 0x01240ff1u, 0xe8,0x2a,0xf1,0xd9,0x03, hook_aim_friendly_site_1) \
  X("AimTargetPick_351f331", 0x0351f331u, 0xe8,0xea,0x0d,0xac,0x01, hook_aim_friendly_site_2) \
  X("ReticleAimFriendly_0dd5e68", 0x00dd5e68u, 0xe8,0xb3,0xa2,0x20,0x04, hook_aim_friendly_site_3) \
  X("AnimCondFriendly_43ffd80", 0x043ffd80u, 0xe8,0x9b,0x03,0xbe,0x00, hook_aim_friendly_site_4) \
  X("GunActionFriendly_36edcf4", 0x036edcf4u, 0xe8,0x27,0x24,0x8f,0x01, hook_aim_friendly_site_5) \
  X("TgtLocksFriendly1_103d139", 0x0103d139u, 0xe8,0xe2,0x2f,0xfa,0x03, hook_aim_friendly_site_6) \
  X("TgtLocksFriendly2_103d32f", 0x0103d32fu, 0xe8,0xec,0x2d,0xfa,0x03, hook_aim_friendly_site_7) \
  X("LockOnVehFriendly_28054e0", 0x028054e0u, 0xe8,0x3b,0xac,0x7d,0x02, hook_aim_friendly_site_8) \
  /* end */
#define INPUT_ID_OF_HASH_RVA 0x00b1b050u
#define GET_WEAPON_USE_COMP_RVA 0x0520f7a0u
#define COMPANION_STATE_LOOKUP_RVA 0x04fcd1c0u
#define COMPANION_SLOT_LOOKUP_RVA 0x05168730u
#define COMPANION_ENTRY_TO_PED_RVA 0x04fdec90u
#define IS_FRIENDLY_REL_RVA 0x04fe0120u
#define IS_TARGETING_BLOCKED_WRAPPER_RVA 0x00d1b500u
#define RESOLVE_ENTITY_HANDLE_RVA 0x0041e240u
#define VOLUMELOCK_CHECK_BIT_RVA 0x04f68bd0u

#define XD(n, r, e, h, o) static void *o;
FC_HOOK_TABLE(XD)
#undef XD
/* ---- safe code patching helpers (suspend other threads; only memcpy/VirtualProtect while paused) --- */
#define JUMP_LEN       14
#define MAX_DISPLACED  19
#define SLOT           (((JUMP_LEN + MAX_DISPLACED + JUMP_LEN) + 15) & ~15)
#define PAGE_SZ        0x1000
#define REACH          0x60000000ull

typedef struct { uintptr_t page; size_t used; } pool_t;
static pool_t g_pool[16];
static int g_pool_n;

static uintptr_t alloc_near(uintptr_t target)
{
    const uintptr_t G = 0x10000;
    uintptr_t above = (target + G - 1) & ~(G - 1);
    uintptr_t k;
    for (k = 0; k < (1u << 14); k++) {
        uintptr_t hints[2];
        int i;
        hints[0] = target > G + k * G ? target - (G + k * G) : 0;
        hints[1] = above + k * G;
        for (i = 0; i < 2; i++) {
            void *p;
            if (!hints[i]) continue;
            p = VirtualAlloc((LPVOID)hints[i], PAGE_SZ, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (p) return (uintptr_t)p;
        }
    }
    return 0;
}


/* Pause every other thread; returns how many were paused (handles in th[]). Only memcpy/VirtualProtect may
 * be called while paused (no allocation, no logging) so a paused thread can never hold a lock we need. */
static int suspend_others(HANDLE *th, int cap)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te;
    DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
    int nt = 0;
    if (snap == INVALID_HANDLE_VALUE) return -1;
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te)) do {
        if (te.th32OwnerProcessID == pid && te.th32ThreadID != me && nt < cap) {
            HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
            if (t) { if (SuspendThread(t) != (DWORD)-1) th[nt++] = t; else CloseHandle(t); }
        }
    } while (Thread32Next(snap, &te));
    CloseHandle(snap);
    return nt;
}
static void resume_all(HANDLE *th, int nt) { int i; for (i = 0; i < nt; i++) { ResumeThread(th[i]); CloseHandle(th[i]); } }
static int any_rip_in(HANDLE *th, int nt, uintptr_t lo, uintptr_t hi)
{
    int i;
    for (i = 0; i < nt; i++) {
        CONTEXT c; memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(th[i], &c) && c.Rip >= lo && c.Rip < hi) return 1;
    }
    return 0;
}

/* Swap a short code sequence old<->new at addr (the original's `swap_code`). Returns 1 swapped, 0 already
 * in the wanted state, -1 bytes match neither (left untouched). */
static int swap_code(uintptr_t addr, const uint8_t *oldb, const uint8_t *newb, size_t len, BOOL want_new)
{
    uint8_t cur[16];
    const uint8_t *want = want_new ? newb : oldb, *other = want_new ? oldb : newb;
    int attempt;
    if (!rdm(addr, cur, len)) return -1;
    if (memcmp(cur, want, len) == 0) return 0;
    if (memcmp(cur, other, len) != 0) return -1;
    for (attempt = 0; attempt < 40; attempt++) {
        HANDLE th[2048];
        int nt = suspend_others(th, 2048), bad = 0;
        DWORD old = 0;
        if (nt < 0) { Sleep(25); continue; }
        if (any_rip_in(th, nt, addr, addr + len)) bad = 1;
        if (!bad && VirtualProtect((LPVOID)addr, len, PAGE_EXECUTE_READWRITE, &old)) {
            memcpy((void *)addr, want, len);
            VirtualProtect((LPVOID)addr, len, old, &old);
            FlushInstructionCache(GetCurrentProcess(), (LPCVOID)addr, len);
        } else if (!bad) bad = 1;
        resume_all(th, nt);
        if (!bad) return 1;
        Sleep(20);
    }
    return -1;
}

/* ====================================================================================================
 * FREE COMBAT core + KILL ESSENTIAL + KILL ALLIES  (port of classic-mode Part B, hooks 2231-3100)
 * Like the original, these hooks read the game's own pointers directly (they are the hooked
 * function's arguments / the game's own components); every hook is byte-verified before patching.
 * ================================================================================================== */
#define PLAYER_PED_RVA                  0x0ab56e38u
#define IS_LOCAL_PLAYER_PED_RVA         0x04da28f0u
#define IS_PROTAGONIST_PED_RVA          0x00e8d610u
#define IS_DEAD_OR_DYING_RVA            0x04e23920u
#define GET_PLAYER_INFO_RVA             0x04da6540u
#define GET_SAFEZONE_STATE_RVA          0x05069eb0u
#define GET_PLAYER_GROUP_COMP_RVA       0x05226dc0u
#define IS_PED_IN_GROUP_RVA             0x039a4d80u
#define GET_REL_GROUP_RVA               0x04fc0450u
#define GET_HEALTH_COMP_RVA             0x05049640u
#define HEALTH_DATA_UNLOCK_RESERVES_RVA 0x0597ffa0u
#define GET_DAMAGE_PROOFS_COMP_RVA      0x003ddb40u
#define SET_PED_CONFIG_FLAG_RVA         0x01267370u
#define GET_PED_FLAGS_COMP_RVA          0x04ef6280u
#define UNPACK_ENTITY_POS_RVA           0x04dc3790u
#define HEALTH_SET_COMPANION_INV_RVA    0x04bbc750u
#define NO_COMBAT_TAG_CHECK_RVA         0x0012ac20u
#define CLEARABLE_PROOF_BITS            0x0f3fu
#define ENTITY_TYPE_OFF                 0x30
#define ENTITY_ID_OFF                   0x9c
#define ENTITY_TYPE_PED                 3
#define REL_PLAYER_ALLY_HASH            0xa448ef1cu

static const uint8_t NO_COMBAT_OLD[7] = {0x48,0x8b,0x05,0xb1,0xff,0x86,0x09};
static const uint8_t NO_COMBAT_NEW[7] = {0x31,0xc0,0xc3,0xcc,0xcc,0xcc,0xcc};

#define B(n) (1u << (n))
static const uint32_t COMBAT_MASK[3] = {
    B(0x05)|B(0x07)|B(0x09)|B(0x0c)|B(0x0f)|B(0x10)|B(0x11)|B(0x12)|B(0x13)|B(0x14)|B(0x15)|B(0x16)|B(0x17)|B(0x18)|B(0x1b),
    B(0x2f - 32)|B(0x37 - 32)|B(0x38 - 32)|B(0x39 - 32)|B(0x3a - 32)|B(0x3b - 32)|B(0x3e - 32)|B(0x3f - 32),
    B(0x40 - 64)|B(0x41 - 64)|B(0x49 - 64)|B(0x4a - 64)|B(0x51 - 64)|B(0x53 - 64) };
static const uint32_t CALM_MASK[3] = {
    B(0x05)|B(0x07)|B(0x09)|B(0x0f)|B(0x10)|B(0x11)|B(0x12)|B(0x13)|B(0x16)|B(0x17)|B(0x18)|B(0x1b),
    B(0x2f - 32)|B(0x38 - 32)|B(0x39 - 32)|B(0x3a - 32)|B(0x3b - 32)|B(0x3e - 32),
    B(0x49 - 64)|B(0x51 - 64) };
static const uint32_t CALM_BITS[3] = {0x09, 0x11, 0x05};
static const uint32_t COMBAT_INPUTS[19] = {
    0x07ce1e61u,0xf84fa74fu,0xb238fe0bu,0x09add391u,0xac4bd4f1u,0xe30cd707u,0x73846677u,0x733901f3u,0x50ba1a77u,0xd7cafcefu,
    0xf4330038u,0xee2804d0u,0x27ad4433u,0x889a626fu,0x0c97bac7u,0x215bd5f2u,0x72c288e6u,0xb5eeefb7u,0x6070d032u };

/* direct (unchecked) accessors, as the original uses on game-owned memory */
static inline uint8_t   d8 (uintptr_t a) { return *(volatile uint8_t  *)a; }
static inline uint32_t  d32(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline int32_t   di32(uintptr_t a){ return *(volatile int32_t  *)a; }
static inline uintptr_t dp (uintptr_t a) { return *(volatile uintptr_t*)a; }
static inline void w8 (uintptr_t a, uint8_t v)  { *(volatile uint8_t  *)a = v; }
static inline void w32(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

typedef uint8_t   (*fn_u8_u32)(uint32_t);
typedef uintptr_t (*fn_p_u32)(uint32_t);
typedef uint8_t   (*fn_u8_p)(uintptr_t);
#ifndef GFN
#define GFN(T, rva) ((T)(g_base + (rva)))
#endif



static int is_combat_input(uint32_t h) { int i; for (i = 0; i < 19; i++) if (COMBAT_INPUTS[i] == h) return 1; return 0; }
static inline uintptr_t local_player_ped(void) { uintptr_t p = 0; rd_up(g_base + PLAYER_PED_RVA, &p); return p; }
static int is_local_player_id(uint32_t id) { return GFN(fn_u8_u32, IS_LOCAL_PLAYER_PED_RVA)(id) != 0; }
static int is_protagonist_ped(uintptr_t e)  { return GFN(fn_u8_p, IS_PROTAGONIST_PED_RVA)(e) != 0; }
static int is_ped_dead(uint32_t id)         { return GFN(fn_u8_u32, IS_DEAD_OR_DYING_RVA)(id) != 0; }

/* ---- "No Wasted": the two leads are never allowed to really die --------------------------------------
 * A lead (the player, or the other protagonist) keeps the game's companion "cannot die" state: can-die byte
 * cleared and the companion death-lock bit set, re-applied on every damage event that reaches them (before
 * the damage lands). death.cpp watches their health and takes over when one goes down:
 *   guard = health is low: the next damage event is blocked and reported as the hit that put them down;
 *   hold  = fake-dead: every damage event is blocked and nothing strips their invincibility.
 * The real death (both down + A / X) sets g_death_suspend so nothing here gets in the way. */
#define NLEAD 4
static struct { volatile uintptr_t ptr; volatile LONG hold, guard, hit, lockset; } g_lead[NLEAD];
static volatile LONG g_death_suspend;
static volatile uintptr_t g_partner_seen;
static int lead_slot(uintptr_t p, int make)
{
    int i;
    if (!p) return -1;
    for (i = 0; i < NLEAD; i++) if (g_lead[i].ptr == p) return i;
    if (!make) return -1;
    for (i = 0; i < NLEAD; i++)
        if (!g_lead[i].ptr) { g_lead[i].ptr = p; g_lead[i].hold = g_lead[i].guard = g_lead[i].hit = g_lead[i].lockset = 0; return i; }
    for (i = 0; i < NLEAD; i++)                        /* full: reuse a slot that is not holding anyone down */
        if (!g_lead[i].hold) { g_lead[i].ptr = p; g_lead[i].hold = g_lead[i].guard = g_lead[i].hit = g_lead[i].lockset = 0; return i; }
    return -1;
}
static int lead_held(uintptr_t e) { int i = lead_slot(e, 0); return i >= 0 && g_lead[i].hold; }
/* 2.4: only the character you are playing is held up; the partner dies for real (downed, bleed-out, body)
 * and the game scripts are kept from turning that into Wasted (see the native hooks below). */
static int is_lead_entity(uintptr_t e)
{
    if (!e || d8(e + ENTITY_TYPE_OFF) != ENTITY_TYPE_PED) return 0;
    return is_local_player_id(d32(e + ENTITY_ID_OFF));
}
static int lead_wants_alive(uintptr_t e) { return g_no_wasted && !g_death_suspend && is_lead_entity(e); }
static void lead_keep_alive(uintptr_t e)
{
    uint32_t id = d32(e + ENTITY_ID_OFF), f14;
    uintptr_t hc = GFN(fn_p_u32, GET_HEALTH_COMP_RVA)(id), hd;
    int i;
    if (!hc) return;
    hd = dp(hc + 0x20);
    if (hd && d8(hd + 0x124) != 0) w8(hd + 0x124, 0);
    f14 = d32(hc + 0x14);
    if (!(f14 & 0x02000000u)) {
        w32(hc + 0x14, f14 | 0x02000000u);
        if ((i = lead_slot(e, 1)) >= 0) g_lead[i].lockset = 1;
    }
    if (!is_local_player_id(id)) g_partner_seen = e;
}
static void lead_let_die(uintptr_t e)
{
    uint32_t id; uintptr_t hc, hd; int i = lead_slot(e, 0);
    if (!e) return;
    id = d32(e + ENTITY_ID_OFF);
    hc = GFN(fn_p_u32, GET_HEALTH_COMP_RVA)(id);
    if (hc) {
        if (i >= 0 && g_lead[i].lockset) w32(hc + 0x14, d32(hc + 0x14) & ~0x02000000u);
        hd = dp(hc + 0x20);
        if (hd && d8(hd + 0x124) == 0) w8(hd + 0x124, 1);
    }
    if (i >= 0) { g_lead[i].hold = g_lead[i].guard = g_lead[i].hit = g_lead[i].lockset = 0; g_lead[i].ptr = 0; }
}
/* every damage event on a lead passes here first; 1 = block it */
static int lead_damage_gate(uintptr_t e)
{
    int i;
    if (!lead_wants_alive(e)) return 0;
    lead_keep_alive(e);
    i = lead_slot(e, 0);
    if (i < 0) return 0;
    if (g_lead[i].hold) return 1;
    if (g_lead[i].guard) { g_lead[i].hit = 1; return 1; }
    return 0;
}

static int is_in_player_group(uintptr_t player, uintptr_t target)
{
    uintptr_t grp;
    if (!player || !target) return 0;
    grp = GFN(fn_p_u32, GET_PLAYER_GROUP_COMP_RVA)(d32(player + ENTITY_ID_OFF));
    if (!grp) return 0;
    return ((uint8_t (*)(uintptr_t, uint32_t, uintptr_t))(g_base + IS_PED_IN_GROUP_RVA))(dp(grp + 8), d32(grp + 0x680), target) != 0;
}
static int is_rel_player_ally(uintptr_t target)
{
    uintptr_t rel;
    if (!target) return 0;
    rel = ((uintptr_t (*)(uintptr_t))(g_base + GET_REL_GROUP_RVA))(target);
    return rel && d32(rel + 0x10) == REL_PLAYER_ALLY_HASH;
}
/* A character the game keeps alive on purpose: invincible, unable to die, or under the companion system
 * (story characters, companions, mission-critical characters). */
static int is_protected_story_ped(uintptr_t target)
{
    uint32_t id = d32(target + ENTITY_ID_OFF);
    uintptr_t hc = GFN(fn_p_u32, GET_HEALTH_COMP_RVA)(id), hdata;
    if (!hc) return 0;
    if (d8(hc + 0x17) & 2) return 1;
    hdata = dp(hc + 0x20);
    if (!hdata) return 0;
    if (d8(hdata + 0x89) != 0 || d8(hdata + 0x88) != 0) return 1;                 /* invincible */
    if (dp(hdata + 0xd20) != 0)                                                     /* companion system: death-locked */
        return (d32(hc + 0x14) & 0x02000000u) != 0 || d8(hdata + 0x124) == 0;
    return 0;
}
/* true = this ped stays protected. The player always is; otherwise:
 *   the other lead (Jason / Lucia)                    -> "Partner friendly fire"
 *   your group, story / invincible characters         -> "Kill important / story NPCs"
 *   mission allies                                    -> "Kill mission allies" */
static int is_essential_ped(uintptr_t player_hint, uintptr_t target)
{
    uintptr_t player;
    if (!target) return 1;
    player = player_hint ? player_hint : local_player_ped();
    if (target == player) return 1;
    if (is_local_player_id(d32(target + ENTITY_ID_OFF))) return 1;
    if (is_protagonist_ped(target)) return !g_kill_partner;
    if (is_in_player_group(player, target)) return !g_kill_story;
    if (is_rel_player_ally(target)) return !g_kill_allies;
    if (!g_kill_story && is_protected_story_ped(target)) return 1;
    return 0;
}

/* small hash set of entities whose reserves we already unlocked */
static uint32_t g_unlocked[16384];
static int g_unlocked_n;
static CRITICAL_SECTION g_unlocked_cs;
static int unlocked_insert(uint32_t id)   /* 1 = newly inserted */
{
    uint32_t i, key = id + 1;
    int fresh = 0;
    EnterCriticalSection(&g_unlocked_cs);
    if (g_unlocked_n >= 4096) { memset(g_unlocked, 0, sizeof g_unlocked); g_unlocked_n = 0; }
    i = (key * 2654435761u) & 16383u;
    for (;;) {
        if (g_unlocked[i] == key) break;
        if (g_unlocked[i] == 0) { g_unlocked[i] = key; g_unlocked_n++; fresh = 1; break; }
        i = (i + 1) & 16383u;
    }
    LeaveCriticalSection(&g_unlocked_cs);
    return fresh;
}

/* returns old proof words via out[3] */
static void clear_ped_proofs_and_bullet_flags(uint32_t id, uint32_t out[3])
{
    uintptr_t dmg, pf;
    out[0] = out[1] = out[2] = 0;
    if (is_local_player_id(id)) return;
    dmg = GFN(fn_p_u32, GET_DAMAGE_PROOFS_COMP_RVA)(id);
    if (dmg) {
        out[0] = d32(dmg + 0x10); out[1] = d32(dmg + 0x14); out[2] = d32(dmg + 0x18);
        if (out[0] & CLEARABLE_PROOF_BITS) w32(dmg + 0x10, out[0] & ~CLEARABLE_PROOF_BITS);
        if (out[1] & CLEARABLE_PROOF_BITS) w32(dmg + 0x14, out[1] & ~CLEARABLE_PROOF_BITS);
        if (out[2] == 1 || out[2] == 2) w32(dmg + 0x18, 0);
        if (((out[0] | out[1]) & CLEARABLE_PROOF_BITS) || out[2] == 1 || out[2] == 2)
            log_once(81, id & 0x1ffff, "cleared damage proofs on NPC %#x (f10=%#x f14=%#x f18=%u)", id, out[0], out[1], out[2]);
    }
    pf = GFN(fn_p_u32, GET_PED_FLAGS_COMP_RVA)(id);
    if (pf) {
        uint8_t b4a = d8(pf + 0x4a), bd6 = d8(pf + 0xd6), b6a = d8(pf + 0x6a), bf6 = d8(pf + 0xf6);
        if (((b4a | bd6) & 2) || ((b6a | bf6) & 4)) {
            if (b4a & 2) w8(pf + 0x4a, b4a & ~2);
            if (bd6 & 2) w8(pf + 0xd6, bd6 & ~2);
            if (b6a & 4) w8(pf + 0x6a, b6a & ~4);
            if (bf6 & 4) w8(pf + 0xf6, bf6 & ~4);
            log_once(82, id & 0x1ffff, "cleared bullet-ignore ped flags on NPC %#x", id);
        }
    }
}

static void clear_npc_invincibility(uintptr_t entity)
{
    uint32_t id = d32(entity + ENTITY_ID_OFF), old[3];
    uintptr_t hc, hdata;
    if (is_local_player_id(id) || lead_held(entity)) return;
    clear_ped_proofs_and_bullet_flags(id, old);
    hc = GFN(fn_p_u32, GET_HEALTH_COMP_RVA)(id);
    if (!hc) return;
    { uint8_t f17 = d8(hc + 0x17); if (f17 & 2) w8(hc + 0x17, f17 & ~2); }
    hdata = dp(hc + 0x20);
    if (!hdata) return;
    {
        int was_invinc = d8(hdata + 0x89) != 0 || d8(hdata + 0x88) != 0;
        int strip = 1;      /* only reached for characters is_essential_ped let go (see the switches) */
        int first_unlock = strip ? unlocked_insert(id) : 0;
        int has_owner = dp(hdata + 0xd20) != 0;
        int had_death_lock = 0;
        if (was_invinc) { w8(hdata + 0x89, 0); log_once(10, id & 0x1ffff, "cleared invincibility on NPC %#x", id); }
        if (has_owner && strip) {
            int has_comp_proofs = (old[0] & 0x702) != 0;
            uint32_t hc14 = d32(hc + 0x14);
            uint8_t can_die = d8(hdata + 0x124);
            int32_t h_b4 = di32(hdata + 0xb4);
            had_death_lock = (hc14 & 0x02000000u) != 0 || can_die == 0 || h_b4 < 6;
            if (had_death_lock || has_comp_proofs || first_unlock) {
                int forced = 0;
                ((void (*)(uintptr_t, uintptr_t, uint8_t))(orig_health_set_companion_invincible ? (uintptr_t)orig_health_set_companion_invincible : g_base + HEALTH_SET_COMPANION_INV_RVA))(hdata, hc, 0);
                if (d8(hdata + 0x124) == 0 && !is_local_player_id(id) && !lead_wants_alive(entity)) { w8(hdata + 0x124, 1); forced = 1; }
                ((void (*)(uintptr_t, uint32_t, uint8_t))(g_base + SET_PED_CONFIG_FLAG_RVA))(entity, 0x1cf, 0);
                if (had_death_lock || has_comp_proofs || forced)
                    log_once(72, id & 0x1ffff, "cleared companion anti-death locks on NPC %#x (lock=%d can_die=%u forced=%d)", id, (hc14 & 0x02000000u) != 0, can_die, forced);
            }
        } else if (has_owner && (old[0] & 0x702)) {
            log_once(72, id & 0x1ffff, "cleared companion damage proofs on NPC %#x (flags=%#x)", id, old[0]);
        }
        if ((was_invinc || had_death_lock || first_unlock) && has_owner)
            ((void (*)(uintptr_t))(g_base + HEALTH_DATA_UNLOCK_RESERVES_RVA))(hdata);
    }
    if (lead_wants_alive(entity)) lead_keep_alive(entity);    /* the partner can be shot, but never really dies */
}

/* ---- the hooks ------------------------------------------------------------------------------- */
static uint32_t hook_get_weapon_block_reason(uintptr_t ped)
{
    uint32_t reason = ((uint32_t (*)(uintptr_t))orig_get_weapon_block_reason)(ped);
    if (!combat_on() || reason == 0 || ped == 0) return reason;
    if (!is_local_player_id(d32(ped + ENTITY_ID_OFF))) return reason;
    if (g_weapons_always && reason != 0x08) { log_once(11, reason, "weapons at all times: bypassed weapon block reason %#x for player", reason); return 0; }
    switch (reason) {
    case 0x04: case 0x09: case 0x0a: case 0x14: case 0x26: case 0x2e: case 0x27: case 0x28:
        log_once(11, reason, "bypassed weapon block reason %#x for player", reason);
        return 0;
    default:
        log_once(12, reason, "preserved physical/state weapon block reason %#x", reason);
        return reason;
    }
}
static void hook_disable_player_firing(uint8_t player_idx, uint8_t disable)
{
    if (combat_on() && disable) { log_once(13, player_idx, "blocked DISABLE_PLAYER_FIRING(player=%u, true)", player_idx); return; }
    ((void (*)(uint8_t, uint8_t))orig_disable_player_firing)(player_idx, disable);
}
static void hook_disable_control_action(int32_t pad, uint32_t hash, uint8_t related)
{
    if (combat_on() && pad == 0 && is_combat_input(hash)) { log_once(14, hash, "kept combat control %#x enabled", hash); return; }
    ((void (*)(int32_t, uint32_t, uint8_t))orig_disable_control_action)(pad, hash, related);
}
static void hook_disable_related_controls(int32_t pad, uint32_t hash)
{
    if (combat_on() && pad == 0 && is_combat_input(hash)) { log_once(15, hash, "kept related combat controls %#x enabled", hash); return; }
    ((void (*)(int32_t, uint32_t))orig_disable_related_controls)(pad, hash);
}
static uint8_t hook_cannot_fire_at_ped(uintptr_t player, uintptr_t target, uint8_t check_trait)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t, uint8_t))orig_cannot_fire_at_ped)(player, target, check_trait);
    if (!combat_on() || res == 0 || target == 0) return res;
    if (is_essential_ped(player, target)) return res;
    return 0;
}
static uint8_t hook_is_entity_immune(uintptr_t entity, uintptr_t dmg_event)
{
    if (lead_damage_gate(entity)) { log_once(90, d32(entity + ENTITY_ID_OFF) & 0x1ffff, "no-wasted: blocked a hit on a downed / guarded lead %#x", d32(entity + ENTITY_ID_OFF)); return 1; }
    if (combat_on() && entity && d8(entity + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        if (!is_ped_dead(d32(entity + ENTITY_ID_OFF)) && !is_essential_ped(0, entity)) {
            clear_npc_invincibility(entity);
            return 0;
        }
    }
    return ((uint8_t (*)(uintptr_t, uintptr_t))orig_is_entity_immune)(entity, dmg_event);
}
static void hook_set_entity_invincible(uintptr_t entity, uint8_t invincible)
{
    if (combat_on() && invincible && entity && d8(entity + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !lead_held(entity) && !is_essential_ped(0, entity)) return;
    ((void (*)(uintptr_t, uint8_t))orig_set_entity_invincible)(entity, invincible);
}
static void hook_set_reserve_locked(uintptr_t entity, uint32_t reserve_id, uint8_t locked)
{
    if (combat_on() && locked && entity && d8(entity + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !is_essential_ped(0, entity)) return;
    ((void (*)(uintptr_t, uint32_t, uint8_t))orig_set_reserve_locked)(entity, reserve_id, locked);
}
static uint8_t hook_can_be_damaged(uintptr_t entity)
{
    uint8_t res = ((uint8_t (*)(uintptr_t))orig_can_be_damaged)(entity);
    if (entity && lead_held(entity)) return 0;
    if (!combat_on() || res != 0 || entity == 0) return res;
    if (d8(entity + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !is_ped_dead(d32(entity + ENTITY_ID_OFF)) && !is_essential_ped(0, entity)) {
        clear_npc_invincibility(entity);
        return 1;
    }
    return res;
}

static int is_calm_zone_mask(const uint32_t m[3]) { int i; for (i = 0; i < 3; i++) if (m[i] & CALM_MASK[i]) return 1; return 0; }
static int calm_zone_for(uintptr_t pos, uint32_t entity_id)
{
    int i;
    if (!g_lift_calm_zones) return 0;
    for (i = 0; i < 3; i++) if (((uint8_t (*)(uintptr_t, uint32_t, uint32_t))orig_volumelock_check_bit)(pos, entity_id, CALM_BITS[i])) return 1;
    return 0;
}
static int calm_zone_at(uintptr_t pos)
{
    int i;
    if (!g_lift_calm_zones) return 0;
    for (i = 0; i < 3; i++) if (((uint8_t (*)(uintptr_t, uint32_t))orig_volumelock_spatial)(pos, CALM_BITS[i])) return 1;
    return 0;
}
static int is_combat_vl_bit(uint32_t bit) { uint32_t w = bit >> 5; return w < 3 && (COMBAT_MASK[w] & (1u << (bit & 31))) != 0; }

static uint8_t hook_volumelock_check_mask(uintptr_t pos, uint32_t entity_id, const uint32_t *mask_ptr, uintptr_t item)
{
    typedef uint8_t (*fn)(uintptr_t, uint32_t, const uint32_t *, uintptr_t);
    uint8_t res = ((fn)orig_volumelock_check_mask)(pos, entity_id, mask_ptr, item);
    uint32_t mask[3], filtered[3];
    if (!combat_on() || res == 0 || !mask_ptr) return res;
    if (!is_local_player_id(entity_id)) return res;
    if (calm_zone_for(pos, entity_id)) return 0;
    memcpy(mask, mask_ptr, sizeof mask);
    filtered[0] = mask[0] & ~COMBAT_MASK[0]; filtered[1] = mask[1] & ~COMBAT_MASK[1]; filtered[2] = mask[2] & ~COMBAT_MASK[2];
    if (memcmp(filtered, mask, sizeof mask) != 0) {
        if (!filtered[0] && !filtered[1] && !filtered[2]) return 0;
        return ((fn)orig_volumelock_check_mask)(pos, entity_id, filtered, item);
    }
    return res;
}
static uint8_t hook_volumelock_check_bit(uintptr_t pos, uint32_t entity_id, uint32_t bit)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uint32_t, uint32_t))orig_volumelock_check_bit)(pos, entity_id, bit);
    if (!combat_on() || res == 0) return res;
    if (!is_local_player_id(entity_id)) return res;
    if (is_combat_vl_bit(bit)) return 0;
    if (calm_zone_for(pos, entity_id)) return 0;
    return res;
}
static uint8_t hook_can_equip_weapon(uintptr_t ped, uintptr_t item, uintptr_t params)
{
    if (combat_on() && ped) {
        uint32_t id = d32(ped + ENTITY_ID_OFF);
        if (is_local_player_id(id)) {
            uintptr_t flags = GFN(fn_p_u32, GET_PED_FLAGS_COMP_RVA)(id);
            if (flags) {
                uint8_t f58 = d8(flags + 0x58), fe4 = d8(flags + 0xe4);
                if (f58 & 0x10) w8(flags + 0x58, f58 & ~0x10);
                if (fe4 & 0x10) w8(flags + 0xe4, fe4 & ~0x10);
            }
        }
    }
    {
        uint8_t r = ((uint8_t (*)(uintptr_t, uintptr_t, uintptr_t))orig_can_equip_weapon)(ped, item, params);
        if (r == 0 && combat_on() && g_weapons_always && ped && item && is_local_player_id(d32(ped + ENTITY_ID_OFF))) {
            log_once(34, 0, "weapons at all times: let the player equip a weapon the game had greyed out");
            return 1;
        }
        return r;
    }
}

static int pos_near_local_player(uintptr_t pos_ptr)
{
    uintptr_t player;
    uint8_t packed[16] __attribute__((aligned(16)));
    float xyz[4] __attribute__((aligned(16)));
    float dx, dy, dz;
    if (!pos_ptr) return 0;
    player = local_player_ped();
    if (!player) return 0;
    memcpy(packed, (void *)(player + 0x70), 16);
    ((void (*)(const void *, void *))(g_base + UNPACK_ENTITY_POS_RVA))(packed, xyz);
    dx = *(float *)(pos_ptr) - xyz[0]; dy = *(float *)(pos_ptr + 4) - xyz[1]; dz = *(float *)(pos_ptr + 8) - xyz[2];
    return (dx * dx + dy * dy + dz * dz) <= 900.0f;   /* 30 m */
}

static void clear_player_combat_restrictions(void)
{
    static const struct { uint16_t off; uint8_t bit; } pairs[10] = {
        {0x13,0x02},{0x9f,0x02},{0x58,0x10},{0xe4,0x10},{0x61,0x04},{0xed,0x04},{0x6f,0x80},{0xfb,0x80},{0x8d,0x10},{0x119,0x10} };
    uintptr_t player = local_player_ped(), flags, pi, tgt, sz;
    uint32_t id;
    int i;
    if (!player) return;
    id = d32(player + ENTITY_ID_OFF);
    flags = GFN(fn_p_u32, GET_PED_FLAGS_COMP_RVA)(id);
    if (flags) for (i = 0; i < 10; i++) { uint8_t v = d8(flags + pairs[i].off); if (v & pairs[i].bit) w8(flags + pairs[i].off, v & ~pairs[i].bit); }
    pi = GFN(fn_p_u32, GET_PLAYER_INFO_RVA)(id);
    if (pi) {
        uint8_t f = d8(pi + 0x100a);
        if (f & 0x40) w8(pi + 0x100a, f & ~0x40);
        tgt = dp(pi + 0x10a8);
        if (tgt) { uint8_t g = d8(tgt + 0xcb3); if (g & 0xa0) w8(tgt + 0xcb3, g & ~0xa0); }
    }
    sz = GFN(fn_p_u32, GET_SAFEZONE_STATE_RVA)(id);
    if (sz && d8(sz + 0xd7) == 0) {
        uintptr_t sub = dp(sz + 0xb0);
        if (sub && d8(sub + 0x7e) != 0) w8(sub + 0x7e, 0);
    }
}

static uint8_t hook_volumelock_accumulate(uintptr_t ctx, uintptr_t volume)
{
    uint8_t ret;
    ret = ((uint8_t (*)(uintptr_t, uintptr_t))orig_volumelock_accumulate)(ctx, volume);
    if (!combat_on()) return ret;
    clear_player_combat_restrictions();
    if (ctx) {
        uintptr_t mp = dp(ctx + 0x10);
        if (mp) {
            uint32_t raw[3], cleaned[3];
            memcpy(raw, (void *)mp, 12);
            if (raw[0] || raw[1] || raw[2]) {
                if (g_lift_calm_zones && is_calm_zone_mask(raw)) cleaned[0] = cleaned[1] = cleaned[2] = 0;
                else { cleaned[0] = raw[0] & ~COMBAT_MASK[0]; cleaned[1] = raw[1] & ~COMBAT_MASK[1]; cleaned[2] = raw[2] & ~COMBAT_MASK[2]; }
                if (memcmp(cleaned, raw, 12) != 0) memcpy((void *)mp, cleaned, 12);
            }
        }
    }
    return ret;
}
static uint8_t hook_volumelock_spatial(uintptr_t pos, uint32_t bit)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uint32_t))orig_volumelock_spatial)(pos, bit);
    if (!combat_on() || res == 0) return res;
    if (pos_near_local_player(pos)) {
        if (is_combat_vl_bit(bit)) return 0;
        if (calm_zone_at(pos)) return 0;
    }
    return res;
}
static uint32_t hook_get_weapon_block_inner(uintptr_t ped, uintptr_t flags_ptr)
{
    typedef uint32_t (*fn)(uintptr_t, uintptr_t);
    uint32_t reason = ((fn)orig_get_weapon_block_inner)(ped, flags_ptr);
    if (!combat_on() || reason == 0 || ped == 0) return reason;
    if (!is_local_player_id(d32(ped + ENTITY_ID_OFF))) return reason;
    if (reason == 0x0a && flags_ptr) {
        uint32_t flags = d32(flags_ptr) | 1;
        reason = ((fn)orig_get_weapon_block_inner)(ped, (uintptr_t)&flags);
        if (reason == 0) return 0;
    }
    if (g_weapons_always && reason != 0x08) { log_once(33, reason, "weapons at all times: bypassed inner weapon block reason %#x for player", reason); return 0; }
    switch (reason) {
    case 0x04: case 0x09: case 0x0a: case 0x14: case 0x15: case 0x26: case 0x2e: case 0x27: case 0x28: return 0;
    default: return reason;
    }
}
static uint32_t hook_zone_combat_block(uintptr_t player, uintptr_t target)
{
    uint32_t reason = ((uint32_t (*)(uintptr_t, uintptr_t))orig_zone_combat_block)(player, target);
    if (!combat_on() || reason == 0 || player == 0) return reason;
    if (!is_local_player_id(d32(player + ENTITY_ID_OFF))) return reason;
    if (target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && is_essential_ped(player, target)) return reason;
    return 0;
}
static uint32_t hook_can_fire_at_target(uintptr_t player, uintptr_t target, uintptr_t flags_ptr)
{
    uint32_t reason = ((uint32_t (*)(uintptr_t, uintptr_t, uintptr_t))orig_can_fire_at_target)(player, target, flags_ptr);
    if (!combat_on() || reason == 0 || player == 0) return reason;
    if (!is_local_player_id(d32(player + ENTITY_ID_OFF))) return reason;
    if (target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !is_essential_ped(player, target)) {
        switch (reason) { case 0x05: case 0x06: case 0x07: case 0x18: case 0x29: case 0x2a: return 0; default: break; }
    }
    return reason;
}
static uint32_t hook_can_attack_target(uintptr_t player, uintptr_t target, uint32_t a3, uint8_t a4, uint8_t a5)
{
    uint32_t reason = ((uint32_t (*)(uintptr_t, uintptr_t, uint32_t, uint8_t, uint8_t))orig_can_attack_target)(player, target, a3, a4, a5);
    if (!combat_on() || reason == 0 || player == 0) return reason;
    if (!is_local_player_id(d32(player + ENTITY_ID_OFF))) return reason;
    if (target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !is_essential_ped(player, target)) {
        switch (reason) { case 0x19: case 0x1a: case 0x1b: case 0x1c: return 0; default: break; }
    }
    return reason;
}

/* the one live code patch: "no-combat condition check" -> returns 0 */
static int g_nct_applied = -1;
static void apply_live_patches(void)
{
    int want = combat_on() != 0, r;
    if (g_nct_applied == want) return;
    r = swap_code(g_base + NO_COMBAT_TAG_CHECK_RVA, NO_COMBAT_OLD, NO_COMBAT_NEW, 7, want);
    if (r >= 0) { g_nct_applied = want; rlog(VISE_LOG_INFO, "live patch no-combat condition check: %s", want ? "applied" : "restored"); }
    else { g_nct_applied = want; rlog(VISE_LOG_WARN, "live patch no-combat condition check: bytes did not match (another mod or other build) - left untouched"); }
}


/* ====================================================================================================
 * Second half: input, reticle, lock-on, friendly gates, bullets, damage, companions
 * ================================================================================================== */
#define ENTITY_TYPE_VEHICLE 2
typedef uint8_t   (*fn_u8_pp)(uintptr_t, uintptr_t);
typedef uint8_t   (*fn_friendly)(uintptr_t, uintptr_t, uint8_t, uint8_t, uint8_t, uint8_t);
typedef float     (*fn_score)(uintptr_t, uintptr_t, uintptr_t);

static inline int in_lock_grade(void) { return g_tls_grade != TLS_OUT_OF_INDEXES && TlsGetValue(g_tls_grade) != NULL; }

static void local_player_targeting_10b0(uintptr_t *player_out, uintptr_t *targeting_out)
{
    uintptr_t player = local_player_ped(), pi;
    *player_out = player; *targeting_out = 0;
    if (!player) return;
    pi = GFN(fn_p_u32, GET_PLAYER_INFO_RVA)(d32(player + ENTITY_ID_OFF));
    if (!pi) return;
    *targeting_out = dp(pi + 0x10b0);
}
static int targeting_aims_at_essential_ped(uintptr_t player, uintptr_t targeting)
{
    static const uint16_t offs[3] = {0xf70, 0xf80, 0x4e0};
    int i;
    if (!targeting || (g_kill_story && g_kill_partner && g_kill_allies)) return 0;
    for (i = 0; i < 3; i++) {
        uintptr_t t = dp(targeting + offs[i]);
        if (t && d8(t + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && is_essential_ped(player, t)) return 1;
    }
    return 0;
}

static uint8_t hook_defensive_test(uintptr_t ped, uint32_t flags)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uint32_t))orig_defensive_test)(ped, flags);
    if (!combat_on() || res == 0 || ped == 0) return res;
    if (!is_local_player_id(d32(ped + ENTITY_ID_OFF))) return res;
    return 0;
}
static uint8_t hold_back(void *orig, uintptr_t self)
{
    uint8_t res = ((uint8_t (*)(uintptr_t))orig)(self);
    uintptr_t ped;
    if (!combat_on() || res == 0 || self == 0) return res;
    ped = dp(self + 8);
    if (ped == 0) return res;
    if (!is_local_player_id(d32(ped + ENTITY_ID_OFF))) return res;
    return 0;
}
static uint8_t hook_hold_back_0(uintptr_t self) { return hold_back(orig_hold_back_0, self); }
static uint8_t hook_hold_back_1(uintptr_t self) { return hold_back(orig_hold_back_1, self); }
static uint8_t hook_hold_back_2(uintptr_t self) { return hold_back(orig_hold_back_2, self); }

static uint32_t hook_reticle_state(uintptr_t hud, uintptr_t ped, uintptr_t weapon, uint8_t *out)
{
    uint32_t state = ((uint32_t (*)(uintptr_t, uintptr_t, uintptr_t, uint8_t *))orig_reticle_state)(hud, ped, weapon, out);
    if (combat_on() && out && ped && *out != 0 && is_local_player_id(d32(ped + ENTITY_ID_OFF))) *out = 0;
    return state;
}

/* combat input ids per input map (the game maps hashes to per-map ids) */
#define MAX_MAPS 8
static struct { uintptr_t map; uint32_t ids[19]; int n; } g_input_maps[MAX_MAPS];
static int g_input_maps_n;
static CRITICAL_SECTION g_input_cs;
static int is_combat_input_id(uintptr_t map, const uint8_t *id_ptr)
{
    uint32_t id; int i, k, found = 0;
    if (!map || !id_ptr) return 0;
    id = d32((uintptr_t)id_ptr) & 0x00ffffffu;
    if (id == 0) return 0;
    EnterCriticalSection(&g_input_cs);
    for (i = 0; i < g_input_maps_n; i++) if (g_input_maps[i].map == map) break;
    if (i == g_input_maps_n) {
        if (i >= MAX_MAPS) { g_input_maps_n = 0; i = 0; }   /* maps are few; recycle if it ever overflows */
        g_input_maps[i].map = map; g_input_maps[i].n = 0;
        for (k = 0; k < 19; k++) {
            uint32_t out = 0;
            ((void (*)(uintptr_t, uint32_t *, uint32_t))(g_base + INPUT_ID_OF_HASH_RVA))(map, &out, COMBAT_INPUTS[k]);
            out &= 0x00ffffffu;
            if (out) g_input_maps[i].ids[g_input_maps[i].n++] = out;
        }
        if (i == g_input_maps_n) g_input_maps_n++;
    }
    for (k = 0; k < g_input_maps[i].n; k++) if (g_input_maps[i].ids[k] == id) { found = 1; break; }
    LeaveCriticalSection(&g_input_cs);
    return found;
}
static void hook_input_disable(uintptr_t map, const uint8_t *id_ptr, uint32_t flag)
{
    if (combat_on() && is_combat_input_id(map, id_ptr)) return;
    ((void (*)(uintptr_t, const uint8_t *, uint32_t))orig_input_disable)(map, id_ptr, flag);
}
static void hook_input_disable_related(uintptr_t map, const uint8_t *id_ptr, uint32_t flag)
{
    if (combat_on() && is_combat_input_id(map, id_ptr)) return;
    ((void (*)(uintptr_t, const uint8_t *, uint32_t))orig_input_disable_related)(map, id_ptr, flag);
}

static void hook_targeting_update_locks(uintptr_t self, uintptr_t pos_a, uintptr_t pos_b)
{
    typedef void (*fn)(uintptr_t, uintptr_t, uintptr_t);
    uintptr_t player, player_tgt;
    if (!combat_on()) { ((fn)orig_targeting_update_locks)(self, pos_a, pos_b); return; }
    local_player_targeting_10b0(&player, &player_tgt);
    if (self == 0 || player_tgt == 0 || self != player_tgt) { ((fn)orig_targeting_update_locks)(self, pos_a, pos_b); return; }
    w8(self + 0x15f0, 1);
    ((fn)orig_targeting_update_locks)(self, pos_a, pos_b);
    {
        uint8_t f2 = d8(self + 0x15f2), f3 = d8(self + 0x15f3);
        int keep_essential = (f2 | f3) != 0 && targeting_aims_at_essential_ped(player, self);
        w8(self + 0x15f0, 0); w8(self + 0x15f1, 0);
        if (!keep_essential) { w8(self + 0x15f2, 0); w8(self + 0x15f3, 0); }
    }
}
static uint8_t hook_is_target_in_no_combat_zone(uintptr_t attacker, uintptr_t target, uintptr_t pos)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t, uintptr_t))orig_is_target_in_no_combat_zone)(attacker, target, pos);
    if (!combat_on() || res == 0 || attacker == 0) return res;
    if (!is_local_player_id(d32(attacker + ENTITY_ID_OFF))) return res;
    if (target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && is_essential_ped(attacker, target)) return res;
    return 0;
}
static uint8_t hook_can_fire_at_entity(uintptr_t attacker, uintptr_t weapon_info, uintptr_t target)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t, uintptr_t))orig_can_fire_at_entity)(attacker, weapon_info, target);
    uint8_t ttype;
    if (!combat_on() || attacker == 0 || target == 0) return res;
    if (!is_local_player_id(d32(attacker + ENTITY_ID_OFF))) return res;
    ttype = d8(target + ENTITY_TYPE_OFF);
    if (ttype != ENTITY_TYPE_PED) { if (res == 0 && ttype != ENTITY_TYPE_VEHICLE) return 1; return res; }
    if (is_essential_ped(attacker, target)) return res;
    if (!is_ped_dead(d32(target + ENTITY_ID_OFF))) clear_npc_invincibility(target);
    return res != 0 ? res : 1;
}
static uint32_t hook_get_weapon_use_code(uintptr_t ped, uint8_t use_b, uint8_t no_shortcut, uintptr_t sel)
{
    uint32_t res = ((uint32_t (*)(uintptr_t, uint8_t, uint8_t, uintptr_t))orig_get_weapon_use_code)(ped, use_b, no_shortcut, sel);
    int bypass = 0;
    if (!combat_on() || res == 1 || ped == 0) return res;
    if (!is_local_player_id(d32(ped + ENTITY_ID_OFF))) return res;
    switch (res) {
    case 0x19: case 0x1f: case 0x21: case 0x23: bypass = 1; break;
    case 0x1a: { uintptr_t player, tgt; local_player_targeting_10b0(&player, &tgt); bypass = !targeting_aims_at_essential_ped(player, tgt); break; }
    default: break;
    }
    return bypass ? 1 : res;
}
static uint8_t hook_should_ignore_bullet_hit(uintptr_t target, uintptr_t attacker, uint32_t hit_type, uint8_t *out_skip)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t, uint32_t, uint8_t *))orig_should_ignore_bullet_hit)(target, attacker, hit_type, out_skip);
    uint8_t out_val;
    if (!combat_on() || target == 0 || attacker == 0) return res;
    if (!is_local_player_id(d32(attacker + ENTITY_ID_OFF))) return res;
    if (d8(target + ENTITY_TYPE_OFF) != ENTITY_TYPE_PED) return res;
    out_val = out_skip ? *out_skip : 0;
    if ((res != 0 || out_val != 0) && !is_essential_ped(attacker, target)) {
        if (out_skip) *out_skip = 0;
        return 0;
    }
    return res;
}
static void hook_health_data_set_invincible(uintptr_t hdata, uint8_t invincible)
{
    typedef void (*fn)(uintptr_t, uint8_t);
    if (combat_on() && invincible && hdata) {
        uintptr_t owner = dp(hdata + 0xd20);
        if (owner && d8(owner + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !lead_held(owner) && !is_essential_ped(0, owner)) {
            ((fn)orig_health_data_set_invincible)(hdata, 0);
            if (d8(hdata + 0x88) != 0) ((void (*)(uintptr_t))(g_base + HEALTH_DATA_UNLOCK_RESERVES_RVA))(hdata);
            return;
        }
    }
    ((fn)orig_health_data_set_invincible)(hdata, invincible);
}
static void hook_health_set_companion_invincible(uintptr_t hdata, uintptr_t hc, uint8_t invincible)
{
    typedef void (*fn)(uintptr_t, uintptr_t, uint8_t);
    if (combat_on() && invincible && hdata && hc) {
        uintptr_t owner = dp(hdata + 0xd20);
        if (owner && d8(owner + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !is_essential_ped(0, owner)) {
            uint32_t eid = d32(owner + ENTITY_ID_OFF);
            if (lead_held(owner)) { ((fn)orig_health_set_companion_invincible)(hdata, hc, invincible); return; }
            ((fn)orig_health_set_companion_invincible)(hdata, hc, 0);
            if (d8(hdata + 0x124) == 0 && !is_local_player_id(eid) && !lead_wants_alive(owner)) w8(hdata + 0x124, 1);
            if (lead_wants_alive(owner)) lead_keep_alive(owner);
            return;
        }
    }
    ((fn)orig_health_set_companion_invincible)(hdata, hc, invincible);
}
static void hook_set_companion_invincible(uint32_t slot, uint8_t vulnerable)
{
    typedef void (*fn)(uint32_t, uint8_t);
    if (!combat_on()) { ((fn)orig_set_companion_invincible)(slot, vulnerable); return; }
    if ((vulnerable & 1) == 0) {
        uintptr_t state = GFN(fn_p_u32, COMPANION_STATE_LOOKUP_RVA)(slot);
        if (state && d8(state + 0xcb) == 1) {
            uintptr_t entry = GFN(fn_p_u32, COMPANION_SLOT_LOOKUP_RVA)(slot);
            if (entry) {
                uintptr_t ped_ref = dp(entry + 0x38);
                uintptr_t ped = ((uintptr_t (*)(uintptr_t))(g_base + COMPANION_ENTRY_TO_PED_RVA))(ped_ref);
                if (ped && d8(ped + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !is_essential_ped(0, ped)) {
                    ((fn)orig_set_companion_invincible)(slot, 1);
                    return;
                }
            }
        }
    }
    ((fn)orig_set_companion_invincible)(slot, vulnerable);
}

static float lock_on_score_impl(void *orig, uintptr_t targeting, uintptr_t target, uintptr_t rec)
{
    if (combat_on() && target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        uint32_t tid = d32(target + ENTITY_ID_OFF);
        uintptr_t pf = GFN(fn_p_u32, GET_PED_FLAGS_COMP_RVA)(tid);
        if (pf) {
            uint8_t b79 = d8(pf + 0x79), b105 = d8(pf + 0x105);
            if (((b79 | b105) & 0x10) != 0) {
                uintptr_t player = targeting ? dp(targeting + 0x108) : 0;
                if (!is_ped_dead(tid) && !is_essential_ped(player, target)) {
                    w8(pf + 0x79, b79 & ~0x10); w8(pf + 0x105, b105 & ~0x10);
                }
            }
        }
    }
    return ((fn_score)orig)(targeting, target, rec);
}
static float hook_lock_on_score(uintptr_t a, uintptr_t b, uintptr_t c)      { return lock_on_score_impl(orig_lock_on_score, a, b, c); }
static float hook_lock_on_score_pool(uintptr_t a, uintptr_t b, uintptr_t c) { return lock_on_score_impl(orig_lock_on_score_pool, a, b, c); }
static float hook_lock_on_score_sec(uintptr_t a, uintptr_t b, uintptr_t c)  { return lock_on_score_impl(orig_lock_on_score_sec, a, b, c); }

static uint8_t hook_lock_on_is_threat(uint8_t consider, uintptr_t target, uintptr_t player)
{
    typedef uint8_t (*fn)(uint8_t, uintptr_t, uintptr_t);
    uint8_t res;
    void *prev;
    if (!combat_on() || g_tls_grade == TLS_OUT_OF_INDEXES) return ((fn)orig_lock_on_is_threat)(consider, target, player);
    prev = TlsGetValue(g_tls_grade);
    TlsSetValue(g_tls_grade, (LPVOID)1);
    res = ((fn)orig_lock_on_is_threat)(consider, target, player);
    TlsSetValue(g_tls_grade, prev);
    return res;
}
static uint8_t hook_grader_is_friendly_site(uintptr_t target, uintptr_t viewer, uint8_t a3, uint8_t a4, uint8_t a5, uint8_t a6)
{
    uint8_t res = GFN(fn_friendly, IS_FRIENDLY_REL_RVA)(target, viewer, a3, a4, a5, a6);
    if (!combat_on()) return res;
    if (res != 0 && in_lock_grade() && viewer && target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        uint32_t vid = d32(viewer + ENTITY_ID_OFF), tid = d32(target + ENTITY_ID_OFF);
        if (is_local_player_id(vid) && !is_ped_dead(tid) && !is_essential_ped(viewer, target)) return 0;
    }
    return res;
}
static uintptr_t hook_find_weapon_safety_blocked_target(uintptr_t targeting)
{
    typedef uintptr_t (*fn)(uintptr_t);
    uintptr_t target, player;
    uint8_t ttype;
    if (!combat_on()) return ((fn)orig_find_weapon_safety_blocked_target)(targeting);
    target = ((fn)orig_find_weapon_safety_blocked_target)(targeting);
    if (target == 0 || targeting == 0) return target;
    player = dp(targeting + 8);
    if (player == 0 || !is_local_player_id(d32(player + ENTITY_ID_OFF))) return target;
    ttype = d8(target + ENTITY_TYPE_OFF);
    if (ttype != ENTITY_TYPE_PED) { if (g_kill_story || g_kill_partner || ttype != ENTITY_TYPE_VEHICLE) return 0; return target; }
    if (!is_essential_ped(player, target)) return 0;
    return target;
}
static uint8_t hook_lock_on_friendly_filter(uintptr_t target)
{
    uint8_t res = ((uint8_t (*)(uintptr_t))orig_lock_on_friendly_filter)(target);
    uintptr_t player;
    if (!combat_on() || res != 0 || target == 0) return res;
    if (d8(target + ENTITY_TYPE_OFF) != ENTITY_TYPE_PED) return res;
    player = local_player_ped();
    if (target != player && !is_ped_dead(d32(target + ENTITY_ID_OFF)) && !is_essential_ped(player, target)) return 1;
    return res;
}
static uint8_t hook_gun_task_friendly_gate(uintptr_t task, uintptr_t ped)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t))orig_gun_task_friendly_gate)(task, ped);
    uintptr_t player, targeting, t80, target;
    if (!combat_on() || res == 0 || ped == 0) return res;
    if (!is_local_player_id(d32(ped + ENTITY_ID_OFF))) return res;
    local_player_targeting_10b0(&player, &targeting);
    if (targeting == 0 || d8(targeting + 0x15f0) != 0) return res;
    t80 = dp(targeting + 0xf80);
    target = t80 ? t80 : dp(targeting + 0x4e0);
    if (target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        if (!is_ped_dead(d32(target + ENTITY_ID_OFF)) && !is_essential_ped(ped, target)) return 0;
    }
    return res;
}
static uint8_t hook_can_fire_friendly_gate(uintptr_t ped)
{
    uint8_t res = ((uint8_t (*)(uintptr_t))orig_can_fire_friendly_gate)(ped);
    uintptr_t player, targeting, target;
    uint32_t ped_id;
    if (!combat_on() || res != 0 || ped == 0) return res;
    ped_id = d32(ped + ENTITY_ID_OFF);
    if (!is_local_player_id(ped_id)) return res;
    local_player_targeting_10b0(&player, &targeting);
    if (targeting == 0) return res;
    target = dp(targeting + 0x4e0);
    if (target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        if (!is_ped_dead(d32(target + ENTITY_ID_OFF)) && !is_essential_ped(ped, target)) {
            uint8_t pos[16] __attribute__((aligned(16)));
            memcpy(pos, (void *)(ped + 0x70), 16);
            if (((uint8_t (*)(const void *, uint32_t, uint32_t))(g_base + VOLUMELOCK_CHECK_BIT_RVA))(pos, ped_id, 5) == 0 &&
                ((uint8_t (*)(uintptr_t))(g_base + IS_TARGETING_BLOCKED_WRAPPER_RVA))(ped) == 0)
                return 1;
        }
    }
    return res;
}
static uint8_t hook_fire_aim_assist_is_friendly_site(uintptr_t player, uintptr_t target, uint8_t a3, uint8_t a4, uint8_t a5, uint8_t a6)
{
    uint8_t res = GFN(fn_friendly, IS_FRIENDLY_REL_RVA)(player, target, a3, a4, a5, a6);
    if (!combat_on() || res == 0 || player == 0 || target == 0) return res;
    if (d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        if (is_local_player_id(d32(player + ENTITY_ID_OFF)) && !is_ped_dead(d32(target + ENTITY_ID_OFF)) && !is_essential_ped(player, target)) return 0;
    }
    return res;
}
static void hook_set_companion_proofs(uintptr_t dmg_comp, uint8_t enable)
{
    typedef void (*fn)(uintptr_t, uint8_t);
    if (!combat_on()) { ((fn)orig_set_companion_proofs)(dmg_comp, enable); return; }
    if (enable && dmg_comp) {
        uintptr_t owner = dp(dmg_comp + 8) & ~(uintptr_t)0xf;
        if (owner && d8(owner + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && !is_essential_ped(0, owner)) { ((fn)orig_set_companion_proofs)(dmg_comp, 0); return; }
    }
    ((fn)orig_set_companion_proofs)(dmg_comp, enable);
}
static uint8_t hook_can_bullet_collide(uintptr_t entity)
{
    uint8_t res = ((uint8_t (*)(uintptr_t))orig_can_bullet_collide)(entity);
    if (!combat_on() || res != 0 || entity == 0) return res;
    if (d8(entity + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        uint32_t eid = d32(entity + ENTITY_ID_OFF), old[3];
        if (!is_ped_dead(eid) && !is_essential_ped(0, entity)) { clear_ped_proofs_and_bullet_flags(eid, old); return 1; }
    }
    return res;
}
typedef uint8_t (*fn_bullet_pred)(uintptr_t, uintptr_t, uintptr_t, float, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
static uint8_t hook_bullet_hit_predicate1(uintptr_t target, uintptr_t shooter, uintptr_t bullet_info, float radius,
                                          uintptr_t pos_ptr, uintptr_t bound_handle, uintptr_t material, uintptr_t ammo_info)
{
    fn_bullet_pred o = (fn_bullet_pred)orig_bullet_hit_predicate1;
    if (combat_on() && target && shooter && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && is_local_player_id(d32(shooter + ENTITY_ID_OFF))) {
        uint32_t tid = d32(target + ENTITY_ID_OFF), old[3];
        if (!is_ped_dead(tid) && !is_essential_ped(shooter, target)) clear_ped_proofs_and_bullet_flags(tid, old);
    }
    return o(target, shooter, bullet_info, radius, pos_ptr, bound_handle, material, ammo_info);
}
static uint8_t hook_can_bullet_damage_entity(uintptr_t bullet, uintptr_t hit, uint8_t check_ignore)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t, uint8_t))orig_can_bullet_damage_entity)(bullet, hit, check_ignore);
    uintptr_t target, shooter;
    uint32_t tid, old[3];
    float dmg;
    if (!combat_on() || bullet == 0 || hit == 0) return res;
    target = ((uintptr_t (*)(uint32_t))(g_base + RESOLVE_ENTITY_HANDLE_RVA))(d32(hit + 0x10));
    if (target == 0 || d8(target + ENTITY_TYPE_OFF) != ENTITY_TYPE_PED) return res;
    shooter = ((uintptr_t (*)(uint32_t))(g_base + RESOLVE_ENTITY_HANDLE_RVA))(d32(bullet + 0x2c));
    if (shooter == 0 || !is_local_player_id(d32(shooter + ENTITY_ID_OFF))) return res;
    tid = d32(target + ENTITY_ID_OFF);
    if (is_ped_dead(tid) || is_essential_ped(shooter, target)) return res;
    dmg = *(volatile float *)(bullet + 0x210);
    clear_ped_proofs_and_bullet_flags(tid, old);
    if (res == 0 && dmg > 0.0f) return 1;
    return res;
}
static uint8_t hook_can_entity_take_damage(uintptr_t entity, uintptr_t attacker, uintptr_t dmg_id, uint8_t a4, uint8_t a5, uintptr_t a6)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t, uintptr_t, uint8_t, uint8_t, uintptr_t))orig_can_entity_take_damage)(entity, attacker, dmg_id, a4, a5, a6);
    if (!combat_on() || res != 0 || entity == 0 || attacker == entity) return res;
    if (d8(entity + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
        int attacker_ok = attacker == 0 || is_local_player_id(d32(attacker + ENTITY_ID_OFF));
        if (attacker_ok && !is_ped_dead(d32(entity + ENTITY_ID_OFF)) && !is_essential_ped(attacker, entity)) { clear_npc_invincibility(entity); return 1; }
    }
    return res;
}
static void hook_weapon_damage_event_apply(uintptr_t dmg_info, uintptr_t a2, uintptr_t a3)
{
    typedef void (*fn)(uintptr_t, uintptr_t, uintptr_t);
    int tracked = 0;
    uintptr_t target = 0;
    uint32_t tid = 0;
    if (combat_on() && dmg_info) {
        uintptr_t t = dp(dmg_info + 0x228), a48 = dp(dmg_info + 0x48);
        uintptr_t attacker = a48 ? a48 : dp(dmg_info + 0x40);
        if (t && attacker && d8(t + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
            uint32_t aid = d32(attacker + ENTITY_ID_OFF), id = d32(t + ENTITY_ID_OFF);
            if (is_local_player_id(aid) && !is_ped_dead(id) && !is_essential_ped(attacker, t)) {
                clear_npc_invincibility(t);
                tracked = 1; target = t; tid = id;
            }
        }
    }
    ((fn)orig_weapon_damage_event_apply)(dmg_info, a2, a3);
    if (tracked) {
        uintptr_t hc = GFN(fn_p_u32, GET_HEALTH_COMP_RVA)(tid), hdata = 0, dmg;
        uint8_t inv89 = 0xff, inv88 = 0xff, can_die = 0xff;
        uint32_t post_f10 = 0;
        if (hc) { hdata = dp(hc + 0x20); if (hdata) { inv89 = d8(hdata + 0x89); inv88 = d8(hdata + 0x88); can_die = d8(hdata + 0x124); } }
        dmg = GFN(fn_p_u32, GET_DAMAGE_PROOFS_COMP_RVA)(tid);
        if (dmg) post_f10 = d32(dmg + 0x10);
        if ((post_f10 & CLEARABLE_PROOF_BITS) != 0 || inv89 == 1 || inv88 == 1 || can_die == 0) clear_npc_invincibility(target);
    }
}
static uint8_t hook_is_targeting_blocked(uintptr_t ped, uint32_t weapon_slot)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uint32_t))orig_is_targeting_blocked)(ped, weapon_slot);
    uintptr_t player, targeting;
    if (!combat_on() || res == 0 || ped == 0) return res;
    if (!is_local_player_id(d32(ped + ENTITY_ID_OFF))) return res;
    local_player_targeting_10b0(&player, &targeting);
    if (targeting_aims_at_essential_ped(ped, targeting)) return res;
    if (targeting) {
        if (d8(targeting + 0x15f0) != 0) w8(targeting + 0x15f0, 0);
        if (d8(targeting + 0x15f2) != 0) w8(targeting + 0x15f2, 0);
        if (d8(targeting + 0x15f3) != 0) w8(targeting + 0x15f3, 0);
    }
    return 0;
}
static uint8_t hook_can_fire_weapon(uintptr_t ctx, uint32_t case_id)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uint32_t))orig_can_fire_weapon)(ctx, case_id);
    uintptr_t shooter, target;
    int target_is_essential;
    if (!combat_on() || res == 0 || ctx == 0) return res;
    shooter = dp(ctx);
    if (shooter == 0 || !is_local_player_id(d32(shooter + ENTITY_ID_OFF))) return res;
    target = dp(ctx + 0x68);
    if (target && d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) target_is_essential = is_essential_ped(shooter, target);
    else { uintptr_t player, targeting; local_player_targeting_10b0(&player, &targeting); target_is_essential = targeting_aims_at_essential_ped(shooter, targeting); }
    if (target_is_essential) return res;
    switch (case_id) { case 0x04: case 0x05: case 0x06: case 0x07: case 0x0d: return 0; default: return res; }
}
static uint8_t hook_can_fire_at_vehicle(uintptr_t attacker, uintptr_t vehicle, uintptr_t weapon_info)
{
    uint8_t res = ((uint8_t (*)(uintptr_t, uintptr_t, uintptr_t))orig_can_fire_at_vehicle)(attacker, vehicle, weapon_info);
    if (!combat_on() || res != 0 || attacker == 0 || vehicle == 0) return res;
    if (!is_local_player_id(d32(attacker + ENTITY_ID_OFF))) return res;
    if (g_kill_story || g_kill_partner || g_kill_allies) return 1;
    return res;
}
static void hook_apply_health_config(uintptr_t entity, uintptr_t health_cfg, uint8_t reset)
{
    uint32_t eid;
    ((void (*)(uintptr_t, uintptr_t, uint8_t))orig_apply_health_config)(entity, health_cfg, reset);
    if (!combat_on() || entity == 0) return;
    if (d8(entity + ENTITY_TYPE_OFF) != ENTITY_TYPE_PED) return;
    eid = d32(entity + ENTITY_ID_OFF);
    if (is_local_player_id(eid) || is_essential_ped(0, entity)) return;
    clear_npc_invincibility(entity);
}
static void hook_set_entity_proof_bit(uintptr_t dmg_comp, uint32_t bit_index, uint8_t enable)
{
    typedef void (*fn)(uintptr_t, uint32_t, uint8_t);
    if (!combat_on() || enable == 0 || dmg_comp == 0 || bit_index >= 32 || ((1u << bit_index) & CLEARABLE_PROOF_BITS) == 0) {
        ((fn)orig_set_entity_proof_bit)(dmg_comp, bit_index, enable); return;
    }
    {
        uintptr_t owner = dp(dmg_comp + 8) & ~(uintptr_t)0xf;
        if (owner && d8(owner + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED) {
            uint32_t eid = d32(owner + ENTITY_ID_OFF);
            if (!is_local_player_id(eid) && !is_essential_ped(0, owner)) { ((fn)orig_set_entity_proof_bit)(dmg_comp, bit_index, 0); return; }
        }
    }
    ((fn)orig_set_entity_proof_bit)(dmg_comp, bit_index, enable);
}
static uint8_t aim_site(uintptr_t player, uintptr_t target, uint8_t a3, uint8_t a4, uint8_t a5, uint8_t a6)
{
    uint8_t res = GFN(fn_friendly, IS_FRIENDLY_REL_RVA)(player, target, a3, a4, a5, a6);
    if (!combat_on() || res == 0 || player == 0 || target == 0 || target == player) return res;
    if (d8(target + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && is_local_player_id(d32(player + ENTITY_ID_OFF)) && !is_essential_ped(player, target)) return 0;
    return res;
}
#define AIMSITE(n) static uint8_t hook_aim_friendly_site_##n(uintptr_t p, uintptr_t t, uint8_t a3, uint8_t a4, uint8_t a5, uint8_t a6) { return aim_site(p, t, a3, a4, a5, a6); }
AIMSITE(0) AIMSITE(1) AIMSITE(2) AIMSITE(3) AIMSITE(4) AIMSITE(5) AIMSITE(6) AIMSITE(7) AIMSITE(8)

/* ====================================================================================================
 * Call-site redirects (9 aim sites + grader + fire-aim-assist), settings, plugin entry
 * ================================================================================================== */
typedef struct { const char *name; uint32_t rva; uint8_t old[5]; void *hook; uintptr_t site, relay; int32_t new_rel, old_rel; int ready, applied; } csdef;
#define XCS(n, r, b0, b1, b2, b3, b4, h) { n, r, {b0, b1, b2, b3, b4}, (void *)(h), 0, 0, 0, 0, 0, 0 },
static csdef g_cs[] = { FC_CALLSITE_TABLE(XCS) };
#define NCS ((int)(sizeof g_cs / sizeof g_cs[0]))

static BOOL callsite_prepare(csdef *c)
{
    uint8_t cur[5], code[SLOT];
    uintptr_t page; int pi = -1, i; DWORD old;
    int64_t jump;
    c->ready = 0; c->site = g_base + c->rva;
    if (!rdm(c->site, cur, 5)) { rlog(VISE_LOG_WARN, "call site %s: not readable", c->name); return FALSE; }
    if (memcmp(cur, c->old, 5) != 0 || cur[0] != 0xE8) {
        rlog(VISE_LOG_WARN, "call site %s (+0x%x): bytes differ (%02x %02x %02x %02x %02x) - skipped", c->name, c->rva, cur[0], cur[1], cur[2], cur[3], cur[4]);
        return FALSE;
    }
    for (i = 0; i < g_pool_n; i++) {
        uintptr_t d = g_pool[i].page > c->site ? g_pool[i].page - c->site : c->site - g_pool[i].page;
        if (d <= REACH && g_pool[i].used + SLOT <= PAGE_SZ) { pi = i; break; }
    }
    if (pi < 0) {
        if (g_pool_n >= 16) { rlog(VISE_LOG_WARN, "call site %s: pool full", c->name); return FALSE; }
        page = alloc_near(c->site);
        if (!page) { rlog(VISE_LOG_WARN, "call site %s: no memory near the site", c->name); return FALSE; }
        g_pool[g_pool_n].page = page; g_pool[g_pool_n].used = 0; pi = g_pool_n++;
    }
    c->relay = g_pool[pi].page + g_pool[pi].used;
    memset(code, 0xCC, sizeof code);
    code[0] = 0xFF; code[1] = 0x25; memset(code + 2, 0, 4);
    { uint64_t v = (uint64_t)(uintptr_t)c->hook; memcpy(code + 6, &v, 8); }
    jump = (int64_t)c->relay - (int64_t)(c->site + 5);
    if (jump > INT32_MAX || jump < INT32_MIN) { rlog(VISE_LOG_WARN, "call site %s: relay out of reach", c->name); return FALSE; }
    c->new_rel = (int32_t)jump; memcpy(&c->old_rel, cur + 1, 4);
    if (!VirtualProtect((LPVOID)g_pool[pi].page, PAGE_SZ, PAGE_EXECUTE_READWRITE, &old)) return FALSE;
    memcpy((void *)c->relay, code, SLOT);
    VirtualProtect((LPVOID)g_pool[pi].page, PAGE_SZ, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)c->relay, SLOT);
    g_pool[pi].used += SLOT;
    c->ready = 1;
    return TRUE;
}
/* write the rel32 of every prepared site (to_new=1) or restore it (to_new=0) while other threads are paused */
static BOOL callsites_commit(int to_new)
{
    int attempt;
    for (attempt = 0; attempt < 40; attempt++) {
        HANDLE th[2048];
        int nt = suspend_others(th, 2048), i, bad = 0;
        if (nt < 0) { Sleep(25); continue; }
        for (i = 0; i < NCS && !bad; i++) if (g_cs[i].ready && any_rip_in(th, nt, g_cs[i].site, g_cs[i].site + 5)) bad = 1;
        if (!bad) for (i = 0; i < NCS; i++) {
            csdef *c = &g_cs[i];
            DWORD old; int32_t rel;
            if (!c->ready || c->applied == to_new) continue;
            rel = to_new ? c->new_rel : c->old_rel;
            if (VirtualProtect((LPVOID)(c->site + 1), 4, PAGE_EXECUTE_READWRITE, &old)) {
                memcpy((void *)(c->site + 1), &rel, 4);
                VirtualProtect((LPVOID)(c->site + 1), 4, old, &old);
                FlushInstructionCache(GetCurrentProcess(), (LPCVOID)(c->site + 1), 4);
                c->applied = to_new;
            }
        }
        resume_all(th, nt);
        if (!bad) return TRUE;
        Sleep(20);
    }
    return FALSE;
}

/* ---- hooks via VISE ----------------------------------------------------------------------------- */
typedef struct { const char *name; uint32_t rva; const uint8_t *e; uint32_t len; void *hook; void **orig; vise_handle_t h; int ok; } hookent;
#define XH(n, r, e, h, o) { n, r, e, (uint32_t)sizeof(e), (void *)(h), (void **)&(o), {0, 0}, 0 },
static hookent g_h[] = { FC_HOOK_TABLE(XH) };
#define NH  ((int)(sizeof g_h / sizeof g_h[0]))


/* ---- settings ----------------------------------------------------------------------------------- */
enum { S_FREE_COMBAT, S_ALWAYS, S_KEEP_AREAS, S_KILL_STORY, S_KILL_PARTNER, S_KILL_ALLIES, S_NO_WASTED, S_DEATH_SWITCH, S_DEATH_SLOWMO, S_DEATH_FREECAM, S_DEATH_TRACE, S_N };
static const struct { const wchar_t *key; const char *label; const char *help; int def; volatile LONG *flag; int invert; } k_set[S_N] = {
    { L"free_combat",          "Free combat (weapons everywhere)",
      "Guns, aiming and firing work everywhere, missions included: no-weapon areas, calm/safe zones, mission firing blocks, "
      "disabled combat controls and 'friendly' aim gates are lifted. Ordinary NPCs can be hurt.", 1, &g_free_combat, 0 },
    { L"weapons_always",       "Weapons at all times",
      "With free combat on: the weapon wheel and firing are never greyed out or blocked - missions, soft cutscenes and "
      "scripted scenes included (every block reason except being dead). Turn off if a scene breaks.", 1, &g_weapons_always, 0 },
    { L"keep_area_locks",      "Keep no-weapon zones",
      "With free combat on: still respect the game's area / zone weapon locks (everything else stays free).", 0, &g_lift_calm_zones, 1 },
    { L"kill_story",           "Kill important / story NPCs",
      "With free combat on: story characters, companions and characters the game made invincible for a mission can be "
      "targeted, hurt and killed. Missions may fail when they die.", 1, &g_kill_story_v, 0 },
    { L"kill_partner",         "Partner friendly fire",
      "With free combat on: the other lead (Jason when you play Lucia, Lucia when you play Jason) can be targeted, hurt and killed.", 1, &g_kill_partner_v, 0 },
    { L"kill_allies",          "Kill mission allies",
      "With free combat on: allies fighting on your side in a mission can be targeted and hurt.", 1, &g_kill_allies_v, 0 },
    { L"no_wasted",            "Disable Wasted screen / respawn",
      "No red screen, no Wasted, no respawn when one lead dies: the one who died goes down, bleeds out and stays a body "
      "(you can pick it up); you carry on as the other. You can't switch to the dead one. Off = the game's normal Wasted.", 1, &g_no_wasted, 0 },
    { L"death_switch",         "When you die: switch to partner",
      "With Wasted disabled: when you are killed and the other lead is alive, you become them and the one you played dies.", 1, &g_death_switch, 0 },
    { L"death_slowmo",         "Slow-motion death camera",
      "A short slow-motion camera on the lead who was killed as they go down, then back to the one you now play.", 1, &g_death_slowmo, 0 },
    { L"death_freecam",        "Both down: free camera, A / X for Wasted",
      "When nobody is left to switch to: a free camera (move / look sticks, sprint to fly faster) until you press A / X "
      "(Jump, or Space); then the game's own Wasted screen, fade and respawn play as normal.", 1, &g_death_freecam, 0 },
    { L"death_trace",          "Record a death trace (for fixing)",
      "When a lead dies, writes the game-script calls of the next seconds to plugins\\ouroboros-death-trace.log. "
      "Send it if Wasted still shows up.", 1, &g_death_trace, 0 },
};
static wchar_t g_ini_sec[] = L"ClassicCombat";

static int ini_value(int i)
{
    int v = (int)GetPrivateProfileIntW(g_ini_sec, k_set[i].key, -1, g_ini);
    if (v < 0 && (i == S_KILL_STORY || i == S_KILL_PARTNER))       /* settings of the older versions */
        v = (int)GetPrivateProfileIntW(g_ini_sec, L"kill_essential", -1, g_ini);
    if (v < 0) v = k_set[i].def;
    return v != 0;
}
static void load_settings(int first)
{
    int i;
    for (i = 0; i < S_N; i++) {
        int v = ini_value(i);
        LONG want = k_set[i].invert ? !v : v;
        if (first || *k_set[i].flag != want) rlog(VISE_LOG_INFO, "setting: %ls = %d", k_set[i].key, v);
        InterlockedExchange(k_set[i].flag, want);
    }
}
static void write_default_ini(void)
{
    int i; wchar_t v[4];
    for (i = 0; i < S_N; i++) {
        if ((int)GetPrivateProfileIntW(g_ini_sec, k_set[i].key, -1, g_ini) >= 0) continue;
        _snwprintf(v, 4, L"%d", ini_value(i));
        WritePrivateProfileStringW(g_ini_sec, k_set[i].key, v, g_ini);
    }
}

/* ---- vise-menu.asi extension ABI 1.2 --------------------------------------------------------------- */
typedef uint64_t vme_h;
typedef void (VISE_CALL *vme_action_fn)(void *user);
typedef void (VISE_CALL *vme_toggle_fn)(void *user, int32_t enabled);
typedef void (VISE_CALL *vme_int_fn)(void *user, int32_t value);
typedef void (VISE_CALL *vme_float_fn)(void *user, float value);
typedef struct {
    uint32_t size; uint16_t abi_major; uint16_t abi_minor;
    vise_status_t (VISE_CALL *register_submenu)(const char *, const char *, const char *, vme_h *);
    vise_status_t (VISE_CALL *unregister_submenu)(vme_h);
    vise_status_t (VISE_CALL *register_action)(const char *, const char *, const char *, vme_action_fn, void *, vme_h *);
    vise_status_t (VISE_CALL *register_toggle)(const char *, const char *, const char *, int32_t, vme_toggle_fn, void *, vme_h *);
    vise_status_t (VISE_CALL *unregister_item)(vme_h);
    vise_status_t (VISE_CALL *set_toggle_state)(vme_h, int32_t);
    int32_t (VISE_CALL *is_menu_open)(void);
    vise_status_t (VISE_CALL *register_int)(const char *, const char *, const char *, int32_t, int32_t, int32_t, int32_t, vme_int_fn, void *, vme_h *);
    vise_status_t (VISE_CALL *register_float)(const char *, const char *, const char *, float, float, float, float, vme_float_fn, void *, vme_h *);
    vise_status_t (VISE_CALL *register_list)(const char *, const char *, const char *, const char *const *, uint32_t, int32_t, vme_int_fn, void *, vme_h *);
    vise_status_t (VISE_CALL *register_header)(const char *, const char *, vme_h *);
    vise_status_t (VISE_CALL *set_int)(vme_h, int32_t);
    vise_status_t (VISE_CALL *set_float)(vme_h, float);
    vise_status_t (VISE_CALL *set_list_index)(vme_h, int32_t);
    vise_status_t (VISE_CALL *register_info)(const char *, const char *, const char *, vme_h *);
    vise_status_t (VISE_CALL *set_info_text)(vme_h, const char *);
    vise_status_t (VISE_CALL *set_label)(vme_h, const char *);
    vise_status_t (VISE_CALL *set_description)(vme_h, const char *);
    vise_status_t (VISE_CALL *set_visible)(vme_h, int32_t);
} vme_t;
typedef const vme_t *(VISE_CALL *vme_get_fn)(void);
#define VME_HAS(e, f) ((e)->size >= offsetof(vme_t, f) + sizeof((e)->f) && (e)->f)
static int g_menu_mounted, g_menu_tries;
static HMODULE g_menu_mod;
static vme_h g_status_row;
static char g_status[256] = "starting";

static const vme_t *menu_ext(void)
{
    HMODULE m = GetModuleHandleW(L"vise-menu.asi");
    vme_get_fn get; const vme_t *e;
    if (!m) return NULL;
    get = (vme_get_fn)(void *)GetProcAddress(m, "vise_menu_get_ext_v1");
    if (!get || !(e = get())) return NULL;
    if (e->abi_major != 1 || e->size < offsetof(vme_t, is_menu_open) || !e->register_submenu || !e->register_toggle) return NULL;
    return e;
}
/* overlay thread: only the ini is written; the tick reads it within a second */
static void VISE_CALL cb_toggle(void *u, int32_t on)
{
    int i = (int)(intptr_t)u;
    if (i < 0 || i >= S_N) return;
    WritePrivateProfileStringW(g_ini_sec, k_set[i].key, on ? L"1" : L"0", g_ini);
}
static void mount_menu(void)
{
    const vme_t *e; vme_h h = 0, x; int i, n, ok = 0;
    if (g_menu_mounted) return;
    e = menu_ext();
    if (!e) { if (++g_menu_tries == 30) rlog(VISE_LOG_WARN, "vise-menu.asi not found; the switches are in %ls", g_ini); return; }
    if (e->register_submenu("ouroboros", "Ouroboros",
                            "Ouroboros: weapons and firing everywhere (missions included), and turn on the ones close to you. Changes apply within a second and are saved.", &h) != VISE_OK) return;
    g_menu_mounted = 1; g_menu_mod = GetModuleHandleW(L"vise-menu.asi");
    if (VME_HAS(e, register_info)) e->register_info("ouroboros", "Status", g_status, &g_status_row);
    for (n = 0; n < S_N; n++) {
        static const int order[S_N] = { S_NO_WASTED, S_DEATH_SWITCH, S_DEATH_SLOWMO, S_DEATH_FREECAM, S_DEATH_TRACE,
                                        S_FREE_COMBAT, S_ALWAYS, S_KEEP_AREAS, S_KILL_STORY, S_KILL_PARTNER, S_KILL_ALLIES };
        i = order[n];
        if (i == S_FREE_COMBAT && VME_HAS(e, register_header)) e->register_header("ouroboros", "Combat", &x);
        if (i == S_NO_WASTED && VME_HAS(e, register_header)) e->register_header("ouroboros", "Death / Wasted screen", &x);
        if (i == S_KILL_STORY && VME_HAS(e, register_header)) e->register_header("ouroboros", "Who can be killed (needs free combat)", &x);
        if (e->register_toggle("ouroboros", k_set[i].label, k_set[i].help, ini_value(i), cb_toggle, (void *)(intptr_t)i, &x) == VISE_OK) ok++;
    }
    rlog(VISE_LOG_INFO, "%d switches in the VISE menu: Extensions & Custom Menus > Ouroboros", ok);
}
static void refresh_status(void)
{
    const vme_t *e;
    if (!g_menu_mounted || !g_status_row) return;
    e = menu_ext();
    if (e && VME_HAS(e, set_info_text)) e->set_info_text(g_status_row, g_status);
}

/* ---- "No Wasted" native hooks -------------------------------------------------------------------------
 * The Wasted / mission-fail flow is run by the game's scripts. When the partner (the lead you are not playing)
 * is dead while you are alive, these script natives are answered as if the partner were still alive, the
 * "player is dead" state change is refused, and switching to a dead lead is refused. Calls made by Ouroboros
 * itself (g_self) and everything while you are really dead (g_death_suspend) pass through untouched. */
typedef struct { uint64_t *args; uint64_t *result; int32_t argc; int32_t pad; } ncx;
typedef void (*nh_fn)(ncx *);
#define ENTITY_RESOLVE_RVA 0x007BA630u
static volatile LONG g_self;
static volatile LONG g_pc_player, g_pc_partner, g_partner_dead;
static volatile LONG64 g_partner_pc_lo, g_partner_pc_hi;
static volatile LONG g_lies;
static void *o_n_dead, *o_n_dod, *o_n_fatal, *o_n_pcdead, *o_n_pcperm, *o_n_pcpermh, *o_n_pcalive, *o_n_stdead, *o_n_reason, *o_n_toped, *o_n_topc, *o_n_isplayerdead;
static uintptr_t resolve_handle(uint64_t lo, uint64_t hi)
{
    _Alignas(16) uint64_t h[2];
    h[0] = lo; h[1] = hi;
    if (!lo && !hi) return 0;
    return ((uintptr_t (*)(const void *))(g_base + ENTITY_RESOLVE_RVA))(h);
}
static int player_alive(void)
{
    uintptr_t p = local_player_ped();
    return p && !is_ped_dead(d32(p + ENTITY_ID_OFF));
}
static int lies_on(void) { return g_no_wasted && !g_death_suspend && !g_self && g_base && player_alive(); }
/* a dead protagonist other than the one you play */
static int is_dead_partner_ptr(uintptr_t p)
{
    uint32_t id;
    if (!p || d8(p + ENTITY_TYPE_OFF) != ENTITY_TYPE_PED) return 0;
    id = d32(p + ENTITY_ID_OFF);
    return !is_local_player_id(id) && is_protagonist_ped(p);
}
static int args_ok(ncx *c, int n) { return c && c->args && c->result && c->argc >= n; }
static void lie(int k, const char *what)
{
    InterlockedIncrement(&g_lies);
    log_once(91, k, "no-wasted: told the game scripts the dead partner is alive (%s) - no Wasted", what);
}
static void n_is_entity_dead(ncx *c)
{
    ((nh_fn)o_n_dead)(c);
    if (args_ok(c, 2) && (*c->result & 0xff) && lies_on() && is_dead_partner_ptr(resolve_handle(c->args[0], c->args[1]))) { *c->result = 0; lie(1, "IS_ENTITY_DEAD"); }
}
static void n_is_ped_dod(ncx *c)
{
    ((nh_fn)o_n_dod)(c);
    if (args_ok(c, 2) && (*c->result & 0xff) && lies_on() && is_dead_partner_ptr(resolve_handle(c->args[0], c->args[1]))) { *c->result = 0; lie(2, "IS_PED_DEAD_OR_DYING"); }
}
static void n_is_fatal(ncx *c)
{
    ((nh_fn)o_n_fatal)(c);
    if (args_ok(c, 2) && (*c->result & 0xff) && lies_on() && is_dead_partner_ptr(resolve_handle(c->args[0], c->args[1]))) { *c->result = 0; lie(3, "IS_PED_FATALLY_INJURED"); }
}
static int is_partner_pc(ncx *c)
{
    if (!g_partner_dead || !c->argc) return 0;
    if (g_pc_partner && (uint32_t)c->args[0] == (uint32_t)g_pc_partner) return 1;
    return c->argc >= 2 && (g_partner_pc_lo || g_partner_pc_hi) &&
           c->args[0] == (uint64_t)g_partner_pc_lo && c->args[1] == (uint64_t)g_partner_pc_hi;
}
static void n_pc_dead(ncx *c)
{
    ((nh_fn)o_n_pcdead)(c);
    if (args_ok(c, 1) && (*c->result & 0xff) && lies_on() && is_partner_pc(c)) { *c->result = 0; lie(4, "_IS_PERSISTENT_CHARACTER_DEAD"); }
}
static void n_pc_perm(ncx *c)
{
    ((nh_fn)o_n_pcperm)(c);
    if (args_ok(c, 1) && (*c->result & 0xff) && lies_on() && is_partner_pc(c)) { *c->result = 0; lie(5, "_IS_PERSISTENT_CHARACTER_PERMANENTLY_DEAD"); }
}
static void n_pc_permh(ncx *c)
{
    ((nh_fn)o_n_pcpermh)(c);
    if (args_ok(c, 1) && (*c->result & 0xff) && lies_on() && is_partner_pc(c)) { *c->result = 0; lie(6, "_IS_PERSISTENT_CHARACTER_PERMANENTLY_DEAD_BY_HASH"); }
}
static void n_pc_alive(ncx *c)
{
    ((nh_fn)o_n_pcalive)(c);
    if (args_ok(c, 1) && !(*c->result & 0xff) && lies_on() && is_partner_pc(c)) { *c->result = 1; lie(7, "_IS_ALIVE_PERSISTENT_CHARACTER"); }
}
static void n_state_dead(ncx *c)
{
    if (lies_on()) { log_once(92, 1, "no-wasted: refused PLAYER::_SET_PLAYER_STATE_DEAD while you are alive - no Wasted"); InterlockedIncrement(&g_lies); return; }
    ((nh_fn)o_n_stdead)(c);
}
static void n_reason(ncx *c)
{
    if (lies_on()) { log_once(92, 2, "no-wasted: refused PLAYER::_SET_GAMEPLAY_DEATH_ARREST_REASON while you are alive"); InterlockedIncrement(&g_lies); return; }
    ((nh_fn)o_n_reason)(c);
}
static void n_is_player_dead(ncx *c)
{
    ((nh_fn)o_n_isplayerdead)(c);
    if (args_ok(c, 1) && (*c->result & 0xff) && lies_on()) { *c->result = 0; lie(8, "IS_PLAYER_DEAD"); }
}
/* no switching to a body */
static void n_change_to_ped(ncx *c)
{
    if (!g_self && g_no_wasted && args_ok(c, 3)) {
        uintptr_t p = resolve_handle(c->args[1], c->args[2]);
        if (p && d8(p + ENTITY_TYPE_OFF) == ENTITY_TYPE_PED && is_ped_dead(d32(p + ENTITY_ID_OFF))) {
            *c->result = 0; log_once(93, 1, "no-wasted: refused switching to a dead lead"); return;
        }
    }
    ((nh_fn)o_n_toped)(c);
}
static void n_change_perschar(ncx *c)
{
    if (!g_self && g_no_wasted && args_ok(c, 1) && g_partner_dead && g_pc_partner && (uint32_t)c->args[0] == (uint32_t)g_pc_partner) {
        *c->result = 0; log_once(93, 2, "no-wasted: refused switching to the dead partner"); return;
    }
    ((nh_fn)o_n_topc)(c);
}

/* native handlers (binary-verified handler RVAs from the VISE 1.0.2.1 native map); hooked without a byte check */
#define XN(n, r, h, o) { n, r, NULL, 0, (void *)(h), (void **)&(o), {0, 0}, 0 },
static hookent g_nh[] = {
    XN("ENTITY::IS_ENTITY_DEAD", 0x03C0DDB0u, n_is_entity_dead, o_n_dead)
    XN("PED::IS_PED_DEAD_OR_DYING", 0x04BD0030u, n_is_ped_dod, o_n_dod)
    XN("PED::IS_PED_FATALLY_INJURED", 0x04BD0580u, n_is_fatal, o_n_fatal)
    XN("PERSCHAR::_IS_PERSISTENT_CHARACTER_DEAD", 0x04BD1E10u, n_pc_dead, o_n_pcdead)
    XN("PERSCHAR::_IS_PERSISTENT_CHARACTER_PERMANENTLY_DEAD", 0x04BD1F30u, n_pc_perm, o_n_pcperm)
    XN("PERSCHAR::_IS_PERSISTENT_CHARACTER_PERMANENTLY_DEAD_BY_HASH", 0x04BD1ED0u, n_pc_permh, o_n_pcpermh)
    XN("PERSCHAR::_IS_ALIVE_PERSISTENT_CHARACTER", 0x04BCF330u, n_pc_alive, o_n_pcalive)
    XN("PLAYER::_SET_PLAYER_STATE_DEAD", 0x03E90F70u, n_state_dead, o_n_stdead)
    XN("PLAYER::_SET_GAMEPLAY_DEATH_ARREST_REASON", 0x03E90730u, n_reason, o_n_reason)
    XN("PLAYER::IS_PLAYER_DEAD", 0x04503060u, n_is_player_dead, o_n_isplayerdead)
    XN("PLAYER::_CHANGE_PLAYER_TO_PED", 0x044FCEA0u, n_change_to_ped, o_n_toped)
    XN("PLAYER::_CHANGE_PLAYER_PERSCHAR_ASYNC", 0x044FCE20u, n_change_perschar, o_n_topc)
};
#define NNH ((int)(sizeof g_nh / sizeof g_nh[0]))
static int g_n_nh;

/* ---- for death.cpp ------------------------------------------------------------------------------ */
void oro_death_tick(const vise_host_api_v1 *host, double dt);
void oro_death_reset(void);
long oro_no_wasted_on(void)     { return g_no_wasted; }
long oro_death_switch_on(void)  { return g_death_switch; }
uintptr_t oro_partner_ptr(void) { return g_partner_seen; }
void oro_lead_guard(uintptr_t p, int on) { int i = lead_slot(p, on); if (i >= 0) { g_lead[i].guard = on; if (!on) g_lead[i].hit = 0; } }
int  oro_lead_hit_take(uintptr_t p) { int i = lead_slot(p, 0); if (i < 0 || !g_lead[i].hit) return 0; g_lead[i].hit = 0; return 1; }
void oro_lead_hold(uintptr_t p, int on) { int i = lead_slot(p, on); if (i >= 0) { g_lead[i].hold = on; g_lead[i].guard = 0; g_lead[i].hit = 0; } }
int  oro_lead_held(uintptr_t p) { return lead_held(p); }
void oro_lead_keep_alive(uintptr_t p)
{
    uint8_t t;
    if (!p || !rdm(p + ENTITY_TYPE_OFF, &t, 1) || t != ENTITY_TYPE_PED) return;    /* a stale pointer: skip */
    if (is_lead_entity(p)) lead_keep_alive(p);
}
void oro_lead_let_die(uintptr_t p) { lead_let_die(p); }
int  oro_ped_dying(uintptr_t p)
{
    uint32_t id;
    if (!p || !rdm(p + ENTITY_ID_OFF, &id, 4)) return 0;
    return is_ped_dead(id);
}
void oro_set_leads(uint32_t player_pc, uint32_t partner_pc, uint64_t partner_lo, uint64_t partner_hi, int partner_dead)
{
    InterlockedExchange(&g_pc_player, (LONG)player_pc); InterlockedExchange(&g_pc_partner, (LONG)partner_pc);
    InterlockedExchange64(&g_partner_pc_lo, (LONG64)partner_lo); InterlockedExchange64(&g_partner_pc_hi, (LONG64)partner_hi);
    InterlockedExchange(&g_partner_dead, partner_dead);
}
long oro_lies_count(void) { return g_lies; }
long oro_trace_on(void) { return g_death_trace; }
const wchar_t *oro_ini_path(void) { return g_ini; }
void oro_death_suspend(int on) { InterlockedExchange(&g_death_suspend, on); }
void oro_leads_release_all(void) { int i; for (i = 0; i < NLEAD; i++) if (g_lead[i].ptr) lead_let_die(g_lead[i].ptr); g_partner_seen = 0; }
long oro_death_slowmo_on(void)  { return g_death_slowmo; }
long oro_death_freecam_on(void) { return g_death_freecam; }
uintptr_t oro_player_ptr(void) { return local_player_ped(); }
static uintptr_t health_data_of(uintptr_t ped)
{
    uintptr_t hc, hd = 0; uint32_t id;
    if (!ped || !rdm(ped + ENTITY_ID_OFF, &id, 4)) return 0;
    hc = GFN(fn_p_u32, GET_HEALTH_COMP_RVA)(id);
    if (!hc || !rd_up(hc + 0x20, &hd)) return 0;
    return hd;
}
int oro_can_die_get(uintptr_t ped)
{
    uintptr_t hd = health_data_of(ped); uint8_t v;
    if (!hd || !rdm(hd + 0x124, &v, 1)) return -1;
    return v;
}
void oro_can_die_set(uintptr_t ped, int can_die)
{
    uintptr_t hd = health_data_of(ped); uint8_t v = can_die ? 1 : 0, cur;
    if (hd && rdm(hd + 0x124, &cur, 1) && cur != v) WriteProcessMemory(GetCurrentProcess(), (LPVOID)(hd + 0x124), &v, 1, NULL);
}
void oro_dlog(int level, const char *fmt, ...)
{
    char buf[220]; va_list ap;
    va_start(ap, fmt); _vsnprintf(buf, sizeof buf - 1, fmt, ap); va_end(ap);
    buf[sizeof buf - 1] = 0;
    rlog(level, "%s", buf);
}

/* ---- install ------------------------------------------------------------------------------------ */
static int g_installed, g_gave_up, g_n_ok, g_n_cs, g_combat_dup;
static vise_handle_t g_tick_h;

static int register_table(hookent *t, int n)
{
    int i, ok = 0; vise_status_t st;
    for (i = 0; i < n; i++) {
        vise_hook_desc_v1 d;
        memset(&d, 0, sizeof d);
        d.size = sizeof d; d.target_rva = t[i].rva; d.detour = t[i].hook; d.original = t[i].orig;
        d.expected = t[i].e; d.expected_len = t[i].len;
        st = g_host->register_hook(g_host->ctx, &d, &t[i].h);
        t[i].ok = st == VISE_OK;
        if (t[i].ok) ok++;
        else hlog(VISE_LOG_WARN, "no hook for %s (+0x%x): %s%s", t[i].name, t[i].rva, vise_status_name(st),
                  st == VISE_ERR_ALREADY_REGISTERED ? " (another plugin hooks it)" : st == VISE_ERR_NOT_FOUND ? " (its code differs: another mod changed it?)" : "");
    }
    return ok;
}
/* Registers everything. Returns 1 when finished (done or hopeless), 0 to retry on a later tick. */
static int try_install(void)
{
    const vise_host_api_v1 *host = g_host;
    int32_t has_hooks = 0; vise_target_image_info_v1 ti; int i;
    if (g_installed || g_gave_up) return 1;
    if (host->query_capability) host->query_capability(host->ctx, (vise_str_view_t){"hooks", 5}, &has_hooks);
    if (!has_hooks) { hlog(VISE_LOG_WARN, "this VISE has no function hooks - needs VISE 0.6.0 or newer; nothing was patched"); _snprintf(g_status, sizeof g_status, "off: needs VISE 0.6.0 or newer"); g_gave_up = 1; return 1; }
    memset(&ti, 0, sizeof ti); ti.size = sizeof ti;
    if (!host->target_image || host->target_image(host->ctx, &ti) != VISE_OK || !ti.base_address) return 0;
    g_base = (uintptr_t)ti.base_address;
    hlog(VISE_LOG_INFO, "game image %.*s at %p (%llu MB)", (int)ti.build.len, ti.build.data, (void *)g_base, (unsigned long long)(ti.image_size >> 20));
    if (GetModuleHandleW(L"vise-classic-combat.asi")) {
        hlog(VISE_LOG_ERROR, "vise-classic-combat.asi is still installed: this is the same mod renamed. Delete vise-classic-combat.asi; nothing was hooked twice.");
        _snprintf(g_status, sizeof g_status, "off: delete the old vise-classic-combat.asi (same mod)"); g_installed = 1; return 1;
    }
    g_n_ok = register_table(g_h, NH);
    g_n_nh = register_table(g_nh, NNH);
    hlog(VISE_LOG_INFO, "no-wasted script hooks placed: %d/%d", g_n_nh, NNH);
    g_n_cs = 0;
    for (i = 0; i < NCS; i++) if (callsite_prepare(&g_cs[i])) g_n_cs++;
    if (g_n_cs) callsites_commit(1);
    hlog(VISE_LOG_INFO, "hooks placed: %d/%d, call sites redirected: %d/%d, free_combat=%ld kill_story=%ld kill_partner=%ld kill_allies=%ld", g_n_ok, NH, g_n_cs, NCS, g_free_combat, g_kill_story_v, g_kill_partner_v, g_kill_allies_v);
    if (g_n_ok < NH || g_n_cs < NCS) hlog(VISE_LOG_WARN, "some hooks were skipped (see above); only the hooked parts work");
    _snprintf(g_status, sizeof g_status, "running | hooks %d/%d, call sites %d/%d", g_n_ok, NH, g_n_cs, NCS);
    apply_live_patches();
    g_installed = 1;
    return 1;
}

static double g_since, g_since_menu;
static void VISE_CALL on_tick(void *user, double dt)
{
    (void)user;
    g_since += dt; g_since_menu += dt;
    if (g_since_menu >= 0.5) {
        g_since_menu = 0.0;
        if (g_menu_mounted && GetModuleHandleW(L"vise-menu.asi") != g_menu_mod) { g_menu_mounted = 0; g_status_row = 0; }
        mount_menu();
        refresh_status();
    }
    if (g_installed && g_base) { InterlockedIncrement(&g_self); oro_death_tick(g_host, dt); InterlockedDecrement(&g_self); }      /* every tick: reacts within a frame or two */
    if (g_since < 1.0) return;
    g_since = 0.0;
    if (!g_installed) try_install();
    load_settings(0);
    if (g_installed) {
        if (!g_combat_dup) apply_live_patches();
    }
    flush_ring();
}

/* ---- VISE entry points (reload-safe: the module is pinned, and a reloaded copy hands over to it) ---- */
static const char k_name[] = "vise-ouroboros", k_ver[] = "2.4.0", k_author[] = "port of BBC Mods classic-mode (GPL-3.0-or-later)";
typedef vise_status_t (VISE_CALL *init_fn_t)(const vise_host_api_v1 *, vise_plugin_info_v1 *);
typedef void (VISE_CALL *shut_fn_t)(const vise_host_api_v1 *);
static HMODULE g_forward;
static int g_inited_once;

VISE_PLUGIN_ENTRY(const vise_host_api_v1 *host, vise_plugin_info_v1 *info)
{
    HMODULE self = NULL, pinned;
    wchar_t path[MAX_PATH], *slash, v[32];
    if (!host || !info) return VISE_ERR_INVALID_ARG;
    if (host->abi_major != VISE_ABI_MAJOR || host->abi_minor < 6 ||
        host->size < offsetof(vise_host_api_v1, unregister_hook) + sizeof(host->unregister_hook))
        return VISE_ERR_ABI_MISMATCH;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)on_tick, &self);
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)(void *)on_tick, &pinned);
    if (GetEnvironmentVariableW(L"VISE_OUROBOROS_HOST", v, 32)) {
        HMODULE m = (HMODULE)(uintptr_t)_wcstoui64(v, NULL, 16);
        if (m && m != self && GetModuleFileNameW(m, path, MAX_PATH)) {
            init_fn_t f = (init_fn_t)(void *)GetProcAddress(m, "vise_plugin_init");
            if (f) { g_forward = m; return f(host, info); }
        }
    }
    _snwprintf(v, 32, L"%llx", (unsigned long long)(uintptr_t)self);
    SetEnvironmentVariableW(L"VISE_OUROBOROS_HOST", v);
    if (g_host) return VISE_ERR_ALREADY_REGISTERED;
    info->size = sizeof *info; info->abi_major = VISE_ABI_MAJOR; info->abi_minor = 6;
    info->name.data = k_name;       info->name.len = sizeof k_name - 1;
    info->version.data = k_ver;     info->version.len = sizeof k_ver - 1;
    info->author.data = k_author;   info->author.len = sizeof k_author - 1;
    g_host = host;
    if (!g_inited_once) {
        g_inited_once = 1;
        if (GetModuleFileNameW(self, path, MAX_PATH) && (slash = wcsrchr(path, L'\\')) != NULL) {
            *slash = 0; _snwprintf(g_ini, MAX_PATH, L"%ls\\vise-ouroboros.ini", path);
            { wchar_t old[MAX_PATH]; _snwprintf(old, MAX_PATH, L"%ls\\vise-classic-combat.ini", path);
              if (GetFileAttributesW(g_ini) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(old) != INVALID_FILE_ATTRIBUTES) CopyFileW(old, g_ini, TRUE); }
            write_default_ini();
        }
        InitializeCriticalSection(&g_unlocked_cs);
        InitializeCriticalSection(&g_input_cs);
        g_tls_grade = TlsAlloc();
    } else {
        /* reloaded: VISE took the hooks and the menu rows away; put them back */
        g_installed = 0; g_combat_dup = 0; g_menu_mounted = 0; g_status_row = 0; g_menu_tries = 0;
        hlog(VISE_LOG_INFO, "plugin reload: placing the hooks again");
    }
    load_settings(1);
    if (host->register_tick) host->register_tick(host->ctx, on_tick, NULL, &g_tick_h);
    try_install();
    flush_ring();
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1 *host)
{
    if (g_forward) {
        shut_fn_t f = (shut_fn_t)(void *)GetProcAddress(g_forward, "vise_plugin_shutdown");
        if (f) f(host);
        return;
    }
    if (host != g_host) return;
    oro_death_reset();                                 /* the game handles death again */
    InterlockedExchange(&g_free_combat, 0);            /* detours become pass-through */
    callsites_commit(0);                               /* put the original call targets back */
    { int i; for (i = 0; i < NCS; i++) g_cs[i].ready = 0; }
    if (g_nct_applied == 1) { swap_code(g_base + NO_COMBAT_TAG_CHECK_RVA, NO_COMBAT_OLD, NO_COMBAT_NEW, 7, FALSE); g_nct_applied = 0; }
    if (host->unregister_tick && g_tick_h.id) host->unregister_tick(host->ctx, g_tick_h);
    g_tick_h.id = 0;
    flush_ring();
    hlog(VISE_LOG_INFO, "shutdown");
    g_host = NULL;                                     /* this module stays loaded (pinned) */
}
