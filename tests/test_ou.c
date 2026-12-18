/* Test of vise-classic-mode 3.0: install through a stand-in VISE + menu, switches, reload, duplicate-plugin
 * detection, and the "who stays protected" decisions against fake game functions. */
#include "../source/vise-ouroboros.c"
#include <stdio.h>
static int fails;
#define CHECK(c, m) do { if (c) printf("  ok   %s\n", m); else { printf("  FAIL %s\n", m); fails++; } } while (0)
static uint8_t *IMG; static size_t IMG_SZ = 0xAC00000;
static int nreg, nrefused;
static void VISE_CALL h_log(void *c, vise_log_level_t l, vise_str_view_t m) { printf("[vise.log] %.*s\n", (int)m.len, m.data); }
static vise_tick_fn tick_fn;
static vise_status_t VISE_CALL h_reg_tick(void *c, vise_tick_fn f, void *u, vise_handle_t *h) { tick_fn = f; h->id = 1; return VISE_OK; }
static vise_status_t VISE_CALL h_unreg_tick(void *c, vise_handle_t h) { return VISE_OK; }
static vise_status_t VISE_CALL h_cap(void *c, vise_str_view_t n, int32_t *p) { *p = n.len == 5 && !memcmp(n.data, "hooks", 5); return VISE_OK; }
static vise_status_t VISE_CALL h_target(void *c, vise_target_image_info_v1 *o) { o->base_address = (uint64_t)(uintptr_t)IMG; o->image_size = IMG_SZ; o->build.data = "1.0.2.1"; o->build.len = 7; return VISE_OK; }
static uint8_t tramp[16] = {0xC3};
static vise_status_t VISE_CALL h_hook(void *c, const vise_hook_desc_v1 *d, vise_handle_t *h)
{
    if (d->expected_len && memcmp(IMG + d->target_rva, d->expected, d->expected_len)) { nrefused++; return VISE_ERR_NOT_FOUND; }
    *d->original = tramp; h->id = ++nreg; return VISE_OK;
}
static vise_status_t VISE_CALL h_unhook(void *c, vise_handle_t h) { return VISE_OK; }

/* menu stand-in (same ABI as vise-menu 1.2) */
static struct { char label[96]; vme_toggle_fn cb; void *u; int state; } rows[32]; static int nrows;
static vise_status_t VISE_CALL m_sub(const char *a, const char *b, const char *c, vme_h *h) { *h = 1; return VISE_OK; }
static vise_status_t VISE_CALL m_tog(const char *p, const char *l, const char *d, int32_t on, vme_toggle_fn cb, void *u, vme_h *h)
{ strncpy(rows[nrows].label, l, 95); rows[nrows].cb = cb; rows[nrows].u = u; rows[nrows].state = on; nrows++; *h = nrows; printf("[menu] toggle '%s' = %d\n", l, on); return VISE_OK; }
static vise_status_t VISE_CALL m_act(const char *p, const char *l, const char *d, vme_action_fn cb, void *u, vme_h *h) { return VISE_OK; }
static vise_status_t VISE_CALL m_hdr(const char *p, const char *l, vme_h *h) { printf("[menu] ---- %s\n", l); return VISE_OK; }
static vise_status_t VISE_CALL m_info(const char *p, const char *l, const char *t, vme_h *h) { *h = 99; return VISE_OK; }
static vise_status_t VISE_CALL m_setinfo(vme_h h, const char *t) { static char last[256]; if (strcmp(last, t)) { strncpy(last, t, 255); printf("[menu] status: %s\n", t); } return VISE_OK; }
static vme_t g_fake_menu;
static void press(const char *label, int v) { int i; for (i = 0; i < nrows; i++) if (!strcmp(rows[i].label, label)) rows[i].cb(rows[i].u, v); }
static void ticks(double s) { double t; for (t = 0; t < s; t += 0.1) tick_fn(NULL, 0.1); }

/* fake game functions for the protection decisions (entities: 1 player, 2 partner, 3 companion, 4 ally, 5 story, 6 ordinary) */
static uint8_t ped[7][0x100];
static uint8_t hc_story[0x40], hd_story[0x1000], hc_plain[0x40], hd_plain[0x1000], grp[0x700], rel_ally[0x20], rel_other[0x20];
static int id_of(uintptr_t e) { int i; for (i = 1; i < 7; i++) if (e == (uintptr_t)ped[i]) return i; return 0; }
static uint8_t  f_is_local(uint32_t id) { return id == 1; }
static uint8_t  f_is_protag(uintptr_t e) { return id_of(e) == 2; }
static uintptr_t f_group_comp(uint32_t id) { return (uintptr_t)grp; }
static uint8_t  f_in_group(uintptr_t a, uint32_t b, uintptr_t t) { return id_of(t) == 3; }
static uintptr_t f_rel(uintptr_t e) { return id_of(e) == 4 ? (uintptr_t)rel_ally : (uintptr_t)rel_other; }
static uintptr_t f_health(uint32_t id) { return id == 5 ? (uintptr_t)hc_story : (uintptr_t)hc_plain; }
static int dead_ids[8]; static uint8_t f_dead(uint32_t id) { return id < 8 && dead_ids[id]; }
static uintptr_t f_resolve(const uint64_t *h) { return h[0] >= 1 && h[0] <= 6 ? (uintptr_t)ped[h[0]] : 0; }
static int fake_calls;
static void fake_true(ncx *c) { *c->result = 1; fake_calls++; }
static void fake_false(ncx *c) { *c->result = 0; fake_calls++; }
static void fake_count(ncx *c) { (void)c; fake_calls++; }
static int inv_calls; static void f_set_inv(uintptr_t e, uint8_t v) { (void)e; (void)v; inv_calls++; }
static void thunk(uint32_t rva, void *fn) { uint8_t j[14] = {0xFF, 0x25}; uint64_t a = (uint64_t)(uintptr_t)fn; memset(j + 2, 0, 4); memcpy(j + 6, &a, 8); memcpy(IMG + rva, j, 14); }
static const char *who[7] = {"", "player", "partner (other lead)", "companion in your group", "mission ally", "invincible story NPC", "ordinary NPC"};

int main(void)
{
    static vise_host_api_v1 api; vise_plugin_info_v1 info; int i;
    IMG = (uint8_t *)VirtualAlloc((void *)0x240000000ull, IMG_SZ, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    for (i = 0; i < NH; i++) memcpy(IMG + g_h[i].rva, g_h[i].e, g_h[i].len);
    for (i = 0; i < NCS; i++) memcpy(IMG + g_cs[i].rva, g_cs[i].old, 5);
    memcpy(IMG + NO_COMBAT_TAG_CHECK_RVA, NO_COMBAT_OLD, 7);
    memset(&g_fake_menu, 0, sizeof g_fake_menu);
    g_fake_menu.size = sizeof g_fake_menu; g_fake_menu.abi_major = 1; g_fake_menu.abi_minor = 2;
    g_fake_menu.register_submenu = m_sub; g_fake_menu.register_toggle = m_tog; g_fake_menu.register_action = m_act;
    g_fake_menu.register_header = m_hdr; g_fake_menu.register_info = m_info; g_fake_menu.set_info_text = m_setinfo;
    memset(&api, 0, sizeof api); api.size = sizeof api; api.abi_major = VISE_ABI_MAJOR; api.abi_minor = 7;
    api.log = h_log; api.register_tick = h_reg_tick; api.unregister_tick = h_unreg_tick; api.query_capability = h_cap;
    api.target_image = h_target; api.register_hook = h_hook; api.unregister_hook = h_unhook;
    DeleteFileW(L"vise-ouroboros.ini");

    printf("1) install\n");
    CHECK(vise_plugin_init(&api, &info) == VISE_OK, "init");
    ticks(1.2);
    CHECK(g_installed && g_n_ok == NH && g_n_cs == NCS, "every combat hook and call site placed");
    CHECK(g_nct_applied == 1 && IMG[NO_COMBAT_TAG_CHECK_RVA] == 0x31, "no-combat condition live patch applied");
    printf("   (no menu yet: vise-menu.asi stand-in comes from menu_ext, so mount by hand)\n");
    {   /* mount against the stand-in */
        const vme_t *e = &g_fake_menu; vme_h h, x; int k;
        e->register_submenu("ouroboros", "Ouroboros", "", &h);
        for (k = 0; k < S_N; k++) e->register_toggle("ouroboros", k_set[k].label, k_set[k].help, ini_value(k), cb_toggle, (void *)(intptr_t)k, &x);
    }
    CHECK(nrows == 11, "11 switches");
    CHECK(g_no_wasted == 1, "Disable Wasted screen: on by default");

    printf("2) switches: everything on by default; turn things off from the menu\n");
    CHECK(g_free_combat && g_kill_story && g_kill_partner && g_kill_allies && g_lift_calm_zones && g_weapons_always, "defaults: all on except keep-zones");
    press("Partner friendly fire", 0); press("Kill important / story NPCs", 0); ticks(1.1);
    CHECK(!g_kill_partner && !g_kill_story && g_kill_allies, "partner and story switches are separate and apply within a second");
    CHECK(GetPrivateProfileIntW(L"ClassicCombat", L"kill_partner", 9, L".\\vise-ouroboros.ini") == 0, "saved to vise-classic-mode.ini");

    printf("3) who stays protected\n");
    thunk(IS_LOCAL_PLAYER_PED_RVA, (void *)f_is_local); thunk(IS_PROTAGONIST_PED_RVA, (void *)f_is_protag);
    thunk(GET_PLAYER_GROUP_COMP_RVA, (void *)f_group_comp); thunk(IS_PED_IN_GROUP_RVA, (void *)f_in_group);
    thunk(GET_REL_GROUP_RVA, (void *)f_rel); thunk(GET_HEALTH_COMP_RVA, (void *)f_health);
    *(uintptr_t *)(grp + 8) = 1; *(uint32_t *)(rel_ally + 0x10) = REL_PLAYER_ALLY_HASH;
    *(uintptr_t *)(hc_story + 0x20) = (uintptr_t)hd_story; hd_story[0x89] = 1; hd_story[0x124] = 1;
    *(uintptr_t *)(hc_plain + 0x20) = (uintptr_t)hd_plain; hd_plain[0x124] = 1;
    for (i = 1; i < 7; i++) *(uint32_t *)(ped[i] + ENTITY_ID_OFF) = (uint32_t)i;
    *(uintptr_t *)(IMG + PLAYER_PED_RVA) = (uintptr_t)ped[1];
    {
        static const struct { int story, partner, allies; int expect[7]; } cases[] = {
            /*                 player partner comp ally story plain */
            { 1, 1, 1, { 0, 1, 0, 0, 0, 0, 0 } },
            { 0, 0, 0, { 0, 1, 1, 1, 1, 1, 0 } },
            { 1, 0, 0, { 0, 1, 1, 0, 1, 0, 0 } },
            { 0, 1, 0, { 0, 1, 0, 1, 1, 1, 0 } },
            { 0, 0, 1, { 0, 1, 1, 1, 0, 1, 0 } },
        };
        size_t c;
        for (c = 0; c < sizeof cases / sizeof cases[0]; c++) {
            char msg[160]; int k, good = 1;
            g_kill_story_v = cases[c].story; g_kill_partner_v = cases[c].partner; g_kill_allies_v = cases[c].allies;
            for (k = 1; k < 7; k++) if (is_essential_ped(0, (uintptr_t)ped[k]) != cases[c].expect[k]) { good = 0; printf("     %s: protected=%d, expected %d\n", who[k], is_essential_ped(0, (uintptr_t)ped[k]), cases[c].expect[k]); }
            _snprintf(msg, sizeof msg, "story=%d partner=%d allies=%d: player always protected, the rest as switched", cases[c].story, cases[c].partner, cases[c].allies);
            CHECK(good, msg);
        }
    }

    printf("3b) weapons at all times\n");
    {
        static uint8_t code[2][16]; DWORD o; uint32_t r;
        /* fake original GetWeaponBlockReason: mov eax, imm32; ret */
        VirtualProtect(code, sizeof code, PAGE_EXECUTE_READWRITE, &o);
        code[0][0] = 0xB8; *(uint32_t *)&code[0][1] = 0x33; code[0][5] = 0xC3;
        code[1][0] = 0xB8; *(uint32_t *)&code[1][1] = 0x08; code[1][5] = 0xC3;
        orig_get_weapon_block_reason = code[0];
        r = hook_get_weapon_block_reason((uintptr_t)ped[1]);
        CHECK(r == 0, "a mission/scene block reason (0x33) is lifted for the player");
        r = hook_get_weapon_block_reason((uintptr_t)ped[6]);
        CHECK(r == 0x33, "NPCs keep their block reasons");
        orig_get_weapon_block_reason = code[1];
        CHECK(hook_get_weapon_block_reason((uintptr_t)ped[1]) == 0x08, "being dead still blocks");
        g_weapons_always = 0; orig_get_weapon_block_reason = code[0];
        CHECK(hook_get_weapon_block_reason((uintptr_t)ped[1]) == 0x33, "switch off: unknown reasons kept, as before");
        g_weapons_always = 1;
    }
    printf("3c) no Wasted: only you are held; the dead partner is kept from causing Wasted\n");
    {
        uintptr_t P1 = (uintptr_t)ped[1], P2 = (uintptr_t)ped[2]; int k;
        static uint8_t ret1[8] = {0xB0, 0x01, 0xC3}; DWORD o2;
        VirtualProtect(ret1, sizeof ret1, PAGE_EXECUTE_READWRITE, &o2);
        for (k = 1; k < 7; k++) ped[k][ENTITY_TYPE_OFF] = ENTITY_TYPE_PED;
        thunk(IS_DEAD_OR_DYING_RVA, (void *)f_dead); thunk(ENTITY_RESOLVE_RVA, (void *)f_resolve);
        g_no_wasted = 1; hd_plain[0x124] = 1;
        CHECK(lead_damage_gate(P2) == 0 && hd_plain[0x124] == 1, "partner: not held, can really die");
        CHECK(lead_damage_gate(P1) == 0 && hd_plain[0x124] == 0, "you: held in the cannot-die state");
        oro_lead_hold(P1, 1);
        CHECK(lead_damage_gate(P1) == 1, "you, down: hits blocked");
        oro_leads_release_all();
        orig_can_be_damaged = ret1;
        {   /* script natives */
            static uint64_t args[4], res; ncx c; c.args = args; c.result = &res; c.argc = 2;
            o_n_dead = (void *)fake_true; o_n_stdead = (void *)fake_count; o_n_toped = (void *)fake_count; o_n_pcalive = (void *)fake_false;
            dead_ids[2] = 1;
            args[0] = 2; args[1] = 0; res = 0; n_is_entity_dead(&c);
            CHECK(res == 0, "IS_ENTITY_DEAD(dead partner) asked by a game script: alive");
            args[0] = 6; res = 0; n_is_entity_dead(&c);
            CHECK(res == 1, "IS_ENTITY_DEAD(ordinary NPC): the truth");
            g_self = 1; args[0] = 2; res = 0; n_is_entity_dead(&c); g_self = 0;
            CHECK(res == 1, "Ouroboros' own calls get the truth");
            fake_calls = 0; c.argc = 1; n_state_dead(&c);
            CHECK(fake_calls == 0, "_SET_PLAYER_STATE_DEAD refused while you are alive");
            oro_set_leads(0x072B3FF4u, 0xD058819Fu, 0, 0, 1);
            args[0] = 0xD058819Fu; res = 0; n_pc_alive(&c);
            CHECK(res == 1, "_IS_ALIVE_PERSISTENT_CHARACTER(dead partner): alive");
            c.argc = 6; args[0] = 0; args[1] = 2; args[2] = 0; fake_calls = 0; res = 7; n_change_to_ped(&c);
            CHECK(fake_calls == 0 && res == 0, "switching to the body refused");
            dead_ids[1] = 1; fake_calls = 0; c.argc = 1; n_state_dead(&c);
            CHECK(fake_calls == 1, "when you are really dead (both down + A / X): the game's own death runs");
            args[0] = 2; args[1] = 0; c.argc = 2; res = 0; n_is_entity_dead(&c);
            CHECK(res == 1, "and the scripts get the truth again");
            dead_ids[1] = dead_ids[2] = 0; oro_set_leads(0, 0, 0, 0, 0);
        }
    }
    printf("4) plugin reload (same module)\n");
    vise_plugin_shutdown(&api);
    CHECK(g_nct_applied == 0 && IMG[NO_COMBAT_TAG_CHECK_RVA] == 0x48, "live patch put back at shutdown");
    nreg = 0;
    CHECK(vise_plugin_init(&api, &info) == VISE_OK && g_installed && nreg == NH + NNH && g_n_cs == NCS, "hooks and call sites placed again");
    ticks(1.1);
    CHECK(g_nct_applied == 1, "live patch applied again");
    CHECK(!g_kill_partner, "settings kept (partner still off from the ini)");

    printf("\n%s (%d failed)\n", fails ? "SOME CHECKS FAILED" : "ALL CHECKS PASSED", fails);
    return fails != 0;
}
