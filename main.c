/*
 * MECH ARENA - a top-down tactical mech combat game for the Game Boy Advance.
 * Standalone C: hardware registers only. Mode 3, DMA3, VCOUNT, KEYINPUT, SRAM.
 * No heap, no floating point. All game data is static.
 */
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;

/* ------------------------------------------------------------ hardware */
#define REG_DISPCNT  (*(volatile u16 *)0x04000000)
#define REG_VCOUNT   (*(volatile u16 *)0x04000006)
#define REG_KEYINPUT (*(volatile u16 *)0x04000130)
#define REG_WAITCNT  (*(volatile u16 *)0x04000204)
#define REG_DMA3SAD  (*(volatile u32 *)0x040000D4)
#define REG_DMA3DAD  (*(volatile u32 *)0x040000D8)
#define REG_DMA3CNT  (*(volatile u32 *)0x040000DC)
#define VRAM         ((u16 *)0x06000000)
#define BACKBUF      ((u16 *)0x02000000)   /* EWRAM back buffer */
#define SRAM         ((volatile u8 *)0x0E000000)

#define DMA_ENABLE    0x80000000u
#define DMA_SRC_FIXED 0x01000000u

#define SCR_W 240
#define SCR_H 160

#define K_A      0x001
#define K_B      0x002
#define K_SELECT 0x004
#define K_START  0x008
#define K_RIGHT  0x010
#define K_LEFT   0x020
#define K_UP     0x040
#define K_DOWN   0x080
#define K_R      0x100
#define K_L      0x200

#define RGB(r, g, b) ((u16)((r) | ((g) << 5) | ((b) << 10)))
#define C_BLACK  RGB(0, 0, 0)
#define C_WHITE  RGB(31, 31, 31)
#define C_GREY   RGB(16, 16, 17)
#define C_DGREY  RGB(7, 7, 9)
#define C_FLOOR  RGB(3, 4, 6)
#define C_GRID   RGB(5, 6, 9)
#define C_RED    RGB(31, 6, 5)
#define C_GREEN  RGB(6, 31, 8)
#define C_DGREEN RGB(2, 14, 4)
#define C_BLUE   RGB(6, 14, 31)
#define C_CYAN   RGB(8, 29, 31)
#define C_YELLOW RGB(31, 28, 4)
#define C_ORANGE RGB(31, 17, 2)
#define C_PURPLE RGB(22, 8, 30)

/* Emulators and flash carts look for this tag to enable SRAM saving. */
__attribute__((used, aligned(4))) static const char save_tag[] = "SRAM_V113";

static u16 keys_now, keys_hit;
static u32 frame_count, rng_state = 0x1234ABCDu;

static void dma_start(const void *src, void *dst, u32 control)
{
    __asm__ volatile("" ::: "memory");   /* keep buffer writes in order */
    REG_DMA3SAD = (u32)(__UINTPTR_TYPE__)src;
    REG_DMA3DAD = (u32)(__UINTPTR_TYPE__)dst;
    REG_DMA3CNT = control | DMA_ENABLE;
    __asm__ volatile("" ::: "memory");
}

static void wait_vblank_start(void)
{
    while (REG_VCOUNT >= 160) { }
    while (REG_VCOUNT < 160) { }
}

/* One game tick is two video frames (30 ticks per second). */
static void present(void)
{
    u16 before = keys_now;
    u16 seen = 0;
    int i;
    for (i = 0; i < 2; i++) {
        u16 k;
        wait_vblank_start();
        if (i == 1) {
            /* copy starts in VBlank and stays ahead of the beam: no tearing */
            dma_start(BACKBUF, VRAM, SCR_W * SCR_H);
        }
        k = (u16)(~REG_KEYINPUT & 0x3FF);
        seen |= k;
        keys_now = k;
        frame_count++;
    }
    keys_hit = (u16)(seen & ~before);
}

static int rnd(int n)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return (int)(rng_state % (u32)n);
}

/* ------------------------------------------------------------ drawing */
static void fill_rect(int x, int y, int w, int h, u16 color)
{
    static volatile u16 fill_value;
    int i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    if (w <= 0 || h <= 0) return;
    if (w < 12) {
        for (j = 0; j < h; j++) {
            u16 *p = BACKBUF + (y + j) * SCR_W + x;
            for (i = 0; i < w; i++) p[i] = color;
        }
        return;
    }
    fill_value = color;
    for (j = 0; j < h; j++)
        dma_start((const void *)&fill_value, BACKBUF + (y + j) * SCR_W + x,
                  DMA_SRC_FIXED | (u32)w);
}

static void pixel(int x, int y, u16 color)
{
    if (x >= 0 && x < SCR_W && y >= 0 && y < SCR_H) BACKBUF[y * SCR_W + x] = color;
}

static void frame_rect(int x, int y, int w, int h, u16 c)
{
    fill_rect(x, y, w, 1, c);
    fill_rect(x, y + h - 1, w, 1, c);
    fill_rect(x, y, 1, h, c);
    fill_rect(x + w - 1, y, 1, h, c);
}

static void ring(int cx, int cy, int r, u16 c)
{
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        pixel(cx + x, cy + y, c); pixel(cx - x, cy + y, c);
        pixel(cx + x, cy - y, c); pixel(cx - x, cy - y, c);
        pixel(cx + y, cy + x, c); pixel(cx - y, cy + x, c);
        pixel(cx + y, cy - x, c); pixel(cx - y, cy - x, c);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x) + 1; }
    }
}

/* 3x5 font: each glyph is five octal digits, one per row. ASCII 32..90. */
static const u16 font[59] = {
    000000, 022202, 055000, 057575, 036236, 041241, 025256, 022000,
    012221, 042224, 005250, 002720, 000024, 000700, 000002, 011244,
    075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111,
    075757, 075717, 002020, 002024, 012421, 007070, 042124, 071202,
    075747, 025755, 065656, 034443, 065556, 074647, 074644, 034553,
    055755, 072227, 011152, 055655, 044447, 057755, 065555, 025552,
    065644, 025563, 065655, 034216, 072222, 055557, 055552, 055775,
    055255, 055222, 071247
};

/* M and W are drawn 5 pixels wide so they stay readable; the rest are 3 wide. */
static int glyph_width(char c) { return (c == 'M' || c == 'W') ? 5 : 3; }

static void text_scaled(int x, int y, const char *s, u16 color, int scale)
{
    static const u8 wide_m[5] = { 0x11, 0x1B, 0x15, 0x11, 0x11 };
    static const u8 wide_w[5] = { 0x11, 0x11, 0x15, 0x1B, 0x11 };
    for (; *s; x += (glyph_width(*s) + 1) * scale, s++) {
        int c = *s, row, col, w;
        u16 g;
        if (c < 32 || c > 90) continue;
        g = font[c - 32];
        w = glyph_width((char)c);
        for (row = 0; row < 5; row++) {
            int bits = (g >> (12 - 3 * row)) & 7;
            if (c == 'M') bits = wide_m[row];
            if (c == 'W') bits = wide_w[row];
            for (col = 0; col < w; col++) {
                if (!(bits & (1 << (w - 1 - col)))) continue;
                if (scale == 1) pixel(x + col, y + row, color);
                else fill_rect(x + col * scale, y + row * scale, scale, scale, color);
            }
        }
    }
}

static void text(int x, int y, const char *s, u16 color) { text_scaled(x, y, s, color, 1); }

static int str_len(const char *s) { int n = 0; while (s[n]) n++; return n; }

static int text_width(const char *s)
{
    int w = 0;
    for (; *s; s++) w += glyph_width(*s) + 1;
    return w;
}

static void text_center(int y, const char *s, u16 color, int scale)
{
    text_scaled((SCR_W - text_width(s) * scale) / 2, y, s, color, scale);
}

static void number(int x, int y, int v, u16 color)
{
    char buf[12];
    int i = 11;
    buf[11] = 0;
    if (v < 0) v = 0;
    do { buf[--i] = (char)('0' + v % 10); v /= 10; } while (v && i > 0);
    text(x, y, buf + i, color);
}

/* ------------------------------------------------------------ game data */
enum { AB_DASH, AB_JUMP, AB_STEALTH, AB_SHIELD, AB_NOVA, AB_STASIS, AB_SIEGE };
static const char *const ability_name[] = {
    "DASH", "STEALTH JUMP", "STEALTH", "SHIELD", "NOVA BURST", "STASIS FIELD", "SIEGE MODE"
};

#define NUM_MECHS 15
#define FIRST_BOSS 12
typedef struct {
    char name[11];
    u16 hp, speed;      /* speed: 1/256 pixel per tick */
    u8 slots, ability, size;
    u16 color;
} Mech;

static const Mech mechs[NUM_MECHS] = {
    /* light striders */
    { "WISP",       650, 660, 2, AB_DASH,    5, RGB(8, 22, 31) },
    { "HOPPER",     600, 700, 2, AB_JUMP,    5, RGB(12, 28, 12) },
    { "LYNX",       560, 730, 2, AB_STEALTH, 5, RGB(24, 24, 10) },
    { "NEEDLE",     500, 800, 1, AB_DASH,    4, RGB(28, 14, 20) },
    /* medium brawlers */
    { "BULWARK",   1100, 480, 2, AB_SHIELD,  6, RGB(12, 16, 28) },
    { "RAPTOR",     900, 590, 3, AB_DASH,    6, RGB(30, 14, 6) },
    { "WARDEN",    1250, 440, 2, AB_SHIELD,  6, RGB(20, 20, 24) },
    { "VAULTER",    950, 540, 3, AB_JUMP,    6, RGB(6, 26, 22) },
    /* heavy artillery walkers */
    { "COLOSSUS",  1700, 320, 4, AB_SHIELD,  8, RGB(22, 18, 8) },
    { "SPECTRE",   1400, 380, 4, AB_STEALTH, 7, RGB(14, 10, 22) },
    { "HAILSTORM", 1500, 360, 4, AB_DASH,    7, RGB(10, 20, 18) },
    { "MAMMOTH",   1850, 300, 3, AB_SHIELD,  8, RGB(20, 12, 10) },
    /* original boss-tier mechs */
    { "NOVA REX",  2100, 420, 4, AB_NOVA,    8, RGB(31, 10, 4) },
    { "CHRONOS",   1800, 520, 3, AB_STASIS,  7, RGB(10, 31, 31) },
    { "SOVEREIGN", 2400, 340, 4, AB_SIEGE,   9, RGB(31, 26, 6) }
};

#define NUM_WEAPONS 8
typedef struct {
    char name[9];
    u8 dmg, cooldown, speed, life, pellets, homing;
    u16 color;
} Weapon;

static const Weapon weapons[NUM_WEAPONS] = {
    { "MG",        7,  3,  7, 18, 1, 0, C_YELLOW },
    { "CANNON",   30, 13,  6, 28, 1, 0, C_WHITE  },
    { "SHOTGUN",   9, 17,  6,  9, 5, 0, C_ORANGE },
    { "ROCKETS",  24, 17,  4, 45, 1, 1, C_RED    },
    { "FLAK",      9,  9,  6, 16, 3, 0, C_GREY   },
    { "PLASMA",   24, 10,  5, 28, 1, 0, C_PURPLE },
    { "ION",      15,  6,  8, 20, 1, 0, C_CYAN   },
    { "RAILGUN",  75, 28, 11, 22, 1, 0, C_BLUE   }
};

#define NUM_MODULES 5
static const char *const module_name[NUM_MODULES + 1] = {
    "NONE", "ARMOR +15% HP", "SERVOS +SPEED", "CAPACITOR -CD", "UPLINK +ORBITAL", "LOADER +ROF"
};

/* ------------------------------------------------------------ profile */
#define DECK_SIZE 5
#define NONE 255
#define BP_NEEDED 4

typedef struct {
    u16 silver, gold;
    u8 keys[3], pads[3];
    u8 owned[NUM_MECHS], blueprint[NUM_MECHS], mech_weapon[NUM_MECHS];
    u8 weapon_level[NUM_WEAPONS];   /* 0 = not owned */
    u8 modules;                     /* bit mask of unlocked modules */
    u8 module;                      /* equipped, 0 = none */
    u8 deck[DECK_SIZE];
    u8 tutorial_done;
} Profile;

static Profile prof;

#define SAVE_MAGIC 0x4D
static u8 checksum(const u8 *p, u32 n)
{
    u8 s = 0x5A;
    while (n--) s = (u8)((s << 1 | s >> 7) ^ *p++);
    return s;
}

static void save_game(void)
{
    const u8 *p = (const u8 *)&prof;
    u32 i;
    SRAM[0] = 0;
    for (i = 0; i < sizeof prof; i++) SRAM[2 + i] = p[i];
    SRAM[1] = checksum(p, sizeof prof);
    SRAM[0] = SAVE_MAGIC;
}

static int load_game(void)
{
    u8 *p = (u8 *)&prof;
    u32 i;
    if (SRAM[0] != SAVE_MAGIC) return 0;
    for (i = 0; i < sizeof prof; i++) p[i] = SRAM[2 + i];
    return SRAM[1] == checksum(p, sizeof prof);
}

static void new_profile(void)
{
    u8 *p = (u8 *)&prof;
    u32 i;
    for (i = 0; i < sizeof prof; i++) p[i] = 0;
    prof.silver = 300;
    prof.owned[0] = 1;
    prof.weapon_level[0] = 1;
    prof.weapon_level[1] = 1;
    for (i = 0; i < DECK_SIZE; i++) prof.deck[i] = NONE;
    prof.deck[0] = 0;
}

static void add_u16(u16 *v, int n) { int t = *v + n; *v = (u16)(t > 65000 ? 65000 : t); }
static void add_u8(u8 *v, int n)  { int t = *v + n; *v = (u8)(t > 99 ? 99 : t); }

/* ------------------------------------------------------------ battle state */
#define FX(v) ((v) * 256)
#define MAX_UNITS 5        /* unit 0 is the player */
#define MAX_SHOTS 64
#define ARENA_TOP 13
#define GAUGE_MAX 1000

enum { U_PLAYER, U_AI, U_DRONE, U_TURRET, U_DUMMY };

typedef struct {
    int x, y, hp, maxhp;
    int cd, abil_cd, abil_t, shield, flash, stasis;
    u8 alive, kind, mech, weapon, dir, walk;
} Unit;

typedef struct {
    int x, y, vx, vy;
    int dmg;
    u8 life, foe, homing, weapon;
} Shot;

static Unit units[MAX_UNITS];
static Shot shots[MAX_SHOTS];
static int gauge, support_type;      /* 0 = laser, 1 = aegis dome */
static int laser_t, laser_x, laser_y;
static int dome_t, dome_x, dome_y;
static int deck_pos, difficulty, to_spawn, kills;
static int in_tutorial, tut_step, tut_timer, tut_dodge;

#define NUM_WALLS 4
static const struct { u8 x, y, w, h; } walls[NUM_WALLS] = {
    { 52, 44, 24, 10 }, { 164, 44, 24, 10 }, { 52, 112, 24, 10 }, { 164, 112, 24, 10 }
};

static const signed char DX[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
static const signed char DY[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };

static int iabs(int v) { return v < 0 ? -v : v; }

/* fast distance estimate, within a few percent */
static int dist(int dx, int dy)
{
    int a = iabs(dx), b = iabs(dy);
    return a > b ? a + b * 3 / 8 : b + a * 3 / 8;
}

static int dir_of(int dx, int dy)
{
    int ax = iabs(dx), ay = iabs(dy);
    if (ax > 2 * ay) return dx >= 0 ? 0 : 4;
    if (ay > 2 * ax) return dy >= 0 ? 2 : 6;
    if (dx >= 0) return dy >= 0 ? 1 : 7;
    return dy >= 0 ? 3 : 5;
}

static int in_wall(int px, int py, int r)
{
    int i;
    if (in_tutorial) return 0;
    for (i = 0; i < NUM_WALLS; i++)
        if (px + r > walls[i].x && px - r < walls[i].x + walls[i].w &&
            py + r > walls[i].y && py - r < walls[i].y + walls[i].h)
            return 1;
    return 0;
}

static int move_unit(Unit *u, int vx, int vy)
{
    int r = mechs[u->mech].size;
    int airborne = u->abil_t > 0 && mechs[u->mech].ability == AB_JUMP;
    int moved = 0;
    int nx = u->x + vx, ny = u->y + vy;
    if (nx < FX(r)) nx = FX(r);
    if (nx > FX(SCR_W - 1 - r)) nx = FX(SCR_W - 1 - r);
    if (ny < FX(ARENA_TOP + r)) ny = FX(ARENA_TOP + r);
    if (ny > FX(SCR_H - 1 - r)) ny = FX(SCR_H - 1 - r);
    if (nx != u->x && (airborne || !in_wall(nx / 256, u->y / 256, r))) { u->x = nx; moved = 1; }
    if (ny != u->y && (airborne || !in_wall(u->x / 256, ny / 256, r))) { u->y = ny; moved = 1; }
    if (moved) u->walk++;
    return moved;
}

static int hidden(const Unit *u)
{
    int a = mechs[u->mech].ability;
    return u->abil_t > 0 && (a == AB_JUMP || a == AB_STEALTH);
}

static int invulnerable(const Unit *u)
{
    int a = mechs[u->mech].ability;
    return u->abil_t > 0 && (a == AB_JUMP || a == AB_DASH);
}

static void spawn_unit(int slot, int kind, int mech, int px, int py)
{
    Unit *u = &units[slot];
    int hp = mechs[mech].hp;
    if (kind == U_PLAYER && prof.module == 1) hp += hp * 15 / 100;
    if (kind == U_AI) hp = hp * (50 + 20 * difficulty) / 100;
    u->x = FX(px); u->y = FX(py);
    u->hp = u->maxhp = hp;
    u->cd = 30; u->abil_cd = 0; u->abil_t = 0; u->shield = 0; u->flash = 0; u->stasis = 0;
    u->alive = 1; u->kind = (u8)kind; u->mech = (u8)mech;
    u->dir = (u8)(kind == U_PLAYER ? 6 : 2); u->walk = 0;
    u->weapon = (u8)(kind == U_PLAYER ? prof.mech_weapon[mech] : rnd(2 + 2 * difficulty));
}

static void add_shot(int x, int y, int vx, int vy, int dmg, int life, int foe, int homing, int weapon)
{
    int i;
    for (i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &shots[i];
        if (s->life) continue;
        s->x = x; s->y = y; s->vx = vx; s->vy = vy; s->dmg = dmg;
        s->life = (u8)life; s->foe = (u8)foe; s->homing = (u8)homing; s->weapon = (u8)weapon;
        return;
    }
}

/* fire every weapon slot of unit u toward (dx,dy) */
static void fire(Unit *u, int dx, int dy)
{
    const Mech *m = &mechs[u->mech];
    const Weapon *w = &weapons[u->weapon];
    int len = dist(dx, dy), spd = w->speed * 256, vx, vy, i, n, dmg, cd;
    int foe = u->kind != U_PLAYER;
    if (len == 0) { dx = DX[u->dir]; dy = DY[u->dir]; len = dist(dx, dy); }
    vx = dx * spd / len;
    vy = dy * spd / len;
    n = w->pellets > 1 ? w->pellets : m->slots;
    dmg = w->dmg;
    if (w->pellets > 1) dmg *= m->slots;
    cd = w->cooldown;
    if (foe) {
        dmg = dmg * (35 + 20 * difficulty) / 100;
        cd = cd * (5 - difficulty) / 3;
    } else {
        dmg += dmg * (prof.weapon_level[u->weapon] - 1) / 10;
        if (prof.module == 5) cd = cd * 4 / 5;
        if (u->abil_t > 0 && m->ability == AB_SIEGE) cd /= 2;
    }
    for (i = 0; i < n; i++) {
        int off = 2 * i - (n - 1);      /* -(n-1) .. +(n-1) */
        int sx = u->x - vy * off / (w->speed * 2);
        int sy = u->y + vx * off / (w->speed * 2);
        int svx = vx, svy = vy;
        if (w->pellets > 1) { svx -= vy * off / 24; svy += vx * off / 24; sx = u->x; sy = u->y; }
        add_shot(sx, sy, svx, svy, dmg, w->life, foe, w->homing, u->weapon);
    }
    u->cd = cd > 0 ? cd : 1;
    if (u->abil_t > 0 && m->ability == AB_STEALTH) u->abil_t = 0;   /* firing reveals */
}

static int nearest_target(const Unit *from, int want_enemy)
{
    int i, best = -1, bd = 1 << 30;
    for (i = 0; i < MAX_UNITS; i++) {
        const Unit *u = &units[i];
        int d;
        if (!u->alive || (u->kind != U_PLAYER) != want_enemy || hidden(u)) continue;
        d = dist(u->x - from->x, u->y - from->y);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static void damage_unit(Unit *u, int dmg, int from_orbital)
{
    int before = u->hp;
    if (!u->alive || (invulnerable(u) && !from_orbital)) return;
    if (u->shield > 0) {
        int soak = dmg < u->shield ? dmg : u->shield;
        u->shield -= soak;
        dmg -= soak;
    }
    u->hp -= dmg;
    u->flash = 3;
    if (u->kind == U_DUMMY && !from_orbital && u->hp < 1) u->hp = 1;
    if (u->kind == U_PLAYER) {
        if (in_tutorial && u->hp < 100) u->hp = 100;
    } else if (!from_orbital) {
        int gain = before - (u->hp > 0 ? u->hp : 0);
        if (in_tutorial) gain *= 3;
        else if (prof.module == 4) gain = gain * 3 / 2;
        gauge += gain / 2;
        if (gauge > GAUGE_MAX) gauge = GAUGE_MAX;
    }
    if (u->hp <= 0) {
        u->alive = 0;
        if (u->kind == U_AI) kills++;
    }
}

static void use_ability(Unit *u)
{
    int a = mechs[u->mech].ability, i;
    int cd = 150;
    switch (a) {
    case AB_DASH:    u->abil_t = 8;  cd = 75;  break;
    case AB_JUMP:    u->abil_t = 30; cd = 180; break;
    case AB_STEALTH: u->abil_t = 90; cd = 240; break;
    case AB_SHIELD:  u->abil_t = 90; cd = 240; u->shield = u->maxhp / 3; break;
    case AB_NOVA:
        u->abil_t = 10; cd = 300;
        for (i = 0; i < MAX_SHOTS; i++) if (shots[i].foe) shots[i].life = 0;
        for (i = 1; i < MAX_UNITS; i++)
            if (units[i].alive && dist(units[i].x - u->x, units[i].y - u->y) < FX(70))
                damage_unit(&units[i], 450, 0);
        break;
    case AB_STASIS:
        u->abil_t = 20; cd = 360;
        for (i = 1; i < MAX_UNITS; i++) units[i].stasis = 100;
        break;
    default:         u->abil_t = 150; cd = 390; u->hp += u->maxhp / 4;
        if (u->hp > u->maxhp) u->hp = u->maxhp;
        break;
    }
    if (prof.module == 3) cd = cd * 3 / 4;
    if (in_tutorial) cd = 30;
    u->abil_cd = cd;
}

static void call_support(void)
{
    Unit *p = &units[0];
    if (gauge < GAUGE_MAX) return;
    if (support_type == 0) {
        int t = nearest_target(p, 1);
        if (t < 0) return;              /* keep the charge until a target shows */
        laser_x = units[t].x; laser_y = units[t].y;
        laser_t = 30;
    } else {
        dome_x = p->x; dome_y = p->y;
        dome_t = 150;
    }
    gauge = 0;
}

static void update_player(void)
{
    Unit *p = &units[0];
    const Mech *m = &mechs[p->mech];
    int dx = 0, dy = 0, spd = m->speed;
    if (keys_now & K_LEFT) dx--;
    if (keys_now & K_RIGHT) dx++;
    if (keys_now & K_UP) dy--;
    if (keys_now & K_DOWN) dy++;
    if (prof.module == 2) spd += spd / 5;
    if (p->abil_t > 0 && m->ability == AB_SIEGE) spd /= 2;
    if (dx || dy) p->dir = (u8)dir_of(dx, dy);
    if (p->abil_t > 0 && m->ability == AB_DASH) {
        move_unit(p, DX[p->dir] * spd * 4, DY[p->dir] * spd * 4);
    } else {
        if (p->abil_t > 0 && m->ability == AB_JUMP) spd *= 2;
        if (dx && dy) spd = spd * 181 / 256;
        move_unit(p, dx * spd, dy * spd);
    }
    if ((keys_hit & K_B) && p->abil_cd == 0) use_ability(p);
    if ((keys_now & K_A) && p->cd == 0) {
        int t = nearest_target(p, 1);
        if (t >= 0) fire(p, (units[t].x - p->x) / 16, (units[t].y - p->y) / 16);
        else fire(p, DX[p->dir], DY[p->dir]);
    }
    if ((keys_now & (K_L | K_R)) == (K_L | K_R) && (keys_hit & (K_L | K_R))) call_support();
    if ((keys_hit & K_SELECT) && !in_tutorial) support_type ^= 1;
}

static void update_ai(int i)
{
    Unit *u = &units[i], *p = &units[0];
    const Mech *m = &mechs[u->mech];
    int dx = p->x - u->x, dy = p->y - u->y, d = dist(dx, dy), spd;
    int want = FX(u->weapon == 2 ? 36 : 70);
    int mx, my, side = ((frame_count / 180 + (u32)i) & 1) ? 1 : -1;
    if (u->stasis > 0) return;
    if (hidden(p)) {                    /* lost the player: drift around */
        move_unit(u, side * m->speed / 3, 0);
        return;
    }
    u->dir = (u8)dir_of(dx, dy);
    spd = m->speed * (2 + difficulty) / 6;
    if (u->abil_t > 0 && m->ability == AB_DASH) spd *= 3;
    if (d > want + FX(12)) { mx = DX[u->dir]; my = DY[u->dir]; }
    else if (d < want - FX(16)) { mx = -DX[u->dir]; my = -DY[u->dir]; }
    else { mx = -DY[u->dir] * side; my = DX[u->dir] * side; }
    if (!move_unit(u, mx * spd, my * spd) || in_wall((u->x + mx * FX(6)) / 256,
                                                     (u->y + my * FX(6)) / 256, m->size))
        move_unit(u, -my * spd * side, mx * spd * side);
    if (u->cd == 0 && d < FX(120)) {
        int jitter = 6 - 2 * difficulty;
        fire(u, dx / 256 + rnd(2 * jitter + 1) - jitter, dy / 256 + rnd(2 * jitter + 1) - jitter);
        u->cd += rnd(10);
    }
    if (difficulty > 0 && u->abil_cd == 0 && u->hp < u->maxhp * 2 / 3 && m->ability <= AB_SHIELD) {
        use_ability(u);
        u->abil_cd = 300;
    }
}

static void update_shots(void)
{
    int i, j;
    for (i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &shots[i];
        int px, py;
        if (!s->life) continue;
        if (s->homing && (s->life & 3) == 0) {
            Unit probe = units[0];
            int t;
            probe.x = s->x; probe.y = s->y;
            t = nearest_target(&probe, !s->foe);
            if (t >= 0) {
                int dx = (units[t].x - s->x) / 256, dy = (units[t].y - s->y) / 256;
                int len = dist(dx, dy), spd = weapons[s->weapon].speed * 256;
                if (len) {
                    s->vx = (s->vx + dx * spd / len) / 2;
                    s->vy = (s->vy + dy * spd / len) / 2;
                }
            }
        }
        s->x += s->vx; s->y += s->vy; s->life--;
        px = s->x / 256; py = s->y / 256;
        if (px < 0 || px >= SCR_W || py < ARENA_TOP || py >= SCR_H || in_wall(px, py, 1)) {
            s->life = 0;
            continue;
        }
        if (s->foe && dome_t > 0 && dist(s->x - dome_x, s->y - dome_y) < FX(28)) {
            s->life = 0;
            continue;
        }
        for (j = 0; j < MAX_UNITS; j++) {
            Unit *u = &units[j];
            if (!u->alive || (u->kind != U_PLAYER) == s->foe || invulnerable(u)) continue;
            /* swept test so fast rounds cannot skip over small mechs */
            if (dist(s->x - u->x, s->y - u->y) < FX(mechs[u->mech].size + 2) ||
                dist(s->x - s->vx / 2 - u->x, s->y - s->vy / 2 - u->y) < FX(mechs[u->mech].size + 2)) {
                if (s->foe && tut_dodge > 0) tut_dodge = 0;
                damage_unit(u, s->dmg, 0);
                s->life = 0;
                break;
            }
        }
    }
}

static void update_world(void)
{
    int i;
    for (i = 0; i < MAX_UNITS; i++) {
        Unit *u = &units[i];
        if (!u->alive) continue;
        if (u->cd > 0) u->cd--;
        if (u->abil_cd > 0) u->abil_cd--;
        if (u->abil_t > 0 && --u->abil_t == 0) u->shield = 0;
        if (u->flash > 0) u->flash--;
        if (u->stasis > 0) u->stasis--;
    }
    if (units[0].alive) update_player();
    for (i = 1; i < MAX_UNITS; i++)
        if (units[i].alive && units[i].kind == U_AI) update_ai(i);
    update_shots();
    if (laser_t > 0 && --laser_t == 8) {
        for (i = 1; i < MAX_UNITS; i++)
            if (units[i].alive && dist(units[i].x - laser_x, units[i].y - laser_y) < FX(30))
                damage_unit(&units[i], 1200, 1);
    }
    if (dome_t > 0) {
        Unit *p = &units[0];
        dome_t--;
        if (p->alive && dist(p->x - dome_x, p->y - dome_y) < FX(28)) {
            p->hp += p->maxhp / 250 + 1;
            if (p->hp > p->maxhp) p->hp = p->maxhp;
        }
    }
}

/* ------------------------------------------------------------ rendering */
static void draw_mech(int cx, int cy, int mech, int dir, int walk, int enemy, int scale)
{
    const Mech *m = &mechs[mech];
    int s = m->size * scale, fx = DX[dir], fy = DY[dir];
    int step = ((walk >> 2) & 1 ? 2 : -2) * scale;
    int leg = s * 2 / 3 + 1, i, b;
    u16 body = m->color, trim = enemy ? C_RED : C_WHITE;
    /* legs sit on either side of the facing direction and alternate */
    for (i = -1; i <= 1; i += 2) {
        int lx = cx - fy * i * s + fx * step * i / 2;
        int ly = cy + fx * i * s + fy * step * i / 2;
        fill_rect(lx - leg / 2, ly - leg / 2, leg, leg, C_GREY);
        fill_rect(lx - leg / 4 + fx * scale, ly - leg / 4 + fy * scale, leg / 2, leg / 2, C_DGREY);
    }
    /* octagonal hull */
    fill_rect(cx - s, cy - s / 2, 2 * s + 1, s + 1, body);
    fill_rect(cx - s / 2, cy - s, s + 1, 2 * s + 1, body);
    fill_rect(cx - s * 3 / 4, cy - s * 3 / 4, s * 3 / 2 + 1, s * 3 / 2 + 1, body);
    /* weapon barrels */
    for (b = 0; b < m->slots; b++) {
        int off = (2 * b - (m->slots - 1)) * scale * 2;
        for (i = s / 2; i <= s + 3 * scale; i++)
            pixel(cx + fx * i - fy * off, cy + fy * i + fx * off, C_BLACK);
        fill_rect(cx + fx * (s + 3 * scale) - fy * off, cy + fy * (s + 3 * scale) + fx * off,
                  scale + 1, scale + 1, trim);
    }
    /* cockpit */
    fill_rect(cx - scale + fx * s / 3, cy - scale + fy * s / 3, 2 * scale + 1, 2 * scale + 1, trim);
    if (mech >= FIRST_BOSS) frame_rect(cx - s / 2, cy - s / 2, s + 1, s + 1, C_YELLOW);
}

static void bar(int x, int y, int w, int v, int max, u16 color)
{
    int fill = max > 0 ? w * (v > 0 ? v : 0) / max : 0;
    fill_rect(x, y, w, 3, C_DGREY);
    fill_rect(x, y, fill, 3, color);
}

static void draw_battle(void)
{
    int i;
    Unit *p = &units[0];
    fill_rect(0, 0, SCR_W, SCR_H, C_FLOOR);
    for (i = 0; i < SCR_W; i += 24) fill_rect(i, ARENA_TOP, 1, SCR_H - ARENA_TOP, C_GRID);
    for (i = ARENA_TOP + 24; i < SCR_H; i += 24) fill_rect(0, i, SCR_W, 1, C_GRID);
    if (!in_tutorial)
        for (i = 0; i < NUM_WALLS; i++) {
            fill_rect(walls[i].x, walls[i].y, walls[i].w, walls[i].h, C_DGREY);
            frame_rect(walls[i].x, walls[i].y, walls[i].w, walls[i].h, C_GREY);
        }
    if (dome_t > 0) {
        ring(dome_x / 256, dome_y / 256, 28, C_CYAN);
        ring(dome_x / 256, dome_y / 256, 26 - (dome_t & 3), C_BLUE);
    }
    for (i = MAX_UNITS - 1; i >= 0; i--) {
        Unit *u = &units[i];
        int x = u->x / 256, y = u->y / 256, s;
        if (!u->alive) continue;
        s = mechs[u->mech].size;
        if (hidden(u)) {                      /* cloaked: outline only */
            ring(x, y, s + (mechs[u->mech].ability == AB_JUMP ? 4 : 0), mechs[u->mech].color);
        } else if (u->kind == U_DRONE) {
            fill_rect(x - 4, y - 4, 9, 9, C_ORANGE);
            frame_rect(x - 7, y - 7, 15, 15, C_RED);
        } else if (u->kind == U_DUMMY) {
            fill_rect(x - 11, y - 11, 23, 23, u->flash ? C_WHITE : C_GREY);
            ring(x, y, 8, C_RED); ring(x, y, 4, C_RED);
        } else {
            draw_mech(x, y, u->mech, u->dir, u->walk, u->kind != U_PLAYER, 1);
            if (u->flash) ring(x, y, s + 2, C_WHITE);
            if (u->shield > 0) ring(x, y, s + 5, C_CYAN);
            if (u->stasis > 0) frame_rect(x - s - 4, y - s - 4, 2 * s + 9, 2 * s + 9, C_PURPLE);
        }
        if (i) bar(x - 8, y - s - 8, 17, u->hp, u->maxhp, C_RED);
    }
    for (i = 0; i < MAX_SHOTS; i++) {
        const Shot *s = &shots[i];
        int x, y;
        if (!s->life) continue;
        x = s->x / 256; y = s->y / 256;
        fill_rect(x - 1, y - 1, 2 + (s->dmg > 25), 2 + (s->dmg > 25), weapons[s->weapon].color);
        pixel(x - s->vx / 512, y - s->vy / 512, s->foe ? C_RED : C_GREEN);
    }
    if (laser_t > 0) {
        int x = laser_x / 256, y = laser_y / 256;
        if (laser_t > 8) {
            ring(x, y, laser_t + 6, C_CYAN);
            fill_rect(x, ARENA_TOP, 1, y - ARENA_TOP, C_CYAN);
        } else {
            fill_rect(x - laser_t, ARENA_TOP, 2 * laser_t + 1, y - ARENA_TOP, C_CYAN);
            fill_rect(x - laser_t / 2, ARENA_TOP, laser_t + 1, y - ARENA_TOP, C_WHITE);
            ring(x, y, 30, C_WHITE);
        }
    }
    /* HUD */
    fill_rect(0, 0, SCR_W, ARENA_TOP - 1, C_BLACK);
    text(2, 1, mechs[p->mech].name, C_WHITE);
    bar(2, 8, 60, p->hp, p->maxhp, C_GREEN);
    text(68, 1, p->abil_cd ? "B:RECHARGE" : "B:READY", p->abil_cd ? C_GREY : C_YELLOW);
    text(68, 7, ability_name[mechs[p->mech].ability], C_GREY);
    text(122, 1, support_type ? "AEGIS" : "LASER", C_CYAN);
    bar(122, 8, 50, gauge, GAUGE_MAX, C_CYAN);
    if (gauge >= GAUGE_MAX && (frame_count & 16)) text(146, 1, "L+R!", C_WHITE);
    if (!in_tutorial) {
        text(184, 1, "FOES", C_GREY);
        number(204, 1, to_spawn, C_WHITE);
        for (i = 1; i < MAX_UNITS; i++) if (units[i].alive) fill_rect(208 + i * 6, 1, 4, 5, C_RED);
        text(184, 7, "DECK", C_GREY);
        for (i = 0; i < DECK_SIZE; i++)
            fill_rect(204 + i * 6, 7, 4, 4,
                      prof.deck[i] != NONE && i >= deck_pos ? C_GREEN : C_DGREY);
    }
}

/* ------------------------------------------------------------ shared UI */
static void panel(const char *title)
{
    fill_rect(0, 0, SCR_W, SCR_H, C_FLOOR);
    fill_rect(0, 0, SCR_W, 11, C_DGREEN);
    text(4, 3, title, C_WHITE);
}

static void wallet(void)
{
    text(110, 3, "SILVER", C_GREY); number(138, 3, prof.silver, C_WHITE);
    text(174, 3, "GOLD", C_YELLOW); number(194, 3, prof.gold, C_YELLOW);
}

/* show a message box until A is pressed */
static void message(const char *title, const char *line1, const char *line2, u16 color)
{
    for (;;) {
        fill_rect(16, 46, 208, 68, C_BLACK);
        frame_rect(16, 46, 208, 68, color);
        text_center(54, title, color, 2);
        text_center(72, line1, C_WHITE, 1);
        text_center(84, line2, C_WHITE, 1);
        text_center(102, "PRESS A", C_GREY, 1);
        present();
        if (keys_hit & K_A) break;
    }
}

static void reset_battle(void)
{
    int i;
    for (i = 0; i < MAX_UNITS; i++) { units[i].alive = 0; units[i].stasis = 0; }
    for (i = 0; i < MAX_SHOTS; i++) shots[i].life = 0;
    gauge = 0; laser_t = 0; dome_t = 0; support_type = 0; kills = 0; tut_dodge = 0;
}

/* ------------------------------------------------------------ tutorial */
#define BEACON_X 190
#define BEACON_Y 60

static void tutorial_enter(int step)
{
    int i;
    tut_step = step;
    tut_timer = 0;
    tut_dodge = 0;
    for (i = 1; i < MAX_UNITS; i++) units[i].alive = 0;
    for (i = 0; i < MAX_SHOTS; i++) shots[i].life = 0;
    if (step == 1) {
        spawn_unit(1, U_DRONE, 0, 120, 45);
        units[1].hp = units[1].maxhp = 90;
    } else if (step == 2) {
        spawn_unit(1, U_TURRET, 4, 214, 40);
        units[1].hp = units[1].maxhp = 30000;
        units[1].dir = 4;
    } else if (step == 3) {
        spawn_unit(1, U_DUMMY, 8, 120, 50);
        units[1].hp = units[1].maxhp = 1100;
        gauge = 0;
    }
}

static void tutorial_update(void)
{
    Unit *p = &units[0];
    tut_timer++;
    switch (tut_step) {
    case 0:
        if (dist(p->x - FX(BEACON_X), p->y - FX(BEACON_Y)) < FX(10)) tutorial_enter(1);
        break;
    case 1:
        if (!units[1].alive) tutorial_enter(2);
        break;
    case 2: {
        Unit *t = &units[1];
        int i, near = 0;
        /* the turret cannot be destroyed or block the lesson */
        t->hp = t->maxhp;
        if (tut_timer % 50 == 25) {
            int dx = (p->x - t->x) / 256, dy = (p->y - t->y) / 256, len = dist(dx, dy);
            if (len) add_shot(t->x, t->y, dx * 640 / len, dy * 640 / len, 40, 110, 1, 0, 3);
        }
        for (i = 0; i < MAX_SHOTS; i++)
            if (shots[i].life && shots[i].foe && dist(shots[i].x - p->x, shots[i].y - p->y) < FX(70))
                near = 1;
        /* a B press with a rocket close by counts if no hit lands for one second */
        if ((keys_hit & K_B) && near && p->abil_t > 0) tut_dodge = 30;
        else if (tut_dodge > 0 && --tut_dodge == 0) tutorial_enter(3);
        break;
    }
    default:
        if (!units[1].alive && laser_t == 0) tut_step = 4;
        break;
    }
}

static void tutorial_overlay(void)
{
    static const char *const prompt[4][2] = {
        { "1/4 MOVE: USE THE D-PAD TO WALK", "ONTO THE GLOWING GREEN BEACON." },
        { "2/4 FIRE: HOLD A TO SHOOT.", "DESTROY THE TARGET DRONE." },
        { "3/4 DODGE: WHEN A ROCKET IS CLOSE,", "PRESS B TO DASH. STEER WITH THE D-PAD." },
        { "4/4 ORBITAL: SHOOT THE DUMMY TO CHARGE", "THE GAUGE, THEN PRESS L+R TOGETHER." }
    };
    if (tut_step == 0) {
        ring(BEACON_X, BEACON_Y, 9 + (int)((frame_count >> 3) & 3), C_GREEN);
        ring(BEACON_X, BEACON_Y, 5, C_GREEN);
        fill_rect(BEACON_X - 2, BEACON_Y - 2, 5, 5, C_GREEN);
    }
    if (tut_step > 3) return;
    fill_rect(2, 140, 236, 19, C_BLACK);
    frame_rect(2, 140, 236, 19, C_GREEN);
    text(6, 143, prompt[tut_step][0], C_WHITE);
    text(6, 151, (tut_step == 3 && gauge >= GAUGE_MAX) ? "GAUGE FULL! PRESS L+R NOW!"
                 : prompt[tut_step][1], C_YELLOW);
}

static void run_tutorial(void)
{
    u8 saved_module = prof.module;
    int quit = 0;
    in_tutorial = 1;
    difficulty = 0;
    prof.module = 0;
    reset_battle();
    spawn_unit(0, U_PLAYER, 0, 50, 112);     /* always the starter WISP */
    units[0].weapon = 0;
    tutorial_enter(0);
    while (tut_step < 4) {
        update_world();
        tutorial_update();
        draw_battle();
        tutorial_overlay();
        if (prof.tutorial_done) text(190, 15, "START:EXIT", C_GREY);
        present();
        if ((keys_hit & K_START) && prof.tutorial_done) { quit = 1; break; }
    }
    prof.module = saved_module;
    in_tutorial = 0;
    if (quit) return;
    if (!prof.tutorial_done) {
        prof.tutorial_done = 1;
        add_u8(&prof.keys[0], 1);
        add_u8(&prof.pads[0], 1);
        save_game();
        message("COMPLETE!", "REWARD: 1 BRONZE BLACK MARKET KEY", "AND 1 COMMON DATA PAD", C_GREEN);
    } else {
        message("COMPLETE!", "TRAINING REFRESHED.", "REWARD ALREADY CLAIMED.", C_GREEN);
    }
}

/* ------------------------------------------------------------ arena battle */
static void spawn_enemy(void)
{
    static const u8 lo[3] = { 0, 0, 4 }, count[3] = { 4, 8, 11 };
    static const u8 sx[4] = { 24, 215, 120, 215 }, sy[4] = { 30, 30, 28, 140 };
    int i, slot, best = 0, bd = -1;
    for (slot = 1; slot < 2 + (difficulty > 0) + (difficulty > 1); slot++)
        if (!units[slot].alive) break;
    if (slot >= 2 + (difficulty > 0) + (difficulty > 1)) return;
    for (i = 0; i < 4; i++) {                /* spawn far from the player */
        int d = dist(FX(sx[i]) - units[0].x, FX(sy[i]) - units[0].y) + rnd(FX(40));
        if (d > bd) { bd = d; best = i; }
    }
    spawn_unit(slot, U_AI, lo[difficulty] + rnd(count[difficulty]), sx[best], sy[best]);
    to_spawn--;
}

static int deck_next(int from)
{
    while (from < DECK_SIZE && prof.deck[from] == NONE) from++;
    return from;
}

static void battle_rewards(int won)
{
    int silver = won ? 200 * (difficulty + 1) : 40 * kills;
    add_u16(&prof.silver, silver);
    if (won) {
        int pad = difficulty;
        if (pad < 2 && rnd(4) == 0) pad++;
        add_u8(&prof.pads[pad], 1);
        add_u8(&prof.keys[difficulty], 1);
        add_u16(&prof.gold, 5 + 10 * difficulty);
    }
    save_game();
}

static void run_battle(void)
{
    static const u8 total[3] = { 4, 6, 8 };
    int spawn_wait = 0, result = -1, i;
    reset_battle();
    deck_pos = deck_next(0);
    spawn_unit(0, U_PLAYER, prof.deck[deck_pos], 120, 140);
    to_spawn = total[difficulty];
    spawn_enemy();
    while (result < 0) {
        int alive = 0;
        if (keys_hit & K_START) {
            for (;;) {
                draw_battle();
                fill_rect(50, 60, 140, 38, C_BLACK);
                frame_rect(50, 60, 140, 38, C_WHITE);
                text_center(66, "PAUSED", C_WHITE, 2);
                text_center(82, "START: RESUME  SELECT: RETREAT", C_GREY, 1);
                present();
                if (keys_hit & K_START) break;
                if (keys_hit & K_SELECT) return;
            }
            keys_hit = 0;
        }
        update_world();
        if (to_spawn > 0 && ++spawn_wait > 60) { spawn_enemy(); spawn_wait = 0; }
        for (i = 1; i < MAX_UNITS; i++) alive += units[i].alive;   /* after spawning */
        if (!units[0].alive) {
            deck_pos = deck_next(deck_pos + 1);
            if (deck_pos >= DECK_SIZE) result = 0;
            else {
                spawn_unit(0, U_PLAYER, prof.deck[deck_pos], 120, 140);
                units[0].abil_t = mechs[units[0].mech].ability == AB_DASH ? 8 : 0;
                for (i = 0; i < MAX_SHOTS; i++) shots[i].life = 0;
            }
        } else if (to_spawn == 0 && alive == 0) result = 1;
        draw_battle();
        present();
    }
    battle_rewards(result);
    if (result) message("VICTORY", "SILVER, GOLD, A KEY AND", "A DATA PAD RECOVERED.", C_GREEN);
    else message("DEFEAT", "YOUR DECK WAS DESTROYED.", "SALVAGE SILVER RECOVERED.", C_RED);
}

static void launch_menu(void)
{
    static const char *const name[3] = { "RECRUIT", "VETERAN", "ACE" };
    static const char *const info[3] = {
        "4 LIGHT FOES. BRONZE KEY + PAD.", "6 MIXED FOES. SILVER KEY + PAD.",
        "8 HEAVY AND BOSS FOES. GOLD KEY + PAD."
    };
    for (;;) {
        int i;
        panel("LAUNCH INTO ARENA");
        for (i = 0; i < 3; i++) {
            u16 c = i == difficulty ? C_YELLOW : C_GREY;
            text_scaled(80, 30 + i * 18, name[i], c, 2);
            if (i == difficulty) text_scaled(66, 30 + i * 18, ">", c, 2);
        }
        text_center(96, info[difficulty], C_WHITE, 1);
        text_center(118, "IN BATTLE: A FIRE  B ABILITY  L+R ORBITAL", C_CYAN, 1);
        text_center(128, "SELECT: LASER / AEGIS   START: PAUSE", C_CYAN, 1);
        text_center(148, "A: DEPLOY   B: BACK", C_GREY, 1);
        present();
        if (keys_hit & K_UP) difficulty = (difficulty + 2) % 3;
        if (keys_hit & K_DOWN) difficulty = (difficulty + 1) % 3;
        if (keys_hit & K_B) return;
        if (keys_hit & K_A) { run_battle(); return; }
    }
}

/* ------------------------------------------------------------ black market */
static void str_copy(char *d, const char *s) { while ((*d++ = *s++) != 0) { } }
static void str_cat(char *d, const char *s) { str_copy(d + str_len(d), s); }

static void grant_mech(int m, char *out)
{
    if (!prof.owned[m]) {
        prof.owned[m] = 1;
        str_copy(out, "NEW MECH: ");
        str_cat(out, mechs[m].name);
    } else {
        add_u16(&prof.silver, 250);
        str_copy(out, mechs[m].name);
        str_cat(out, " DUPLICATE: +250 SILVER");
    }
}

static void grant_weapon(int w, char *out)
{
    if (!prof.weapon_level[w]) {
        prof.weapon_level[w] = 1;
        str_copy(out, "NEW WEAPON: ");
    } else if (prof.weapon_level[w] < 5) {
        prof.weapon_level[w]++;
        str_copy(out, "WEAPON UPGRADED: ");
    } else {
        add_u16(&prof.silver, 150);
        str_copy(out, "+150 SILVER FOR MAXED ");
    }
    str_cat(out, weapons[w].name);
}

/* tier 0 bronze, 1 silver, 2 gold. Boss mechs never drop from crates. */
static void open_crate(int tier)
{
    static const u8 mech_chance[3] = { 15, 30, 50 };
    static const u8 mech_lo[3] = { 1, 2, 4 }, mech_n[3] = { 5, 8, 8 };
    static const u8 wpn_lo[3] = { 0, 2, 3 }, wpn_n[3] = { 4, 4, 5 };
    static const u16 silver_base[3] = { 100, 300, 700 };
    char item[48], cash[48];
    if (rnd(100) < mech_chance[tier]) grant_mech(mech_lo[tier] + rnd(mech_n[tier]), item);
    else grant_weapon(wpn_lo[tier] + rnd(wpn_n[tier]), item);
    add_u16(&prof.silver, silver_base[tier] + rnd(100));
    str_copy(cash, "PLUS A SILVER PAYOUT");
    if (tier > 0) {
        add_u16(&prof.gold, tier * 10);
        str_copy(cash, "PLUS SILVER AND GOLD");
    }
    save_game();
    message("CRATE OPEN", item, cash, C_YELLOW);
}

static void market_menu(void)
{
    static const char *const name[3] = { "BRONZE CRATE", "SILVER CRATE", "GOLD CRATE" };
    static const char *const odds[3] = {
        "15% MECH, ELSE WEAPON. +SILVER", "30% MECH, ELSE WEAPON. +SILVER, GOLD",
        "50% MECH, ELSE WEAPON. +SILVER, GOLD"
    };
    static const u16 tint[3] = { RGB(22, 13, 5), RGB(23, 24, 26), RGB(31, 26, 6) };
    static const u16 price[3] = { 500, 1500, 60 };   /* silver, silver, gold */
    int sel = 0;
    for (;;) {
        int i;
        panel("BLACK MARKET");
        wallet();
        for (i = 0; i < 3; i++) {
            int y = 20 + i * 34;
            fill_rect(14, y, 30, 22, tint[i]);
            fill_rect(14, y + 9, 30, 3, C_DGREY);
            fill_rect(27, y + 7, 4, 7, C_WHITE);
            if (i == sel) frame_rect(8, y - 4, 224, 30, C_WHITE);
            text(52, y + 1, name[i], tint[i]);
            text(120, y + 1, "KEYS:", C_GREY); number(142, y + 1, prof.keys[i], C_WHITE);
            text(160, y + 1, "BUY:", C_GREY); number(178, y + 1, price[i], C_WHITE);
            text(200, y + 1, i == 2 ? "GOLD" : "SILVER", C_GREY);
            text(52, y + 12, odds[i], C_GREY);
        }
        text_center(132, "DUPLICATE MECHS PAY SILVER", C_GREY, 1);
        text_center(148, "A: OPEN   SELECT: BUY KEY   B: BACK", C_GREY, 1);
        present();
        if (keys_hit & K_UP) sel = (sel + 2) % 3;
        if (keys_hit & K_DOWN) sel = (sel + 1) % 3;
        if (keys_hit & K_B) return;
        if (keys_hit & K_SELECT) {
            u16 *money = sel == 2 ? &prof.gold : &prof.silver;
            if (*money >= price[sel] && prof.keys[sel] < 99) {
                *money = (u16)(*money - price[sel]);
                prof.keys[sel]++;
                save_game();
            }
        }
        if ((keys_hit & K_A) && prof.keys[sel]) {
            prof.keys[sel]--;
            open_crate(sel);
        }
    }
}

/* ------------------------------------------------------------ data pads */
/* returns a mech in [lo, lo+n) still locked, or -1 */
static int locked_mech(int lo, int n)
{
    int i, start = rnd(n);
    for (i = 0; i < n; i++) {
        int m = lo + (start + i) % n;
        if (!prof.owned[m]) return m;
    }
    return -1;
}

static void decrypt_pad(int tier)
{
    static const u8 parts[3] = { 1, 2, 2 }, module_chance[3] = { 20, 35, 40 };
    char line1[48], line2[48];
    int m = -1;
    line2[0] = 0;
    if (rnd(100) < module_chance[tier] && prof.modules != (1 << NUM_MODULES) - 1) {
        int k = rnd(NUM_MODULES);
        while (prof.modules & (1 << k)) k = (k + 1) % NUM_MODULES;
        prof.modules = (u8)(prof.modules | (1 << k));
        str_copy(line1, "PILOT MODULE UNLOCKED");
        str_copy(line2, module_name[k + 1]);
    } else {
        if (tier == 2) m = locked_mech(FIRST_BOSS, NUM_MECHS - FIRST_BOSS);
        if (m < 0 && tier > 0) m = locked_mech(4, 8);
        if (m < 0) m = locked_mech(1, 11);
        if (m < 0) {
            add_u16(&prof.silver, 200 * (tier + 1));
            str_copy(line1, "NO NEW BLUEPRINTS LEFT");
            str_copy(line2, "SOLD FOR SILVER");
        } else {
            add_u8(&prof.blueprint[m], parts[tier]);
            str_copy(line1, "BLUEPRINT: ");
            str_cat(line1, mechs[m].name);
            if (prof.blueprint[m] >= BP_NEEDED) {
                prof.owned[m] = 1;
                str_copy(line2, "COMPLETE! MECH UNLOCKED");
            } else {
                char frag[] = "FRAGMENTS 0/4";
                frag[10] = (char)('0' + prof.blueprint[m]);
                str_copy(line2, frag);
            }
        }
    }
    save_game();
    message("DECRYPTED", line1, line2, C_CYAN);
}

static void pad_menu(void)
{
    static const char *const name[3] = { "COMMON DATA PAD", "RARE DATA PAD", "ELITE DATA PAD" };
    static const char *const info[3] = {
        "1 BLUEPRINT FRAGMENT OR A MODULE", "2 FRAGMENTS (MEDIUM/HEAVY) OR MODULE",
        "2 FRAGMENTS (BOSS FIRST) OR MODULE"
    };
    static const u16 tint[3] = { C_GREY, C_BLUE, C_PURPLE };
    int sel = 0;
    for (;;) {
        int i, t;
        panel("DATA PAD DECRYPTION");
        for (i = 0; i < 3; i++) {
            int y = 22 + i * 34;
            fill_rect(16, y, 24, 24, C_DGREY);
            frame_rect(16, y, 24, 24, tint[i]);
            fill_rect(20, y + 5, 16, 9, tint[i]);
            if (i == sel) frame_rect(8, y - 4, 224, 32, C_WHITE);
            text(52, y + 3, name[i], C_WHITE);
            text(150, y + 3, "HELD:", C_GREY); number(174, y + 3, prof.pads[i], C_YELLOW);
            text(52, y + 15, info[i], C_GREY);
        }
        text_center(148, "A: DECRYPT   B: BACK", C_GREY, 1);
        present();
        if (keys_hit & K_UP) sel = (sel + 2) % 3;
        if (keys_hit & K_DOWN) sel = (sel + 1) % 3;
        if (keys_hit & K_B) return;
        if ((keys_hit & K_A) && prof.pads[sel]) {
            prof.pads[sel]--;
            for (t = 0; t < 45; t++) {
                fill_rect(40, 60, 160, 36, C_BLACK);
                frame_rect(40, 60, 160, 36, tint[sel]);
                text_center(68, "DECRYPTING...", C_CYAN, 1);
                bar(56, 82, 128, t, 44, C_CYAN);
                present();
            }
            decrypt_pad(sel);
        }
    }
}

/* ------------------------------------------------------------ hangar */
static int deck_slot(int mech)
{
    int i;
    for (i = 0; i < DECK_SIZE; i++) if (prof.deck[i] == mech) return i;
    return -1;
}

static void toggle_deck(int m)
{
    int s = deck_slot(m), i, used = 0;
    if (!prof.owned[m]) return;
    for (i = 0; i < DECK_SIZE; i++) used += prof.deck[i] != NONE;
    if (s >= 0) {
        if (used > 1) prof.deck[s] = NONE;
    } else {
        for (i = 0; i < DECK_SIZE; i++)
            if (prof.deck[i] == NONE) { prof.deck[i] = (u8)m; break; }
    }
}

static void cycle_weapon(int m, int step)
{
    int w = prof.mech_weapon[m];
    do w = (w + step + NUM_WEAPONS) % NUM_WEAPONS; while (!prof.weapon_level[w]);
    prof.mech_weapon[m] = (u8)w;
}

static void cycle_module(void)
{
    int k = prof.module;
    do k = (k + 1) % (NUM_MODULES + 1); while (k && !(prof.modules & (1 << (k - 1))));
    prof.module = (u8)k;
}

static void draw_hangar(int sel)
{
    const Mech *m = &mechs[sel];
    int i;
    panel("HANGAR");
    wallet();
    for (i = 0; i < NUM_MECHS; i++) {
        int y = 14 + i * 8;
        u16 c = !prof.owned[i] ? C_DGREY : i >= FIRST_BOSS ? C_YELLOW : C_WHITE;
        if (i == sel) {
            fill_rect(2, y - 1, 66, 7, C_DGREEN);
            if (!prof.owned[i]) c = C_GREY;
        }
        text(5, y, mechs[i].name, c);
        if (deck_slot(i) >= 0) number(60, y, deck_slot(i) + 1, C_GREEN);
    }
    frame_rect(74, 14, 60, 52, C_GREY);
    draw_mech(104, 40, sel, 6, (int)(frame_count >> 2), 0, 2);
    text(140, 16, m->name, m->color);
    text(140, 26, "HP", C_GREY);     number(172, 26, m->hp, C_WHITE);
    bar(196, 27, 40, m->hp, 2400, C_GREEN);
    text(140, 34, "SPEED", C_GREY);  number(172, 34, m->speed / 10, C_WHITE);
    bar(196, 35, 40, m->speed, 800, C_YELLOW);
    text(140, 42, "SLOTS", C_GREY);  number(172, 42, m->slots, C_WHITE);
    for (i = 0; i < 4; i++) fill_rect(196 + i * 10, 42, 8, 5, i < m->slots ? C_ORANGE : C_DGREY);
    text(140, 54, "B-ABILITY", C_GREY);
    text(180, 54, ability_name[m->ability], C_CYAN);

    text(74, 72, "WEAPON <>", C_GREY);
    text(118, 72, weapons[prof.mech_weapon[sel]].name, weapons[prof.mech_weapon[sel]].color);
    text(160, 72, "LV", C_GREY);
    number(170, 72, prof.weapon_level[prof.mech_weapon[sel]], C_WHITE);
    text(74, 82, "PILOT", C_GREY);
    text(118, 82, module_name[prof.module], C_WHITE);
    if (!prof.owned[sel]) {
        text(74, 94, "LOCKED - BLUEPRINT", C_RED);
        number(150, 94, prof.blueprint[sel], C_WHITE);
        text(154, 94, "/4", C_WHITE);
    } else
        text(74, 94, deck_slot(sel) >= 0 ? "IN BATTLE DECK" : "READY TO EQUIP",
             deck_slot(sel) >= 0 ? C_GREEN : C_GREY);

    text(74, 106, "BATTLE DECK", C_WHITE);
    for (i = 0; i < DECK_SIZE; i++) {
        int x = 74 + i * 33;
        frame_rect(x, 114, 30, 28, C_GREY);
        if (prof.deck[i] != NONE) draw_mech(x + 15, 128, prof.deck[i], 6, 0, 0, 1);
        else number(x + 14, 126, i + 1, C_DGREY);
    }
    text(74, 146, "A:EQUIP  SELECT:PILOT", C_GREY);
    text(74, 153, "START: BATTLE / MARKET / PADS", C_YELLOW);
}

/* returns 1 to quit the menu */
static int hangar_menu(void)
{
    static const char *const item[5] = {
        "LAUNCH BATTLE", "BLACK MARKET", "DATA PADS", "REPLAY TUTORIAL", "BACK TO HANGAR"
    };
    int sel = 0;
    for (;;) {
        int i;
        fill_rect(56, 36, 128, 90, C_BLACK);
        frame_rect(56, 36, 128, 90, C_GREEN);
        for (i = 0; i < 5; i++) {
            text(78, 46 + i * 15, item[i], i == sel ? C_YELLOW : C_GREY);
            if (i == sel) text(68, 46 + i * 15, ">", C_YELLOW);
        }
        present();
        if (keys_hit & K_UP) sel = (sel + 4) % 5;
        if (keys_hit & K_DOWN) sel = (sel + 1) % 5;
        if (keys_hit & (K_B | K_START)) return 0;
        if (keys_hit & K_A) {
            if (sel == 0) launch_menu();
            else if (sel == 1) market_menu();
            else if (sel == 2) pad_menu();
            else if (sel == 3) run_tutorial();
            return 1;
        }
    }
}

static void hangar(void)
{
    int sel = 0;
    for (;;) {
        draw_hangar(sel);
        present();
        if (keys_hit & K_UP) sel = (sel + NUM_MECHS - 1) % NUM_MECHS;
        if (keys_hit & K_DOWN) sel = (sel + 1) % NUM_MECHS;
        if (keys_hit & K_LEFT) { cycle_weapon(sel, -1); save_game(); }
        if (keys_hit & K_RIGHT) { cycle_weapon(sel, 1); save_game(); }
        if (keys_hit & K_A) { toggle_deck(sel); save_game(); }
        if (keys_hit & K_SELECT) { cycle_module(); save_game(); }
        if (keys_hit & K_START) {
            draw_hangar(sel);
            hangar_menu();
        }
    }
}

/* ------------------------------------------------------------ boot */
static void title_screen(int has_save)
{
    int erase = 0;
    for (;;) {
        fill_rect(0, 0, SCR_W, SCR_H, C_FLOOR);
        text_center(20, "MECH ARENA", C_CYAN, 4);
        text_center(46, "ORBITAL WALKERS", C_GREY, 2);
        draw_mech(60, 92, 0, 0, (int)(frame_count >> 2), 0, 2);
        draw_mech(180, 92, 8, 4, (int)(frame_count >> 2), 1, 2);
        if (frame_count & 32) text_center(122, "PRESS START", C_WHITE, 2);
        if (has_save)
            text_center(146, erase ? "ERASE SAVE? A: YES  B: NO" : "SELECT: NEW GAME",
                        erase ? C_RED : C_GREY, 1);
        present();
        if (erase) {
            if (keys_hit & K_A) { new_profile(); save_game(); break; }
            if (keys_hit & K_B) erase = 0;
        } else {
            if (keys_hit & (K_START | K_A)) break;
            if ((keys_hit & K_SELECT) && has_save) erase = 1;
        }
    }
    rng_state ^= frame_count * 2654435761u;
    if (!rng_state) rng_state = 1;
}

int main(void)
{
    int has_save;
    REG_WAITCNT = 0x4317;            /* faster ROM access + prefetch */
    REG_DISPCNT = 0x0403;            /* mode 3, BG2 */
    has_save = load_game();
    if (!has_save) new_profile();
    title_screen(has_save);
    if (!prof.tutorial_done) run_tutorial();   /* new game */
    for (;;) hangar();
}
