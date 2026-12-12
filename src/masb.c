/* MASB (Megacorp Against Senseless Brutality): a native OpenRAC mod for Ratchet & Clank: Going
 * Commando (NTSC-U v1.01, NTSC-U v2.00 Greatest Hits and PAL).
 *
 * On Todano the Space Tourists count the hits they take: at 50, 100, 150 and 200 a voice line tells
 * the player to stop, and the last says security is on its way, which was cut. With this mod it
 * comes: at the last warning Megacorp Robot Guards (4, or 8 in Punishment Mode) rise from
 * below the cliff edge behind the shuttle pad, out of sight, stop in the air over it and, once all
 * are up, open fire on Ratchet together; a second on, they come down to his height and fight him
 * around him, each on its own side, firing as fast as a guard does with the hero beside it.
 *
 * The guards are copies of Todano's placed ones (moby_copy), the game's own mobys running their own
 * update (robot_guard_update, func_L12_003E2460; rac2-decomp src/levels/shared/L12_003E2460-g8.c).
 * A copy can only be made as the level loads, so they are made then, with any parts they bring. A
 * copy shares its original's save id, which the guard's update checks (one ever killed destroys
 * itself) and adds its own death to (the original then never comes back), so each copy's persistent
 * word (vars +0x2A4) is cleared: it is no placed guard's.
 *
 * Until the warning a copy is parked at its spawn point with nothing of it left to the game: no
 * update (+0x64 kept and cleared, so nothing can show or move it), a draw distance of 0 (+0x32:
 * MobyProc's test never passes, and OpenRAC's renderer skips it too; no guard code writes it), no
 * collision (+0x98), out of the moby loop (flag 0x2) and no target (flag 0x1000). At the warning its
 * update is given back: its first run is its own set-up (state 0), still undrawn; then it is shown
 * and rises in its attack's wind-up, holding fire. All up, they fire together. The guard's own code
 * aims and shoots; the mod only keeps it in its attack (15 wind-up, 16 fire, 23 cool-down, sub-state
 * 5), in a guard's state after a hit (hurt 1, its alert timer: aggressive for good), at its fastest
 * (as with the hero beside it), and moves it: a guard moves only along the path its original
 * patrols, elsewhere on Todano.
 *
 * Each copy is known by the address it was made at and its pvars, read as the level loads, in the
 * game's own context: outside it (a mod's tick) OpenRAC's relocate_data, and the calls that find a
 * moby by its slot, can answer for another level's program, so every tick the mod only writes the
 * copies' fields itself. The level's own enemies are never moved or written.
 *
 * The discs differ in two addresses and the guard's timings (the moby and pvar layouts are the
 * same). The hit count is v1.01's D_L12_001B09F0; OpenRAC's version map (port/game/rac2-*
 * /release/data_moves.tsv) moves Todano's data -0x50 on v2.00 and +0x30 on PAL. PAL ticks 50 times a
 * second and its guard counts in fiftieths (rac2-decomp src/pal/levels/shared/L12_003E6730-g8.c).
 * The moby table is OpenRAC's RAC2_g_mobyTableBase (rac2_addresses.h), read once as the level loads.
 *   disc            hit count   moby table   ticks   fires early below   again below
 *   "ntsc"  v1.01   0x1B09F0    0x1B1B5C     60      20                  35
 *   "ntsc2" v2.00   0x1B09A0    0x1B1ADC     60      20                  35
 *   "pal"           0x1B0A20    0x1B1B5C     50      17                  29
 */
#include <stdint.h>

#ifndef OPENRAC_MOD_TARGET_MINOR /* the build sets it from the manifest's "api" */
#define OPENRAC_MOD_TARGET_MINOR 27
#endif
#include "openrac/openrac_mod.h"

OPENRAC_MOD_DEFINE("rac2-masb", "1.0.0")

typedef struct {
    const char* key;
    uint32_t hits;  /* Todano's program: the tourists' hit count */
    uint32_t table; /* the moby table's first moby */
    float hz;       /* game ticks a second */
    int early;      /* state 15 fires below this with the hero beside it */
    int again;      /* state 23 fires again below this with him beside it */
} disc;

static const disc DISCS[3] = {
    {"ntsc", 0x1B09F0u, 0x1B1B5Cu, 60.0f, 20, 35},
    {"ntsc2", 0x1B09A0u, 0x1B1ADCu, 60.0f, 20, 35},
    {"pal", 0x1B0A20u, 0x1B1B5Cu, 50.0f, 17, 29},
};
static const disc* D;

#define TODANO 12
#define LAST_WARNING 200
#define CLASS_GUARD 3007
#define GUARDS 4      /* security's guards; Punishment Mode sends GUARDS_MAX */
#define GUARDS_MAX 8
#define PARTS_MAX 4
#define LIST_MAX 2048
#define SLOTS_MAX 8192

/* Moby fields (rac2-decomp; OpenRAC's play.c, render.c): */
#define M_POS 0x10     /* the bounding sphere's centre (+0x00) is the place in 1/1024 units */
#define M_STATE 0x20   /* 0x80 and over: dead or free */
#define M_DRAW 0x32    /* s16 draw distance */
#define M_FLAGS 0x34   /* 0x1 hidden, 0x2 not run, 0x1000 a target */
#define M_UPDATE 0x64
#define M_PVARS 0x68
#define M_LAST 0x94    /* the state before (moby_set_state) */
#define M_SUB 0x95
#define M_GRID 0x98    /* its collision; 0: none */
#define M_CLASS 0xAA
#define PARKED_FLAGS 0x3u
/* The guard's pvars (L12PathEnemyState): */
#define V_TIMER 0x262   /* s16 attack timer */
#define V_ALERT 0x274   /* s16 */
#define V_HURT 0x278    /* 1: hit */
#define V_PERSIST 0x2A4 /* placed guards: killed once, gone for good */

/* Below the edge of the shuttle pad (the tourists come out at 354, 138, 136), out of sight. */
static const float SPAWN[GUARDS_MAX][3] = {
    {336.0f, 100.0f, 116.0f}, {346.0f, 96.0f, 114.0f}, {356.0f, 98.0f, 116.0f},
    {366.0f, 102.0f, 114.0f}, {376.0f, 108.0f, 116.0f}, {326.0f, 104.0f, 114.0f},
    {386.0f, 116.0f, 116.0f}, {316.0f, 112.0f, 114.0f},
};
#define HOVER_Z 150.0f    /* over the cliff edge */
#define RISE_SPEED 13.2f  /* units a second */
#define HOLD_SECONDS 1.0f /* up there, firing, before they come down */
#define WAKE_SECONDS 3.0f /* for a copy's set-up to run once sent */
/* The fight: around Ratchet (kept within LEASH of the pad), RANGE from him, ABOVE his feet. */
static const float PAD[2] = {354.0f, 138.0f};
#define LEASH 45.0f
#define RANGE 14.0f
#define ABOVE 4.5f
#define MOVE_SPEED 8.0f   /* units a second */
#define CLIMB_SPEED 5.0f
#define DRIFT 0.3f        /* radians a second, all together */
#define DRIFT_TURN 5.0f   /* seconds between turns */

enum { G_NONE, G_PARK, G_RISE, G_UP, G_HOLD, G_FIGHT };

typedef struct {
    uint32_t at, grid;
    int16_t draw;
    uint16_t flags;
} part;

static struct {
    int phase, ready, ticks, nparts;
    uint32_t at;     /* where it was made */
    uint32_t pvars;  /* its own pvars */
    uint32_t update; /* its class's update */
    int16_t draw;    /* its draw distance */
    float pos[3];    /* where the mod puts it */
    float angle;     /* its side of Ratchet in the fight */
    part parts[PARTS_MAX];
} g_guard[GUARDS_MAX];

static const openrac_api* g_api;
static openrac_mod* g_mod;
static int32_t (*g_level_load)(int32_t, int32_t);
static openrac_moby g_list[LIST_MAX];
static uint8_t g_known[SLOTS_MAX / 8];
static int32_t g_last_count = -1;
static int g_sent, g_fighting, g_ticks;
static float g_drift, g_feet;

/* --- memory --------------------------------------------------------------------------------- */

static int in_ram(uint32_t a) { return a >= 0x100000u && a < 0x2000000u; }
/* Pvars: the game's RAM, or the port's statics (OpenRAC guest.h GUEST_STATICS, 0xE0200000 on:
 * where a copy's larger pvars live). */
static int pvars_ok(uint32_t a) { return in_ram(a) || (a >= 0xE0200000u && a < 0xE0600000u); }
static uint8_t rd8(uint32_t a) { return *(volatile uint8_t*)(g_api->memory + a); }
static uint16_t rd16(uint32_t a) { return *(volatile uint16_t*)(g_api->memory + a); }
static uint32_t rd32(uint32_t a) { return *(volatile uint32_t*)(g_api->memory + a); }
static float rdf(uint32_t a) { return *(volatile float*)(g_api->memory + a); }
static void wr8(uint32_t a, uint8_t v) { *(volatile uint8_t*)(g_api->memory + a) = v; }
static void wr16(uint32_t a, uint16_t v) { *(volatile uint16_t*)(g_api->memory + a) = v; }
static void wr32(uint32_t a, uint32_t v) { *(volatile uint32_t*)(g_api->memory + a) = v; }
static void wrf(uint32_t a, float v) { *(volatile float*)(g_api->memory + a) = v; }

static void say(const char* s) { g_api->log(g_mod, OPENRAC_LOG_INFO, s); }

static void say_n(const char* a, int n, const char* b) {
    char line[112];
    int i = 0, k = 0;
    char d[12];
    for (; *a && i < 48; a++) line[i++] = *a;
    do d[k++] = (char)('0' + n % 10); while ((n /= 10) > 0 && k < 11);
    while (k) line[i++] = d[--k];
    for (; *b && i < 110; b++) line[i++] = *b;
    line[i] = 0;
    say(line);
}

static int str_is(const char* a, const char* b) {
    if (!a) return 0;
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

/* --- arithmetic (no C library) -------------------------------------------------------------- */

#define PI 3.14159265f
#define TAU 6.28318531f

static float fabs_(float x) { return x < 0 ? -x : x; }
static float fsqrt(float x) {
    union { float f; uint32_t i; } u;
    float y;
    if (x <= 0.0f) return 0.0f;
    u.f = x;
    u.i = 0x1FBD1DF5u + (u.i >> 1);
    y = u.f;
    y = 0.5f * (y + x / y);
    return 0.5f * (y + x / y);
}
static float fsin(float x) {
    float y;
    x -= TAU * (float)(int)(x / TAU);
    if (x > PI) x -= TAU;
    else if (x < -PI) x += TAU;
    y = 1.27323954f * x - 0.405284735f * x * fabs_(x);
    return 0.225f * (y * fabs_(y) - y) + y;
}
static float fcos(float x) { return fsin(x + PI / 2); }
static float fatan2(float y, float x) {
    float ax = fabs_(x), ay = fabs_(y), a, s, r;
    if (ax < 1e-6f && ay < 1e-6f) return 0.0f;
    a = ax > ay ? ay / ax : ax / ay;
    s = a * a;
    r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = PI / 2 - r;
    if (x < 0) r = PI - r;
    if (y < 0) r = -r;
    return r;
}

/* --- a moby's fields ------------------------------------------------------------------------- */

/* Guard i's moby while it is still its copy: a live Robot Guard at the address it was made at, with
 * its own pvars; 0 otherwise. */
static uint32_t guard(int i) {
    uint32_t m = g_guard[i].at;
    if (!in_ram(m) || rd16(m + M_CLASS) != CLASS_GUARD || rd8(m + M_STATE) >= 0x80 ||
        rd32(m + M_PVARS) != g_guard[i].pvars)
        return 0;
    return m;
}

/* Puts moby m at p, its bounding sphere moved with it (the game moves the sphere only for a moby
 * its loop runs, after its update). */
static void put(uint32_t m, const float p[3]) {
    int c;
    for (c = 0; c < 3; c++) {
        float d = p[c] - rdf(m + M_POS + 4u * c);
        wrf(m + M_POS + 4u * c, p[c]);
        wrf(m + 4u * c, rdf(m + 4u * c) + d * 1024.0f);
    }
}

static void set_flags(uint32_t m, uint16_t on, uint16_t off) {
    wr16(m + M_FLAGS, (uint16_t)((rd16(m + M_FLAGS) | on) & ~off));
}

/* The game's moby_set_state (func_002A7750): a state and a sub-state. */
static void set_state(uint32_t m, int state, int sub) {
    wr8(m + M_LAST, rd8(m + M_STATE));
    wr8(m + M_STATE, (uint8_t)state);
    wr16(m + 0x96, 0);
    wr8(m + M_SUB, (uint8_t)sub);
    wr8(m + 0xBE, (uint8_t)(rd8(m + 0xBE) & ~3));
}

/* Parked: nothing of it left to the game (above), at its spawn point, its parts with it. */
static void park(int i, uint32_t m) {
    int k;
    wr32(m + M_UPDATE, 0);
    wr16(m + M_DRAW, 0);
    wr32(m + M_GRID, 0);
    set_flags(m, PARKED_FLAGS, 0x1000);
    put(m, SPAWN[i]);
    for (k = 0; k < g_guard[i].nparts; k++) {
        uint32_t p = g_guard[i].parts[k].at;
        if (rd8(p + M_STATE) >= 0x80) continue;
        wr16(p + M_DRAW, 0);
        wr32(p + M_GRID, 0);
        set_flags(p, PARKED_FLAGS, 0);
        put(p, SPAWN[i]);
    }
}

/* Its parts as they were made. */
static void unpark_parts(int i) {
    int k;
    for (k = 0; k < g_guard[i].nparts; k++) {
        const part* q = &g_guard[i].parts[k];
        if (rd8(q->at + M_STATE) >= 0x80) continue;
        wr16(q->at + M_DRAW, (uint16_t)q->draw);
        wr32(q->at + M_GRID, q->grid);
        set_flags(q->at, q->flags & PARKED_FLAGS, PARKED_FLAGS & ~q->flags);
    }
}

/* --- the copies ------------------------------------------------------------------------------- */

/* The level's live mobys into g_list; the count listed. */
static int list(void) {
    int i, n;
    for (i = 0; i < LIST_MAX; i++) g_list[i].size = sizeof(openrac_moby);
    n = g_api->moby_list(g_list, LIST_MAX);
    return n < LIST_MAX ? n : LIST_MAX;
}
static int known(int slot) { return slot >= 0 && slot < SLOTS_MAX && (g_known[slot >> 3] >> (slot & 7)) & 1; }
static void know(int slot) {
    if (slot >= 0 && slot < SLOTS_MAX) g_known[slot >> 3] = (uint8_t)(g_known[slot >> 3] | 1 << (slot & 7));
}

/* As Todano loads, in the game's context (where relocate_data answers for Todano's program):
 * copies of its placed guards that may be copied, in turn (each copy index of each original until
 * the count is made: a copy finds no clear spot or no room now and then), each known by
 * its address and pvars, with the mobys it brought (its parts: the new ones the copy made), made no
 * placed guard's and parked. */
static void make_copies(void) {
    uint32_t base = rd32(g_api->relocate_data(D->table));
    int from[GUARDS_MAX], nfrom = 0, placed = 0, made = 0, tries, i, count;
    int n = g_api->setting_bool(g_mod, "punishment_mode") ? GUARDS_MAX : GUARDS;
    for (i = 0; i < SLOTS_MAX / 8; i++) g_known[i] = 0;
    count = list();
    for (i = 0; i < count; i++) {
        know(g_list[i].slot);
        if (g_list[i].oclass != CLASS_GUARD || g_list[i].key < 0 || (g_list[i].flags & OPENRAC_MOBY_DEAD)) continue;
        placed++;
        if (nfrom < GUARDS_MAX && g_api->moby_copy_check(g_mod, g_list[i].slot) == OPENRAC_COPY_OK)
            from[nfrom++] = g_list[i].slot;
    }
    for (tries = 0; made < n && nfrom && tries < nfrom * 8; tries++) {
        int slot = g_api->moby_copy(g_mod, from[tries % nfrom], tries / nfrom), k = 0;
        uint32_t m = base + (uint32_t)slot * 0x100u, o = base + (uint32_t)from[tries % nfrom] * 0x100u, v;
        if (slot < 0) continue;
        v = in_ram(m) ? rd32(m + M_PVARS) : 0;
        if (!in_ram(m) || g_api->moby_slot_of(m) != slot || rd16(m + M_CLASS) != CLASS_GUARD ||
            rd8(m + M_STATE) >= 0x80 || !pvars_ok(v) || v == rd32(o + M_PVARS)) {
            say("a copy is not one the mod can keep: removed");
            g_api->moby_kill(g_mod, slot);
            count = list();
            for (i = 0; i < count; i++) know(g_list[i].slot);
            continue;
        }
        count = list();
        for (i = 0; i < count; i++) {
            int s = g_list[i].slot;
            if (!known(s) && s != slot && !(g_list[i].flags & OPENRAC_MOBY_DEAD) && k < PARTS_MAX) {
                part* q = &g_guard[made].parts[k++];
                q->at = base + (uint32_t)s * 0x100u;
                q->draw = (int16_t)rd16(q->at + M_DRAW);
                q->grid = rd32(q->at + M_GRID);
                q->flags = rd16(q->at + M_FLAGS);
            }
            know(s);
        }
        wr32(v + V_PERSIST, 0);
        g_guard[made].at = m;
        g_guard[made].pvars = v;
        g_guard[made].update = rd32(m + M_UPDATE);
        g_guard[made].draw = (int16_t)rd16(m + M_DRAW);
        g_guard[made].nparts = k;
        g_guard[made].ready = 0;
        g_guard[made].ticks = 0;
        for (i = 0; i < 3; i++) g_guard[made].pos[i] = SPAWN[made][i];
        wr8(m + M_STATE, 0); /* its set-up still to run */
        park(made, m);
        g_guard[made].phase = G_PARK;
        made++;
    }
    say_n("Todano: ", made, " Robot Guards ready");
    if (made && g_guard[0].nparts) say_n("each with ", g_guard[0].nparts, " parts of its own");
    if (made < n) say_n("only that many could be copied, of ", placed, " placed guards");
}

static int32_t level_load(int32_t load, int32_t resume) {
    int32_t r, i;
    for (i = 0; i < GUARDS_MAX; i++) g_guard[i].phase = G_NONE;
    r = g_level_load(load, resume);
    g_last_count = -1;
    g_sent = g_fighting = 0;
    if (g_api->loaded_level() == TODANO) make_copies();
    return r;
}

/* --- each tick ------------------------------------------------------------------------------- */

/* In a guard's state after a hit (hurt 1, its alert timer), which keeps it aggressive. */
static void arm(int i, uint32_t m) {
    wr32(g_guard[i].pvars + V_HURT, 1);
    wr16(g_guard[i].pvars + V_ALERT, 150);
    set_state(m, 15, 5);
}

/* Kept in its attack (15 wind-up, 16 fire, 23 cool-down; sub-state 5, engaged: it turns to him and
 * keeps its place), as its update would leave it to look for him along its path, aggressive and run
 * (a squad puts its sleeping members out of the moby loop). Holding fire: its wind-up kept full.
 * Firing: as a guard does with the hero beside it, the wind-up cut short (its own update fires as
 * the timer runs out, with its fire animation) and back from the cool-down a quarter of a second
 * in, straight to the shot. */
static void fight(int i, uint32_t m, int hold) {
    uint32_t v = g_guard[i].pvars;
    int st = rd8(m + M_STATE), t = (int16_t)rd16(v + V_TIMER), hurt = (int)rd32(v + V_HURT);
    set_flags(m, 0, 0x2);
    if (hurt == 0 || hurt == 3) wr32(v + V_HURT, 1);
    if (st != 15 && st != 16 && st != 23) {
        set_state(m, 15, 5);
        return;
    }
    if (rd8(m + M_SUB) != 5) {
        wr8(m + M_SUB, 5);
        wr8(m + 0xBE, (uint8_t)(rd8(m + 0xBE) & ~2));
    }
    if (hold) {
        if (st == 15 && t < 40) wr16(v + V_TIMER, 40);
        return;
    }
    if (t > 1 && ((st == 15 && (t < D->early || rd8(m + M_LAST) == 23)) || (st == 23 && t < D->again)))
        wr16(v + V_TIMER, 1);
}

/* Moves p toward t, at most `flat` across and `up` up or down. */
static void toward(float p[3], const float t[3], float flat, float up) {
    float dx = t[0] - p[0], dy = t[1] - p[1], dz = t[2] - p[2], d = fsqrt(dx * dx + dy * dy);
    if (d > flat) dx *= flat / d, dy *= flat / d;
    if (dz > up) dz = up;
    else if (dz < -up) dz = -up;
    p[0] += dx, p[1] += dy, p[2] += dz;
}

/* The fight's places: around the centre (Ratchet, kept within LEASH of the pad), evenly, in the order
 * the guards stand around it (each keeps its side), all turning together, now one way, now the other. */
static void fight_places(const float hero[3], float centre[2], int n) {
    int order[GUARDS_MAX], k = 0, i, j;
    float dx = hero[0] - PAD[0], dy = hero[1] - PAD[1], d = fsqrt(dx * dx + dy * dy), a0;
    if (d > LEASH) dx *= LEASH / d, dy *= LEASH / d;
    centre[0] = PAD[0] + dx;
    centre[1] = PAD[1] + dy;
    if (n == g_fighting) return;
    g_fighting = n;
    for (i = 0; i < GUARDS_MAX; i++) {
        if (g_guard[i].phase != G_FIGHT) continue;
        g_guard[i].angle = fatan2(g_guard[i].pos[1] - centre[1], g_guard[i].pos[0] - centre[0]);
        for (j = k++; j > 0 && g_guard[order[j - 1]].angle > g_guard[i].angle; j--) order[j] = order[j - 1];
        order[j] = i;
    }
    a0 = k ? g_guard[order[0]].angle - g_drift : 0.0f;
    for (j = 0; j < k; j++) g_guard[order[j]].angle = a0 + TAU * (float)j / (float)k;
}

static void step(int playing) {
    openrac_pose hp;
    float hero[3] = {PAD[0], PAD[1], 136.0f}, centre[2], rise = RISE_SPEED / D->hz;
    int i, rising = 0, up = 0, fighting = 0;
    hp.size = sizeof hp;
    if (g_api->hero_pose(&hp) == OPENRAC_HOOK_OK)
        for (i = 0; i < 3; i++) hero[i] = hp.position[i];
    for (i = 0; i < GUARDS_MAX; i++) {
        uint32_t m;
        if (g_guard[i].phase == G_NONE) continue;
        if (!(m = guard(i))) { /* down or gone: never touched again */
            g_guard[i].phase = G_NONE;
            continue;
        }
        if (g_guard[i].phase == G_PARK) { /* kept so, whatever the level does with its squad */
            wr8(m + M_STATE, 0);
            park(i, m);
            continue;
        }
        if (!playing) continue;
        switch (g_guard[i].phase) {
        case G_RISE:
            if (!g_guard[i].ready) { /* its set-up (its first update) still to run, undrawn */
                if (rd8(m + M_STATE) != 0) {
                    g_guard[i].ready = 1;
                    wr16(m + M_DRAW, (uint16_t)g_guard[i].draw);
                    unpark_parts(i);
                    arm(i, m);
                } else if (++g_guard[i].ticks > (int)(WAKE_SECONDS * D->hz)) {
                    say("a Robot Guard never woke: it stays hidden");
                    park(i, m);
                    g_guard[i].phase = G_NONE;
                    continue;
                } else
                    set_flags(m, 0, 0x2);
            } else
                fight(i, m, 1);
            if ((g_guard[i].pos[2] += rise) >= HOVER_Z && g_guard[i].ready) {
                g_guard[i].pos[2] = HOVER_Z;
                g_guard[i].phase = G_UP;
                up++;
            } else {
                if (g_guard[i].pos[2] > HOVER_Z) g_guard[i].pos[2] = HOVER_Z;
                rising++;
            }
            put(m, g_guard[i].pos);
            break;
        case G_UP:
            fight(i, m, 1);
            put(m, g_guard[i].pos);
            up++;
            break;
        case G_HOLD:
            fight(i, m, 0);
            put(m, g_guard[i].pos);
            if (++g_guard[i].ticks >= (int)(HOLD_SECONDS * D->hz)) g_guard[i].phase = G_FIGHT;
            break;
        case G_FIGHT:
            fighting++;
            break;
        }
    }
    if (up && !rising) /* all up: all open fire */
        for (i = 0; i < GUARDS_MAX; i++) {
            uint32_t m = g_guard[i].phase == G_UP ? guard(i) : 0;
            if (!m) continue;
            if (rd8(m + M_STATE) == 15) wr16(g_guard[i].pvars + V_TIMER, 1);
            g_guard[i].phase = G_HOLD;
            g_guard[i].ticks = 0;
        }
    if (!fighting || !playing) return;
    /* The fight: Ratchet's feet followed at CLIMB_SPEED (a jump does not throw them about). */
    if (g_feet == 0.0f) g_feet = hero[2];
    else if (hero[2] > g_feet + CLIMB_SPEED / D->hz) g_feet += CLIMB_SPEED / D->hz;
    else if (hero[2] < g_feet - CLIMB_SPEED / D->hz) g_feet -= CLIMB_SPEED / D->hz;
    else g_feet = hero[2];
    if (++g_ticks >= (int)(DRIFT_TURN * D->hz) * 2) g_ticks = 0;
    g_drift += (g_ticks < (int)(DRIFT_TURN * D->hz) ? DRIFT : -DRIFT) / D->hz;
    fight_places(hero, centre, fighting);
    for (i = 0; i < GUARDS_MAX; i++) {
        uint32_t m = g_guard[i].phase == G_FIGHT ? guard(i) : 0;
        float a, to[3];
        if (!m) continue;
        a = g_guard[i].angle + g_drift;
        to[0] = centre[0] + RANGE * fcos(a);
        to[1] = centre[1] + RANGE * fsin(a);
        to[2] = g_feet + ABOVE;
        toward(g_guard[i].pos, to, MOVE_SPEED / D->hz, CLIMB_SPEED / D->hz);
        fight(i, m, 0);
        put(m, g_guard[i].pos);
    }
}

/* The warning: each parked copy given its update back (its set-up runs next, undrawn), to rise. */
static void send_security(void) {
    int i, n = 0;
    g_sent = 1;
    g_feet = 0.0f;
    for (i = 0; i < GUARDS_MAX; i++) {
        uint32_t m = g_guard[i].phase == G_PARK ? guard(i) : 0;
        if (!m) continue;
        wr32(m + M_UPDATE, g_guard[i].update);
        set_flags(m, 0, PARKED_FLAGS);
        g_guard[i].phase = G_RISE;
        g_guard[i].ticks = 0;
        n++;
    }
    say_n("security is coming: ", n, " Robot Guards");
}

static void on_frame(void* user) {
    openrac_play_status st;
    uint32_t at;
    int playing;
    (void)user;
    if (g_api->loaded_level() != TODANO) return;
    st.size = sizeof st;
    playing = g_api->play_status(&st) == OPENRAC_HOOK_OK && st.phase == OPENRAC_PLAY_PLAYING;
    at = g_api->relocate_level_data(TODANO, D->hits);
    if (playing && in_ram(at)) {
        int32_t count = (int32_t)rd32(at);
        if (!g_sent && g_last_count >= 0 && g_last_count < LAST_WARNING && count >= LAST_WARNING) send_security();
        g_last_count = count;
    }
    step(playing);
}

OPENRAC_MOD_EXPORT int openrac_mod_load(const openrac_api* api, openrac_mod* mod) {
    int i;
    g_api = api;
    g_mod = mod;
    for (i = 0; i < 3; i++)
        if (str_is(api->version, DISCS[i].key)) D = &DISCS[i];
    if (!str_is(api->game, "rac2") || !D) {
        api->fail(mod, "only for Going Commando: NTSC-U v1.01, NTSC-U v2.00 or PAL");
        return 1;
    }
    if (api->hook(mod, "rac2.level.load", "i32(i32,i32)", (void*)level_load, (void**)&g_level_load) != OPENRAC_HOOK_OK) {
        api->fail(mod, "cannot take the level load (rac2.level.load)");
        return 1;
    }
    api->moby_pool_raise(mod, 2 * GUARDS_MAX); /* room for the copies past the pool's reserve */
    api->on_frame(mod, on_frame, 0);
    return 0;
}
