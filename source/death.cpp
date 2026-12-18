/* ====================================================================================================
 * Ouroboros 2.4: "Disable Wasted screen / respawn".
 *
 * One lead dies for real, the game is kept from turning that into Wasted:
 *
 *   you are killed, partner alive -> straight away you become the partner; the one you played is released and
 *                                    dies as an ordinary character (body on the ground, can be picked up), with
 *                                    an optional slow-motion camera on them as they go down.
 *   your partner is killed        -> they go down, bleed out and die the game's own way; no Wasted.
 *   both dead                     -> (optional) free camera + "press A / X (Jump)"; on the press you really die
 *                                    and the game's own Wasted screen, fade and respawn run normally.
 *
 * The character you are playing is held up by the game's companion "cannot die" state (vise-ouroboros.c), so a
 * lethal hit leaves them on the floor of the health bar: that is the moment this module switches. Everything the
 * game's scripts would do with a dead partner (Wasted, fail, switching to the body) is answered by the native
 * hooks in vise-ouroboros.c.
 * ================================================================================================== */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "vise_game.hpp"

namespace vg = vise::game;

extern "C" {
uintptr_t oro_player_ptr(void);
int  oro_can_die_get(uintptr_t ped);
void oro_dlog(int level, const char *fmt, ...);
long oro_no_wasted_on(void);
long oro_death_switch_on(void);
long oro_death_slowmo_on(void);
long oro_death_freecam_on(void);
long oro_trace_on(void);
long oro_lies_count(void);
const wchar_t *oro_ini_path(void);
void oro_lead_guard(uintptr_t p, int on);
int  oro_lead_hit_take(uintptr_t p);
void oro_lead_hold(uintptr_t p, int on);
void oro_lead_keep_alive(uintptr_t p);
void oro_lead_let_die(uintptr_t p);
int  oro_ped_dying(uintptr_t p);
void oro_death_suspend(int on);
void oro_leads_release_all(void);
void oro_set_leads(uint32_t player_pc, uint32_t partner_pc, uint64_t partner_lo, uint64_t partner_hi, int partner_dead);
void oro_death_tick(const vise_host_api_v1 *host, double dt);
void oro_death_reset(void);
}

namespace {
constexpr uint32_t kInputJump       = 0xD9D0E1C0u;   /* joaat("INPUT_JUMP"): A on Xbox, X on PlayStation, Space */
constexpr uint32_t kInputMenuAccept = 0x43DBF61Fu;   /* joaat("INPUT_GAME_MENU_ACCEPT") */
constexpr uint32_t kInputMoveLR     = 0x4D8FB4C1u;
constexpr uint32_t kInputMoveUD     = 0xFDA83190u;
constexpr uint32_t kInputLookLR     = 0xA987235Fu;
constexpr uint32_t kInputLookUD     = 0xD2047988u;
constexpr uint32_t kInputSprint     = 0x8FFC75D6u;
constexpr uint64_t kShowHint        = 0x56495345484E5431ull;   /* VISE::_SHOW_HINT */
constexpr int      kGuardPct        = 20;

/* ---- VISE core native tracer (vise_core.dll export), for the death trace ---------------------------- */
struct TraceEvent {
    uint64_t seq, timestamp_us, hash;
    uint32_t source, arg_count;
    uint64_t args[4], result;
    uint32_t is_unnamed;
    char name[96];
};
struct TracerApi {
    uint32_t size, version;
    void *ctx;
    uint32_t (VISE_CALL *is_enabled)(void *);
    void (VISE_CALL *set_enabled)(void *, uint32_t);
    void (VISE_CALL *set_flags)(void *, uint32_t, uint32_t, uint32_t, uint32_t);
    vise_status_t (VISE_CALL *add_allow)(void *, uint64_t);
    vise_status_t (VISE_CALL *add_block)(void *, uint64_t);
    void (VISE_CALL *clear_filters)(void *);
    void (VISE_CALL *clear_records)(void *);
    void (VISE_CALL *stats)(void *, void *);
    uint32_t (VISE_CALL *snapshot_recent)(void *, TraceEvent *, uint32_t);
    uint32_t (VISE_CALL *snapshot_summary)(void *, void *, uint32_t);
    vise_status_t (VISE_CALL *dump_to_file)(void *, const char *, uint32_t);
    void (VISE_CALL *record_event)(void *, const TraceEvent *);
};
struct Trace {
    TracerApi api{};
    bool have = false, tried = false, running = false, was_enabled = false;
    ULONGLONG stop_at = 0;
    char why[96] = {};
} T;
bool tracer_get()
{
    if (T.tried) return T.have;
    T.tried = true;
    HMODULE m = GetModuleHandleW(L"vise_core.dll");
    if (!m) return false;
    using get_fn = int (VISE_CALL *)(void *, uint32_t);
    auto get = reinterpret_cast<get_fn>(reinterpret_cast<void *>(GetProcAddress(m, "vise_core_get_native_tracer_bridge")));
    if (!get || !get(&T.api, sizeof T.api) || !T.api.set_enabled || !T.api.dump_to_file) return false;
    T.have = true;
    return true;
}
void trace_start(const char *why)
{
    if (!oro_trace_on() || T.running || !tracer_get()) return;
    T.was_enabled = T.api.is_enabled && T.api.is_enabled(T.api.ctx);
    if (!T.was_enabled) {
        if (T.api.clear_records) T.api.clear_records(T.api.ctx);
        if (T.api.set_flags) T.api.set_flags(T.api.ctx, 0, 1, 0, 0);
        T.api.set_enabled(T.api.ctx, 1);
    }
    T.running = true;
    T.stop_at = GetTickCount64() + 12000;
    std::snprintf(T.why, sizeof T.why, "%s", why);
    oro_dlog(2, "death: recording a trace of the game scripts for 12 s (%s)", why);
}
void trace_tick(ULONGLONG now)
{
    if (!T.running || now < T.stop_at) return;
    T.running = false;
    char path[MAX_PATH * 2] = {};
    const wchar_t *ini = oro_ini_path();
    if (ini && *ini) {
        WideCharToMultiByte(CP_UTF8, 0, ini, -1, path, sizeof path, nullptr, nullptr);
        char *slash = std::strrchr(path, '\\');
        if (slash) std::snprintf(slash + 1, sizeof path - size_t(slash + 1 - path), "ouroboros-death-trace.log");
    }
    const bool ok = path[0] && T.api.dump_to_file(T.api.ctx, path, 0) == VISE_OK;
    if (!T.was_enabled) T.api.set_enabled(T.api.ctx, 0);
    oro_dlog(2, "death: trace %s %s (%s, %ld answers given to the scripts so far)", ok ? "written to" : "could not be written to",
             path[0] ? path : "?", T.why, oro_lies_count());
}

enum class St { Idle, Switching, Freecam, LetDie };
struct State {
    St st = St::Idle;
    ULONGLONG t0 = 0, hint_at = 0, alive_since = 0, last_status = 0;
    int tries = 0;
    vise::NativeHandle fallen{}, partner{}, cam_on{};
    uintptr_t fallen_ptr = 0;
    ULONGLONG cam_until = 0;
    bool partner_was_dead = false;
    vg::Freecam cam{};
    vise::Vec3 pos{}, rot{};
    bool btn_was_down = true;
    bool was_on = false;
} S;

float vlen2(float x, float y) { return std::sqrt(x * x + y * y); }
vise::Vec3 look_rot(vise::Vec3 from, vise::Vec3 to)
{
    const float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    vise::Vec3 r{};
    r.x = std::atan2(dz, vlen2(dx, dy));
    r.z = std::atan2(-dx, dy);
    return r;
}
bool control_down(const vg::NativeInvoker &inv, uint32_t h)
{
    return inv.call<bool>(vise::natives::PAD::IS_CONTROL_PRESSED, int32_t(0), h);
}
float control_normal(const vg::NativeInvoker &inv, uint32_t h)
{
    const float v = inv.call<float>(vise::natives::PAD::GET_CONTROL_NORMAL, int32_t(0), h);
    return std::isfinite(v) ? v : 0.0f;
}
bool accept_pressed(const vg::NativeInvoker &inv)
{
    const bool down = control_down(inv, kInputJump) || control_down(inv, kInputMenuAccept) ||
                      (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
    const bool press = down && !S.btn_was_down;
    S.btn_was_down = down;
    return press;
}
void show_hint(const vg::NativeInvoker &inv, const char *title, const char *body, float secs)
{
    vise::NativeCall c{};
    (void)c.push_u64(uint64_t(uintptr_t(title)));
    (void)c.push_u64(uint64_t(uintptr_t(body)));
    (void)c.push_f32(secs);
    (void)c.push_u32(0u); (void)c.push_u32(0u); (void)c.push_u32(0u); (void)c.push_u32(0u);
    (void)inv.call_raw(kShowHint, c);
}
int floor_hp(int mx) { int f = mx / 50; return f < 1 ? 1 : f; }

bool went_down(vg::Entity &e, uintptr_t p, const char **why)
{
    const int hp = e.health(), mx = e.max_health();
    if (p && oro_lead_hit_take(p)) { *why = "the hit at low health"; return true; }
    if (e.is_entity_dead() || (p && oro_ped_dying(p))) { *why = "dead / dying"; return true; }
    if (mx > 0 && hp <= floor_hp(mx)) { *why = "health at the bottom"; return true; }
    if (p) oro_lead_guard(p, mx > 0 && hp * 100 <= mx * kGuardPct ? 1 : 0);
    return false;
}
bool ped_dead(const vg::NativeInvoker &inv, vise::NativeHandle h)
{
    if (!h.valid()) return true;
    vg::Entity e(inv, h);
    return !e.exists() || e.is_entity_dead();
}
bool partner_up(const vg::NativeInvoker &inv, vise::NativeHandle *out)
{
    vg::Protagonist pr(inv);
    const auto h = pr.get_partner_ped();
    if (!h.valid()) return false;
    vg::Entity e(inv, h);
    if (!e.exists() || e.is_entity_dead()) return false;
    const int hp = e.health(), mx = e.max_health();
    if (mx > 0 && hp <= floor_hp(mx)) return false;
    *out = h;
    return true;
}
void restore_time(const vg::NativeInvoker &inv) { vg::World w(inv); (void)w.set_time_scale(1.0f); }

/* tells vise-ouroboros.c who is who, for the script answers */
void publish_leads(const vg::NativeInvoker &inv)
{
    vg::Protagonist pr(inv);
    const uint32_t me = pr.get_character_hash(0);
    uint32_t other = pr.get_partner_character_hash();
    if (!other && me) other = me == vg::Protagonist::kPersCharJason ? vg::Protagonist::kPersCharLucia
                            : me == vg::Protagonist::kPersCharLucia ? vg::Protagonist::kPersCharJason : 0u;
    const auto ph = pr.get_partner_ped();
    const bool dead = ph.valid() && ped_dead(inv, ph);
    const auto pc = ph.valid() ? vg::PersChar(inv).from_ped(ph) : vise::NativeHandle{};
    oro_set_leads(me, other, pc.lo, pc.hi, dead ? 1 : 0);
    if (dead && !S.partner_was_dead) {
        oro_dlog(2, "death: your partner is dead - no Wasted: the game scripts are told they are alive, you can't switch to them");
        trace_start("the partner died");
    }
    if (!dead && S.partner_was_dead && ph.valid()) oro_dlog(2, "death: your partner is alive again (respawned or restored)");
    S.partner_was_dead = dead;
}

void death_cam_begin(const vg::NativeInvoker &inv, vise::NativeHandle on, ULONGLONG now)
{
    if (!oro_death_slowmo_on() || !on.valid()) return;
    vg::Entity e(inv, on);
    const vise::Vec3 p = e.coords();
    vise::Vec3 c = p; c.x += 2.2f; c.y -= 2.2f; c.z += 1.4f;
    if (S.cam.active()) (void)S.cam.end(false, 0);
    if (S.cam.begin(c, look_rot(c, p), 50.0f)) {
        S.cam_on = on; S.cam_until = now + 2200;
        vg::World(inv).set_time_scale(0.3f);
        oro_dlog(2, "death: slow-motion death camera");
    }
}
void death_cam_tick(const vg::NativeInvoker &inv, ULONGLONG now)
{
    if (!S.cam_until) return;
    if (now < S.cam_until && S.cam.active()) {
        vg::Entity f(inv, S.cam_on);
        const vise::Vec3 p = f.coords();
        vise::Vec3 c = p; c.x += 2.2f; c.y -= 2.2f; c.z += 1.2f;
        (void)S.cam.set_coord(c); (void)S.cam.set_rot_rad(look_rot(c, p));
        return;
    }
    if (S.cam.active()) (void)S.cam.end(true, 400);
    restore_time(inv);
    S.cam_until = 0;
}
/* the lead you were playing, now somebody else's partner: released to die as an ordinary character */
void kill_fallen(const vg::NativeInvoker &inv, ULONGLONG now)
{
    vg::Entity f(inv, S.fallen);
    if (S.fallen_ptr) oro_lead_let_die(S.fallen_ptr);
    (void)f.freeze_entity_position(false);
    (void)f.set_invincible(false);
    (void)f.set_health(0);
    oro_dlog(2, "death: the lead you were playing died (%s)", f.is_entity_dead() ? "dead" : "going down");
    trace_start("the lead you played died");
    death_cam_begin(inv, S.fallen, now);
}
void start_freecam(const vg::NativeInvoker &inv, ULONGLONG now, const char *why)
{
    if (S.cam.active()) (void)S.cam.end(false, 0);
    restore_time(inv); S.cam_until = 0;
    if (S.cam.begin_from_gameplay()) { vg::Camera cam(inv); S.pos = cam.coords(); S.rot = cam.cam_rot_rad(2); }
    else oro_dlog(3, "death: the free camera could not start (the A / X prompt still works)");
    S.st = St::Freecam; S.t0 = now; S.hint_at = 0; S.btn_was_down = true;
    oro_dlog(2, "death: %s - free camera, waiting for A / X (Jump)", why);
}
void begin_letdie(const vg::NativeInvoker &inv, vise::NativeHandle player, uintptr_t pp, const char *why)
{
    if (S.cam.active()) (void)S.cam.end(true, 500);
    restore_time(inv); S.cam_until = 0;
    oro_death_suspend(1);                           /* no holds, no script answers: the real death */
    oro_leads_release_all();
    if (pp) oro_lead_let_die(pp);
    vg::Entity e(inv, player);
    (void)e.freeze_entity_position(false);
    (void)e.set_invincible(false);
    (void)e.set_health(0);
    S.st = St::LetDie; S.t0 = GetTickCount64(); S.alive_since = 0;
    oro_dlog(2, "death: %s - the game's own Wasted screen and respawn now", why);
}
} // namespace

extern "C" void oro_death_reset(void)
{
    oro_leads_release_all();
    oro_death_suspend(0);
    oro_set_leads(0, 0, 0, 0, 0);
    if (T.running && T.have && !T.was_enabled) T.api.set_enabled(T.api.ctx, 0);
    T.running = false;
    S.st = St::Idle; S.was_on = false; S.cam_until = 0;
}

extern "C" void oro_death_tick(const vise_host_api_v1 *host, double dt)
{
    vg::NativeInvoker inv(host);
    if (!inv.ready()) return;
    if (!S.cam.active()) S.cam = vg::Freecam(inv);
    const bool on = oro_no_wasted_on() != 0;
    const ULONGLONG now = GetTickCount64();
    vg::Player pl(inv);
    const auto ph = pl.ped_handle();
    const uintptr_t pp = oro_player_ptr();
    if (dt <= 0.0 || dt > 0.5) dt = 0.016;
    trace_tick(now);

    if (!on) {
        if (S.was_on) {
            if (S.cam.active()) (void)S.cam.end(false, 0);
            restore_time(inv);
            oro_leads_release_all();
            oro_death_suspend(0);
            oro_set_leads(0, 0, 0, 0, 0);
            S.st = St::Idle; S.was_on = false; S.cam_until = 0;
            oro_dlog(2, "death: Wasted screen enabled again - the game handles death normally");
        }
        return;
    }
    if (!S.was_on) {
        S.was_on = true;
        oro_dlog(2, "death: Wasted screen disabled (switch=%ld slowmo=%ld freecam=%ld trace=%ld)",
                 oro_death_switch_on(), oro_death_slowmo_on(), oro_death_freecam_on(), oro_trace_on());
    }
    if (S.st != St::LetDie) publish_leads(inv);
    death_cam_tick(inv, now);

    switch (S.st) {
    case St::Idle: {
        if (!ph.valid() || !pp) return;
        oro_lead_keep_alive(pp);
        if (now - S.last_status > 30000) {
            S.last_status = now;
            oro_dlog(2, "death: watching (player can-die=%d, %ld script answers so far)", oro_can_die_get(pp), oro_lies_count());
        }
        vg::Entity e(inv, ph);
        const char *why = nullptr;
        if (!went_down(e, pp, &why)) return;
        oro_dlog(2, "death: you were killed (%s, health %d of %d, can-die=%d)", why, e.health(), e.max_health(), oro_can_die_get(pp));
        oro_lead_hold(pp, 1);
        (void)e.set_invincible(true);
        S.fallen = ph; S.fallen_ptr = pp; S.tries = 0;
        vise::NativeHandle partner{};
        if (oro_death_switch_on() && partner_up(inv, &partner)) {
            S.partner = partner;
            vg::Protagonist pr(inv);
            const bool sent = pr.change_player_to_ped(0, partner, false, false, false);
            oro_dlog(sent ? 2 : 3, "death: switch to the partner %s", sent ? "requested" : "was refused by the game");
            S.st = St::Switching; S.t0 = now; S.tries = 1;
            return;
        }
        trace_start("you were killed with nobody to switch to");
        if (oro_death_freecam_on()) { (void)e.freeze_entity_position(true); start_freecam(inv, now, "nobody left to switch to"); return; }
        begin_letdie(inv, ph, pp, "nobody left to switch to");
        return;
    }
    case St::Switching: {
        if (ph.valid() && !(ph == S.fallen) && pp && pp != S.fallen_ptr) {
            oro_dlog(2, "death: now playing as the partner");
            kill_fallen(inv, now);
            S.st = St::Idle;
            return;
        }
        if (now - S.t0 > 1200 && S.tries < 3) {
            vise::NativeHandle again{};
            if (partner_up(inv, &again)) {
                vg::Protagonist pr(inv);
                const bool sent = pr.change_player_to_ped(0, again, false, false, false);
                oro_dlog(3, "death: the switch has not happened yet - asking again (%d, %s)", S.tries + 1, sent ? "requested" : "refused");
            }
            S.tries++; S.t0 = now;
            return;
        }
        if (S.tries >= 3 && now - S.t0 > 1200) {
            oro_dlog(3, "death: the game did not switch to the partner - treating it as both dead");
            if (oro_death_freecam_on()) { start_freecam(inv, now, "the switch failed"); return; }
            begin_letdie(inv, S.fallen, S.fallen_ptr, "the switch to the partner failed");
        }
        return;
    }
    case St::Freecam: {
        if (!ph.valid()) return;
        if (pp) oro_lead_keep_alive(pp);
        if (now >= S.hint_at) {
            show_hint(inv, "Wasted", "Press A / X (Jump) to continue", 6.0f);
            S.hint_at = now + 5000;
        }
        if (S.cam.active()) {
            const float mlr = control_normal(inv, kInputMoveLR), mud = control_normal(inv, kInputMoveUD);
            const float llr = control_normal(inv, kInputLookLR), lud = control_normal(inv, kInputLookUD);
            const float speed = (control_down(inv, kInputSprint) ? 24.0f : 8.0f) * float(dt);
            S.rot.z -= llr * 2.4f * float(dt);
            S.rot.x -= lud * 1.8f * float(dt);
            if (S.rot.x > 1.45f) S.rot.x = 1.45f;
            if (S.rot.x < -1.45f) S.rot.x = -1.45f;
            const float fx = -std::sin(S.rot.z) * std::cos(S.rot.x), fy = std::cos(S.rot.z) * std::cos(S.rot.x), fz = std::sin(S.rot.x);
            const float rx = std::cos(S.rot.z), ry = std::sin(S.rot.z);
            S.pos.x += (fx * -mud + rx * mlr) * speed;
            S.pos.y += (fy * -mud + ry * mlr) * speed;
            S.pos.z += (fz * -mud) * speed;
            (void)S.cam.set_coord(S.pos); (void)S.cam.set_rot_rad(S.rot);
        }
        if (now - S.t0 > 700 && accept_pressed(inv)) { begin_letdie(inv, ph, pp, "A / X pressed"); return; }
        if (now - S.t0 <= 700) (void)accept_pressed(inv);
        return;
    }
    case St::LetDie: {
        if (!ph.valid()) return;
        vg::Entity e(inv, ph);
        const int hp = e.health(), mx = e.max_health();
        const bool alive = !e.is_entity_dead() && mx > 0 && hp > floor_hp(mx);
        if (!alive) { S.alive_since = 0; if (now - S.t0 < 120000) return; }
        else if (!S.alive_since) S.alive_since = now;
        if ((S.alive_since && now - S.alive_since > 3000) || now - S.t0 > 120000) {
            oro_dlog(2, "death: back after the respawn");
            oro_leads_release_all();
            oro_death_suspend(0);
            S.partner_was_dead = false;
            S.st = St::Idle;
        }
        return;
    }
    }
}
