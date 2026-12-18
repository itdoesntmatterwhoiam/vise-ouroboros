/* Ouroboros death module against a simulated game (fake natives through a stand-in VISE host). */
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <bit>
#include "vise_game.hpp"
namespace N = vise::natives;
extern "C" void oro_death_tick(const vise_host_api_v1 *host, double dt);
static int fails;
#define CHECK(c, m) do { if (c) std::printf("  ok   %s\n", m); else { std::printf("  FAIL %s\n", m); fails++; } } while (0)

/* game: two leads, handles 1 (Lucia) and 2 (Jason) */
struct Ped { int hp = 200, mx = 200; bool dead = false, inv = false, frozen = false; int can_die = 1; bool hold = false, guard = false, hit = false; };
static Ped peds[3];
static int player = 1, switch_delay = 0, pending_to = 0;
static int changes, hints, cams_live; static float tscale = 1.0f; static bool jump_down;
static long no_wasted = 1, suspended = 0, lead_partner_dead = 0, lead_me = 0;
static Ped *P(uintptr_t p) { return (Ped *)p; }
extern "C" {
uintptr_t oro_player_ptr(void) { return (uintptr_t)&peds[player]; }
int oro_can_die_get(uintptr_t p) { return p ? P(p)->can_die : -1; }
void oro_dlog(int, const char *fmt, ...) { va_list ap; va_start(ap, fmt); std::printf("    [log] "); std::vprintf(fmt, ap); std::printf("\n"); va_end(ap); }
long oro_no_wasted_on(void) { return no_wasted; }
long oro_death_switch_on(void) { return 1; }
long oro_death_slowmo_on(void) { return 1; }
long oro_death_freecam_on(void) { return 1; }
long oro_trace_on(void) { return 1; }
long oro_lies_count(void) { return 0; }
const wchar_t *oro_ini_path(void) { return L"x\\vise-ouroboros.ini"; }
void oro_lead_guard(uintptr_t p, int on) { P(p)->guard = on; if (!on) P(p)->hit = false; }
int  oro_lead_hit_take(uintptr_t p) { bool h = P(p)->hit; P(p)->hit = false; return h; }
void oro_lead_hold(uintptr_t p, int on) { P(p)->hold = on; P(p)->guard = false; P(p)->hit = false; }
void oro_lead_keep_alive(uintptr_t p) { if (!suspended) P(p)->can_die = 0; }
void oro_lead_let_die(uintptr_t p) { Ped *x = P(p); x->can_die = 1; x->hold = x->guard = x->hit = false; }
int  oro_ped_dying(uintptr_t p) { return P(p)->dead; }
void oro_death_suspend(int on) { suspended = on; }
void oro_leads_release_all(void) { for (auto &x : peds) { x.hold = x.guard = x.hit = false; x.can_die = 1; } }
void oro_set_leads(uint32_t me, uint32_t, uint64_t, uint64_t, int dead) { lead_me = me; lead_partner_dead = dead; }
}
/* the game's damage: only the player is held by Ouroboros' gate */
static void hit(int who, int dmg)
{
    Ped &p = peds[who];
    if (no_wasted && !suspended && who == player) { p.can_die = 0; if (p.hold) return; if (p.guard) { p.hit = true; return; } }
    if (p.inv) return;
    p.hp -= dmg;
    if (p.hp <= 0) { if (p.can_die) { p.hp = 0; p.dead = true; } else p.hp = 1; }
}
static int hid(const vise_native_ctx_v1 *c, int i = 0) { return (int)c->args[i]; }
static void ret_handle(vise_native_ctx_v1 *c, int h) { c->returns[0] = (uint64_t)h; c->returns[1] = h ? 0x77 : 0; c->return_count = 2; }
static void ret_u(vise_native_ctx_v1 *c, uint64_t v) { c->returns[0] = v; c->return_count = 1; }
static vise_status_t VISE_CALL inv(void *, uint64_t h, vise_native_ctx_v1 *c)
{
    if (h == N::PLAYER::PLAYER_PED_ID || h == N::PLAYER::GET_PLAYER_PED) {
        if (pending_to && --switch_delay <= 0) { player = pending_to; pending_to = 0; }
        ret_handle(c, player); return VISE_OK; }
    if (h == N::PLAYER::_GET_PARTNER_PED) { ret_handle(c, 3 - player); return VISE_OK; }
    if (h == N::ENTITY::DOES_ENTITY_EXIST) { ret_u(c, 1); return VISE_OK; }
    if (h == N::ENTITY::GET_ENTITY_HEALTH) { ret_u(c, (uint32_t)peds[hid(c)].hp); return VISE_OK; }
    if (h == N::ENTITY::GET_ENTITY_MAX_HEALTH) { ret_u(c, (uint32_t)peds[hid(c)].mx); return VISE_OK; }
    if (h == N::ENTITY::IS_ENTITY_DEAD) { ret_u(c, peds[hid(c)].dead); return VISE_OK; }
    if (h == N::ENTITY::SET_ENTITY_INVINCIBLE) { peds[hid(c)].inv = c->args[2] != 0; return VISE_OK; }
    if (h == N::ENTITY::FREEZE_ENTITY_POSITION) { peds[hid(c)].frozen = c->args[2] != 0; return VISE_OK; }
    if (h == N::ENTITY::SET_ENTITY_HEALTH) { Ped &p = peds[hid(c)]; int v = (int)c->args[2]; if (v <= 0 && p.can_die) { p.hp = 0; p.dead = true; } else if (v > 0) p.hp = v; return VISE_OK; }
    if (h == N::PLAYER::_CHANGE_PLAYER_TO_PED) { pending_to = (int)c->args[1]; switch_delay = 20; changes++; ret_u(c, 1); return VISE_OK; }
    if (h == N::MISC::SET_TIME_SCALE) { tscale = std::bit_cast<float>((uint32_t)c->args[0]); return VISE_OK; }
    if (h == N::CAMERA::CREATE_CAMERA) { cams_live++; ret_u(c, 55); return VISE_OK; }
    if (h == N::CAMERA::DESTROY_CAM) { cams_live--; return VISE_OK; }
    if (h == N::PAD::IS_CONTROL_PRESSED) { ret_u(c, (uint32_t)c->args[1] == 0xD9D0E1C0u && jump_down); return VISE_OK; }
    if (h == 0x56495345484E5431ull) { hints++; return VISE_OK; }
    ret_u(c, 0); c->returns[1] = 0; c->return_count = 2;   /* coords, camera setters etc. */
    return VISE_OK;
}
static vise_status_t VISE_CALL cap(void *, vise_str_view_t, int32_t *p) { *p = 1; return VISE_OK; }
static vise_host_api_v1 api;
static void ticks(int ms) { for (int t = 0; t < ms; t += 16) { oro_death_tick(&api, 0.016); Sleep(16); } }
/* the game's damage: health can't go under 1 while can-die is off */
static void lethal_hit(int who) { Ped &p = peds[who]; if (p.can_die) { p.hp = 0; p.dead = true; } else p.hp = 1; }

int main()
{
    api.size = sizeof api; api.abi_major = VISE_ABI_MAJOR; api.abi_minor = 7;
    api.query_capability = cap; api.invoke_native = inv;
    std::printf("1) alive: only the character you play is held\n");
    ticks(100);
    CHECK(peds[1].can_die == 0 && peds[2].can_die == 1, "player held, partner can die");
    std::printf("2) you (Lucia) shoot Jason dead\n");
    hit(2, 9999); ticks(100);
    CHECK(peds[2].dead && lead_partner_dead == 1, "he really dies (a body), and the script hooks are told he is the dead partner");
    CHECK(player == 1 && changes == 0, "you keep playing Lucia");
    std::printf("3) Lucia killed, Jason already dead: both dead\n");
    hit(1, 9999); ticks(900);
    CHECK(!peds[1].dead && cams_live == 1 && hints >= 1 && changes == 0, "free camera + A / X hint, no switch to the body");
    jump_down = true; ticks(100); jump_down = false; ticks(100);
    CHECK(peds[1].dead && suspended && cams_live == 0, "A / X: real death, the game's Wasted + respawn (script answers off)");
    std::printf("4) respawn\n");
    peds[1] = Ped(); peds[2] = Ped(); ticks(3300); ticks(100);
    CHECK(!suspended && peds[1].can_die == 0 && lead_partner_dead == 0, "back to normal");
    std::printf("5) Lucia killed while Jason is alive\n");
    hit(1, 9999); ticks(50);
    CHECK(!peds[1].dead && changes == 1, "she is held at the bottom and the switch is asked for at once");
    ticks(600);
    CHECK(player == 2, "now playing Jason");
    CHECK(peds[1].dead && !peds[1].inv && peds[1].can_die == 1, "Lucia really died: a body");
    CHECK(tscale < 0.5f && cams_live == 1, "slow-motion camera on her");
    ticks(2600);
    CHECK(tscale == 1.0f && cams_live == 0, "camera and time back to normal");
    CHECK(lead_partner_dead == 1 && peds[2].can_die == 0, "Jason held; Lucia is the dead partner for the script hooks");
    std::printf("6) Wasted screen switched back on\n");
    no_wasted = 0; ticks(100);
    CHECK(peds[2].can_die == 1 && lead_me == 0, "everything released");
    std::printf("\n%s (%d failed)\n", fails ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED", fails);
    return fails != 0;
}
