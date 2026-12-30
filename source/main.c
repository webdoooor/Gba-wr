#include <tonc.h>
#include <stdlib.h>

typedef enum {
    STATE_TUTORIAL,
    STATE_HANGAR,
    STATE_BLACK_MARKET,
    STATE_BATTLE
} GameState;

typedef struct {
    const char* name;
    int max_hp;
    int speed;
    int fire_rate;
    u8 primary_col;
    u8 accent_col;
    u8 weapon_col;
    bool unlocked;
} MechSpec;

enum {
    PAL_BG_DARK = 1, PAL_BG_GRID, PAL_WALL_TOP, PAL_WALL_FRONT,
    PAL_SHADOW, PAL_METAL_DARK, PAL_METAL_LIGHT,
    PAL_COSSACK, PAL_GRIFFIN, PAL_LANCELOT, PAL_SPECTRE, PAL_HAECHI, PAL_ARES,
    PAL_ENEMY_RED, PAL_ENEMY_DARK,
    PAL_GOLD, PAL_SILVER, PAL_BRONZE, PAL_CYAN, PAL_WHITE, PAL_GREEN, PAL_ORANGE, PAL_UI_BG
};

MechSpec MECHS_2018[6] = {
    {"Cossack",  70,  3, 16, PAL_COSSACK,  PAL_METAL_LIGHT, PAL_BRONZE, true},
    {"Griffin",  120, 2, 13, PAL_GRIFFIN,  PAL_CYAN,        PAL_SILVER, true},
    {"Lancelot", 180, 1, 11, PAL_LANCELOT, PAL_GOLD,        PAL_ORANGE, true},
    {"Spectre",  100, 3, 9,  PAL_SPECTRE,  PAL_WHITE,       PAL_CYAN,   false},
    {"Haechi",   130, 3, 11, PAL_HAECHI,   PAL_CYAN,        PAL_GOLD,   false},
    {"Ares",     115, 2, 8,  PAL_ARES,     PAL_GOLD,        PAL_WHITE,  false}
};

typedef struct {
    int x, y;
    int hp, max_hp;
    int vx, vy;
    int cooldown;
    int ability_timer;
    int anim_tick;
    int mech_idx;
} Robot;

typedef struct {
    int x, y, vx, vy;
    bool active;
    bool from_player;
    u8 color;
} Projectile;

typedef struct {
    int x, y, vx, vy, life;
    u8 color;
} Particle;

#define MAX_BULLETS 32
#define MAX_PARTICLES 24
Projectile bullets[MAX_BULLETS];
Particle particles[MAX_PARTICLES];

GameState state = STATE_TUTORIAL;
int tutorial_step = 0;
int selected_mech = 1;
int selected_chest = 0;
int keys = 150;
int gold_au = 500;
int reward_flash = 0;
int last_reward_type = 0;

Robot player;
Robot enemy;

int ost_timer = 0;
int ost_step = 0;
const u16 OST_BASS[16] = {
    262, 262, 330, 262, 392, 392, 330, 294,
    262, 262, 330, 392, 523, 494, 392, 330
};
const u16 OST_LEAD[16] = {
    1046, 0, 1175, 1318, 1568, 0, 1318, 1175,
    1046, 1318, 1568, 1760, 2093, 0, 1568, 1318
};

void init_sound() {
    REG_SNDSTAT = SSTAT_ENABLE;
    REG_SNDDMGCNT = SDMG_BUILD_LR(SDMG_SQR1 | SDMG_SQR2 | SDMG_NOISE, 7);
    REG_SNDDSCNT = SDS_DMG100;
}

void sfx_shoot() {
    REG_SND1SWEEP = SSW_INC | SSW_SHIFT(3) | SSW_TIME(2);
    REG_SND1CNT = SSQR_DUTY1_2 | SSQR_IVOL(12) | SSQR_DEC | SSQR_TIME(1);
    REG_SND1FREQ = SFREQ_RESET | 1650;
}

void sfx_jump_or_dash() {
    REG_SND1SWEEP = SSW_DEC | SSW_SHIFT(2) | SSW_TIME(4);
    REG_SND1CNT = SSQR_DUTY1_4 | SSQR_IVOL(13) | SSQR_DEC | SSQR_TIME(3);
    REG_SND1FREQ = SFREQ_RESET | 900;
}

void sfx_explosion() {
    REG_SND4CNT = SSQR_IVOL(14) | SSQR_DEC | SSQR_TIME(2);
    REG_SND4FREQ = SFREQ_RESET | 0x34;
}

void sfx_chest_open() {
    REG_SND1SWEEP = SSW_DEC | SSW_SHIFT(1) | SSW_TIME(5);
    REG_SND1CNT = SSQR_DUTY1_2 | SSQR_IVOL(15) | SSQR_DEC | SSQR_TIME(5);
    REG_SND1FREQ = SFREQ_RESET | 1400;
}

void update_ost() {
    if (++ost_timer < 11) return;
    ost_timer = 0;

    u16 bass_freq = 2048 - (131072 / OST_BASS[ost_step]);
    REG_SND2CNT = SSQR_DUTY1_2 | SSQR_IVOL(6) | SSQR_DEC | SSQR_TIME(2);
    REG_SND2FREQ = SFREQ_RESET | bass_freq;

    if (OST_LEAD[ost_step] > 0 && (REG_SND1CNT & 0xF000) == 0) {
        u16 lead_freq = 2048 - (131072 / OST_LEAD[ost_step]);
        REG_SND1SWEEP = 0;
        REG_SND1CNT = SSQR_DUTY1_4 | SSQR_IVOL(5) | SSQR_DEC | SSQR_TIME(2);
        REG_SND1FREQ = SFREQ_RESET | lead_freq;
    }
    ost_step = (ost_step + 1) & 15;
}

void init_palette() {
    pal_bg_mem[0]               = CLR_BLACK;
    pal_bg_mem[PAL_BG_DARK]     = RGB15(5, 6, 8);
    pal_bg_mem[PAL_BG_GRID]     = RGB15(8, 10, 13);
    pal_bg_mem[PAL_WALL_TOP]    = RGB15(17, 15, 13);
    pal_bg_mem[PAL_WALL_FRONT]  = RGB15(10, 8, 7);
    pal_bg_mem[PAL_SHADOW]      = RGB15(2, 2, 3);
    pal_bg_mem[PAL_METAL_DARK]  = RGB15(9, 10, 11);
    pal_bg_mem[PAL_METAL_LIGHT] = RGB15(20, 21, 23);

    pal_bg_mem[PAL_COSSACK]     = RGB15(10, 24, 10);
    pal_bg_mem[PAL_GRIFFIN]     = RGB15(7, 16, 27);
    pal_bg_mem[PAL_LANCELOT]    = RGB15(25, 18, 5);
    pal_bg_mem[PAL_SPECTRE]     = RGB15(22, 22, 25);
    pal_bg_mem[PAL_HAECHI]      = RGB15(4, 22, 24);
    pal_bg_mem[PAL_ARES]        = RGB15(24, 21, 14);

    pal_bg_mem[PAL_ENEMY_RED]   = RGB15(27, 6, 6);
    pal_bg_mem[PAL_ENEMY_DARK]  = RGB15(15, 3, 3);
    pal_bg_mem[PAL_GOLD]        = RGB15(31, 25, 4);
    pal_bg_mem[PAL_SILVER]      = RGB15(22, 23, 25);
    pal_bg_mem[PAL_BRONZE]      = RGB15(22, 13, 6);
    pal_bg_mem[PAL_CYAN]        = RGB15(6, 28, 31);
    pal_bg_mem[PAL_WHITE]       = CLR_WHITE;
    pal_bg_mem[PAL_GREEN]       = RGB15(6, 29, 8);
    pal_bg_mem[PAL_ORANGE]      = RGB15(31, 15, 2);
    pal_bg_mem[PAL_UI_BG]       = RGB15(3, 4, 6);
}

void m4_rect(int x, int y, int w, int h, u8 col) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_WIDTH) w = SCREEN_WIDTH - x;
    if (y + h > SCREEN_HEIGHT) h = SCREEN_HEIGHT - y;
    if (w <= 0 || h <= 0) return;

    u16 pair = (col << 8) | col;
    for (int row = y; row < y + h; row++) {
        u16* dst = &vid_page[row * 120];
        int cur = x;
        int end = x + w;
        if (cur & 1) {
            dst[cur >> 1] = (dst[cur >> 1] & 0x00FF) | (col << 8);
            cur++;
        }
        while (cur + 1 < end) {
            dst[cur >> 1] = pair;
            cur += 2;
        }
        if (cur < end) {
            dst[cur >> 1] = (dst[cur >> 1] & 0xFF00) | col;
        }
    }
}

void spawn_particles(int x, int y, u8 col, int count) {
    for (int i = 0; i < MAX_PARTICLES && count > 0; i++) {
        if (particles[i].life <= 0) {
            particles[i].x = x;
            particles[i].y = y;
            particles[i].vx = (qran() % 5) - 2;
            particles[i].vy = (qran() % 5) - 2;
            particles[i].life = 10 + (qran() % 8);
            particles[i].color = col;
            count--;
        }
    }
}

void draw_arena() {
    m4_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, PAL_BG_DARK);
    for (int y = 20; y < SCREEN_HEIGHT; y += 20)
        m4_rect(0, y, SCREEN_WIDTH, 1, PAL_BG_GRID);
    for (int x = 0; x < SCREEN_WIDTH; x += 24)
        m4_rect(x, 20, 1, SCREEN_HEIGHT - 20, PAL_BG_GRID);

    m4_rect(44, 52, 28, 16, PAL_WALL_TOP);
    m4_rect(44, 68, 28, 7,  PAL_WALL_FRONT);

    m4_rect(168, 82, 28, 16, PAL_WALL_TOP);
    m4_rect(168, 98, 28, 7,  PAL_WALL_FRONT);
}

void draw_robot_detailed(Robot* r, bool is_player) {
    const MechSpec* spec = &MECHS_2018[r->mech_idx];
    u8 main_col   = is_player ? spec->primary_col : PAL_ENEMY_RED;
    u8 trim_col   = is_player ? spec->accent_col  : PAL_ENEMY_DARK;
    u8 weapon_col = is_player ? spec->weapon_col  : PAL_ORANGE;

    bool is_jumper = (r->mech_idx == 0 || r->mech_idx == 1 || r->mech_idx == 3);
    int z_lift = (is_player && is_jumper && r->ability_timer > 0) ? 10 : 0;

    int walk_l = ((r->anim_tick >> 2) & 1) ? -2 : 1;
    int walk_r = -walk_l;
    if (z_lift > 0) { walk_l = 0; walk_r = 0; }

    m4_rect(r->x - 8, r->y + 4, 16, 6, PAL_SHADOW);

    if (z_lift > 0) {
        m4_rect(r->x - 6, r->y - 1 - z_lift, 3, 5, PAL_ORANGE);
        m4_rect(r->x + 3, r->y - 1 - z_lift, 3, 5, PAL_GOLD);
    }

    m4_rect(r->x - 6, r->y - 3 - z_lift + walk_l, 4, 8, PAL_METAL_DARK);
    m4_rect(r->x - 5, r->y - 1 - z_lift + walk_l, 2, 3, PAL_METAL_LIGHT);
    m4_rect(r->x + 2, r->y - 3 - z_lift + walk_r, 4, 8, PAL_METAL_DARK);
    m4_rect(r->x + 3, r->y - 1 - z_lift + walk_r, 2, 3, PAL_METAL_LIGHT);

    m4_rect(r->x - 8, r->y - 12 - z_lift, 16, 10, main_col);
    m4_rect(r->x - 7, r->y - 11 - z_lift, 14, 3, trim_col);
    m4_rect(r->x - 3, r->y - 9 - z_lift,  6, 4, PAL_CYAN);

    m4_rect(r->x - 11, r->y - 11 - z_lift, 3, 8, weapon_col);
    m4_rect(r->x + 8,  r->y - 11 - z_lift, 3, 8, weapon_col);

    if (is_player && r->ability_timer > 0) {
        if (r->mech_idx == 2) m4_rect(r->x - 10, r->y - 15, 20, 2, PAL_GOLD);
        if (r->mech_idx == 4) m4_rect(r->x - 12, r->y - 16, 24, 2, PAL_CYAN);
        if (r->mech_idx == 5) m4_rect(r->x - 13, r->y - 17, 26, 2, PAL_SPECTRE);
    }

    int bar_w = (r->hp * 18) / r->max_hp;
    if (bar_w < 0) bar_w = 0;
    m4_rect(r->x - 9, r->y - 19 - z_lift, 18, 3, PAL_SHADOW);
    m4_rect(r->x - 9, r->y - 19 - z_lift, bar_w, 2, is_player ? PAL_GREEN : PAL_ENEMY_RED);
}

void spawn_bullet(int x, int y, int vy, bool from_player, u8 col) {
    for (int i = 0; i < MAX_BULLETS; i++) {
        if (!bullets[i].active) {
            bullets[i].x = x; bullets[i].y = y;
            bullets[i].vx = 0; bullets[i].vy = vy;
            bullets[i].active = true;
            bullets[i].from_player = from_player;
            bullets[i].color = col;
            break;
        }
    }
}

void init_battle(int mech_idx) {
    player.mech_idx = mech_idx;
    player.x = 120; player.y = 132;
    player.max_hp = MECHS_2018[mech_idx].max_hp;
    player.hp = player.max_hp;
    player.cooldown = 0; player.ability_timer = 0; player.anim_tick = 0;

    enemy.mech_idx = 1;
    enemy.x = 120; enemy.y = 38;
    enemy.max_hp = 140; enemy.hp = 140;
    enemy.vx = 1; enemy.cooldown = 30; enemy.anim_tick = 0;

    for (int i = 0; i < MAX_BULLETS; i++) bullets[i].active = false;
    for (int i = 0; i < MAX_PARTICLES; i++) particles[i].life = 0;
}

void update_tutorial() {
    draw_arena();
    draw_robot_detailed(&player, true);
    draw_robot_detailed(&enemy, false);

    m4_rect(0, 0, SCREEN_WIDTH, 18, PAL_UI_BG);
    if (tutorial_step == 0) {
        m4_rect(10, 6, 50, 6, PAL_GOLD);
        if (key_held(KEY_LEFT) || key_held(KEY_RIGHT) || key_held(KEY_UP) || key_held(KEY_DOWN)) {
            player.anim_tick++;
            tutorial_step = 1;
        }
    } else if (tutorial_step == 1) {
        m4_rect(10, 6, 100, 6, PAL_CYAN);
        if (key_hit(KEY_A)) {
            sfx_shoot();
            spawn_bullet(player.x - 9, player.y - 12, -4, true, PAL_ORANGE);
            spawn_bullet(player.x + 9, player.y - 12, -4, true, PAL_ORANGE);
            tutorial_step = 2;
        }
    } else {
        m4_rect(10, 6, 160, 6, PAL_GREEN);
        if (key_hit(KEY_B)) {
            sfx_jump_or_dash();
            player.ability_timer = 35;
            state = STATE_HANGAR;
        }
    }
}

void update_hangar() {
    m4_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, PAL_UI_BG);

    m4_rect(8, 6, (keys > 200 ? 100 : keys / 2), 6, PAL_CYAN);
    m4_rect(130, 6, (gold_au > 1000 ? 100 : gold_au / 10), 6, PAL_GOLD);

    m4_rect(65, 92, 110, 12, PAL_METAL_LIGHT);
    m4_rect(65, 104, 110, 6, PAL_METAL_DARK);

    player.mech_idx = selected_mech;
    player.x = 120; player.y = 90;
    player.hp = MECHS_2018[selected_mech].max_hp;
    player.max_hp = player.hp;
    player.anim_tick++;
    draw_robot_detailed(&player, true);

    for (int i = 0; i < 6; i++) {
        u8 border = (i == selected_mech) ? PAL_GOLD : PAL_METAL_DARK;
        u8 fill   = MECHS_2018[i].unlocked ? MECHS_2018[i].primary_col : PAL_SHADOW;
        m4_rect(12 + i * 37, 122, 31, 22, border);
        m4_rect(15 + i * 37, 125, 25, 16, fill);
    }

    m4_rect(180, 18, 52, 10, PAL_ORANGE);

    if (key_hit(KEY_LEFT) && selected_mech > 0) selected_mech--;
    if (key_hit(KEY_RIGHT) && selected_mech < 5) selected_mech++;
    if (key_hit(KEY_R)) state = STATE_BLACK_MARKET;
    if ((key_hit(KEY_A) || key_hit(KEY_START)) && MECHS_2018[selected_mech].unlocked) {
        init_battle(selected_mech);
        state = STATE_BATTLE;
    }
}

void update_black_market() {
    m4_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, PAL_UI_BG);

    m4_rect(8, 6, (keys > 200 ? 100 : keys / 2), 6, PAL_CYAN);
    m4_rect(130, 6, (gold_au > 1000 ? 100 : gold_au / 10), 6, PAL_GOLD);

    const u8 chest_cols[3] = {PAL_BRONZE, PAL_SILVER, PAL_GOLD};
    const int chest_costs[3] = {10, 100, 1000};

    for (int i = 0; i < 3; i++) {
        int cx = 24 + i * 68;
        u8 frame = (i == selected_chest) ? PAL_WHITE : PAL_METAL_DARK;
        m4_rect(cx - 3, 45, 56, 56, frame);
        m4_rect(cx, 48, 50, 50, chest_cols[i]);
        m4_rect(cx + 18, 68, 14, 10, PAL_METAL_DARK);
    }

    if (reward_flash > 0) {
        reward_flash--;
        u8 rew_col = (last_reward_type == 2) ? PAL_GREEN : (last_reward_type == 1 ? PAL_CYAN : PAL_GOLD);
        m4_rect(50, 115, 140, 22, rew_col);
    }

    if (key_hit(KEY_LEFT) && selected_chest > 0) selected_chest--;
    if (key_hit(KEY_RIGHT) && selected_chest < 2) selected_chest++;

    if (key_hit(KEY_A) && keys >= chest_costs[selected_chest]) {
        keys -= chest_costs[selected_chest];
        sfx_chest_open();
        reward_flash = 45;

        int roll = qran() % 100;
        if (selected_chest >= 1 && roll < 45) {
            last_reward_type = 2;
            for (int m = 3; m < 6; m++) {
                if (!MECHS_2018[m].unlocked) {
                    MECHS_2018[m].unlocked = true;
                    break;
                }
            }
        } else if (roll < 75) {
            last_reward_type = 0;
            gold_au += 150 * (selected_chest + 1);
        } else {
            last_reward_type = 1;
            keys += 30 * (selected_chest + 1);
        }
    }

    if (key_hit(KEY_B) || key_hit(KEY_L)) state = STATE_HANGAR;
}

void update_battle() {
    draw_arena();
    const MechSpec* spec = &MECHS_2018[player.mech_idx];
    int spd = spec->speed;
    if ((player.mech_idx == 2 || player.mech_idx == 4) && player.ability_timer > 0) spd += 2;

    bool moving = false;
    if (key_held(KEY_LEFT)  && player.x > 14)  { player.x -= spd; moving = true; }
    if (key_held(KEY_RIGHT) && player.x < 226) { player.x += spd; moving = true; }
    if (key_held(KEY_UP)    && player.y > 28)  { player.y -= spd; moving = true; }
    if (key_held(KEY_DOWN)  && player.y < 150) { player.y += spd; moving = true; }
    if (moving) player.anim_tick++;

    if (player.cooldown > 0) player.cooldown--;
    if (key_held(KEY_A) && player.cooldown == 0) {
        sfx_shoot();
        spawn_bullet(player.x - 9, player.y - 12, -4, true, spec->weapon_col);
        spawn_bullet(player.x + 9, player.y - 12, -4, true, spec->weapon_col);
        player.cooldown = spec->fire_rate;
    }

    if (player.ability_timer > 0) player.ability_timer--;
    if (key_hit(KEY_B) && player.ability_timer == 0) {
        sfx_jump_or_dash();
        player.ability_timer = 45;
    }

    if (key_hit(KEY_SELECT)) { state = STATE_HANGAR; return; }

    enemy.x += enemy.vx;
    enemy.anim_tick++;
    if (enemy.x < 24 || enemy.x > 216) enemy.vx = -enemy.vx;
    if (--enemy.cooldown <= 0) {
        spawn_bullet(enemy.x - 8, enemy.y + 8, 3, false, PAL_ORANGE);
        spawn_bullet(enemy.x + 8, enemy.y + 8, 3, false, PAL_ORANGE);
        enemy.cooldown = 36;
    }

    for (int i = 0; i < MAX_BULLETS; i++) {
        if (!bullets[i].active) continue;
        bullets[i].y += bullets[i].vy;
        if (bullets[i].y < 20 || bullets[i].y > SCREEN_HEIGHT) {
            bullets[i].active = false;
            continue;
        }

        if (bullets[i].from_player) {
            if (abs(bullets[i].x - enemy.x) < 11 && abs(bullets[i].y - enemy.y) < 11) {
                enemy.hp -= 9;
                bullets[i].active = false;
                sfx_explosion();
                spawn_particles(bullets[i].x, bullets[i].y, PAL_ORANGE, 5);
                if (enemy.hp <= 0) {
                    keys += 60;
                    gold_au += 50;
                    state = STATE_HANGAR;
                }
            }
        } else {
            bool protected = ((player.mech_idx == 3 || player.mech_idx == 4 || player.mech_idx == 5) && player.ability_timer > 0);
            if (!protected && abs(bullets[i].x - player.x) < 10 && abs(bullets[i].y - player.y) < 10) {
                player.hp -= 8;
                bullets[i].active = false;
                sfx_explosion();
                spawn_particles(bullets[i].x, bullets[i].y, PAL_ENEMY_RED, 5);
                if (player.hp <= 0) state = STATE_HANGAR;
            }
        }
        m4_rect(bullets[i].x - 1, bullets[i].y - 3, 3, 6, bullets[i].color);
    }

    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (particles[i].life > 0) {
            particles[i].x += particles[i].vx;
            particles[i].y += particles[i].vy;
            particles[i].life--;
            m4_rect(particles[i].x, particles[i].y, 2, 2, particles[i].color);
        }
    }

    draw_robot_detailed(&player, true);
    draw_robot_detailed(&enemy, false);
}

int main() {
    REG_DISPCNT = DCNT_MODE4 | DCNT_BG2;
    init_palette();
    init_sound();
    init_battle(0);

    while (1) {
        vid_vsync();
        key_poll();
        update_ost();

        switch (state) {
            case STATE_TUTORIAL:     update_tutorial();     break;
            case STATE_HANGAR:       update_hangar();       break;
            case STATE_BLACK_MARKET: update_black_market(); break;
            case STATE_BATTLE:       update_battle();       break;
        }

        vid_flip();
    }
    return 0;
}
                                                                             
