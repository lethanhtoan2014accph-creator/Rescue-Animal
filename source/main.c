// Rescue Animal - NDS (BlocksDS / libnds)
// Top screen: status + collected animals (sprites).
// Bottom screen: menu / fight. Tap the enemy to hit it (or press A).
// X = use Multi-Tool in a fight. D-Pad + A/B for menus.
#include <nds.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

#define NUM_ANIMALS 20
#define NUM_MAPS 5
#define GACHA_COST 300
#define MAX_LEVEL 1995
#define TOOL_CHARGE_COST 100

static const char *animal_names[NUM_ANIMALS] = {
    "Voi", "Meo", "Khi", "Ca", "Cho", "Ho", "Su tu", "Bo", "Trau", "Rua",
    "Tho", "Lang qua", "Ca map", "Nai sung", "Tam", "Ngua", "Ran", "Ga",
    "Ha ma", "Huou cao co"};
static const char *map_names[NUM_MAPS] = {
    "Dong co", "Dong bang", "Bang gia", "Nui lua", "Mat trang"};
static const int map_start[NUM_MAPS] = {1, 100, 200, 500, 1050};
#define LION 6

static bool owned[NUM_ANIMALS];
static int coins = 0, level = 1, xp = 0, rescued = 0;
static int tool_lvl = 1, tool_charges = 1;

static PrintConsole topScreen, botScreen;
static u16 *animal_gfx[NUM_ANIMALS];
static u16 *enemy_gfx;
enum { S_MENU, S_PLAY, S_SHOP, S_LIST };

// ---------- procedural sprites (16x16, 4bpp) ----------
static const u8 body[16][3] = {
    {31,20,5},{20,20,22},{25,15,8},{10,20,31},{31,25,25},{28,8,4},{31,31,8},{16,10,5},
    {6,16,8},{14,26,12},{31,31,31},{26,18,26},{10,10,10},{31,14,22},{8,24,24},{31,2,2}};

static void init_palettes(void) {
    for (int p = 0; p < 16; p++) {
        int r = body[p][0], g = body[p][1], b = body[p][2];
        u16 cols[7] = {RGB15(0,0,0), RGB15(r,g,b), RGB15(r/2,g/2,b/2), RGB15(31,31,31),
                       RGB15(0,0,0), RGB15(r*3/4,g*3/4,b*3/4),
                       RGB15((r+31)/2,(g+31)/2,(b+31)/2)};
        for (int c = 0; c < 7; c++) {
            SPRITE_PALETTE[p * 16 + c] = cols[c];
            SPRITE_PALETTE_SUB[p * 16 + c] = cols[c];
        }
    }
}

static void put(u8 *p, int x, int y, int c) {
    int tile = (y / 8) * 2 + (x / 8);
    int off = tile * 32 + (y % 8) * 4 + (x % 8) / 2;
    if (x & 1) p[off] = (p[off] & 0x0F) | (c << 4);
    else p[off] = (p[off] & 0xF0) | c;
}

static void make_gfx(u16 *gfx, int v) {
    u8 *p = (u8 *)gfx;
    memset(p, 0, 128);
    bool enemy = v >= 100;
    int e = v % 3;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            float dx = x - 7.5f, dy = y - 8.5f, d = dx * dx + dy * dy;
            int c = 0;
            if (d <= 49) c = 1; else if (d <= 62) c = 2;
            // ears / horns
            if (e == 0 && ((x-3)*(x-3)+(y-2)*(y-2) <= 5 || (x-12)*(x-12)+(y-2)*(y-2) <= 5)) c = 2;
            if (e == 1 && y < 4 && (x == 3 || x == 12 || x == 4 || x == 11) && y + (x < 8 ? x : 15 - x) > 3) c = 2;
            if (e == 2 && y < 3 && (x < 5 || x > 10) && x != 0 && x != 15) c = 2;
            if (c == 1) {
                if (v % 4 == 1 && x % 4 == 0) c = 5;
                if (v % 4 == 2 && y > 10) c = 6;
            }
            if (c) put(p, x, y, c);
        }
    put(p,5,7,3); put(p,10,7,3); put(p,5,8,4); put(p,10,8,4);
    put(p,7,11,4); put(p,8,11,4);
    if (enemy) { put(p,4,5,4); put(p,5,5,4); put(p,6,6,4); put(p,9,6,4); put(p,10,5,4); put(p,11,5,4); }
}

static void init_gfx(void) {
    oamInit(&oamMain, SpriteMapping_1D_32, false);
    oamInit(&oamSub, SpriteMapping_1D_32, false);
    init_palettes();
    for (int i = 0; i < NUM_ANIMALS; i++) {
        animal_gfx[i] = oamAllocateGfx(&oamMain, SpriteSize_16x16, SpriteColorFormat_16Color);
        make_gfx(animal_gfx[i], i);
    }
    enemy_gfx = oamAllocateGfx(&oamSub, SpriteSize_16x16, SpriteColorFormat_16Color);
    make_gfx(enemy_gfx, 100);
}

static void show_animals(void) {
    for (int i = 0; i < NUM_ANIMALS; i++)
        oamSet(&oamMain, i, 8 + (i % 10) * 24, 120 + (i / 10) * 28, 0, i % 15,
               SpriteSize_16x16, SpriteColorFormat_16Color, animal_gfx[i],
               -1, false, !owned[i], false, false, false);
}

static void show_enemy(int x, int y, bool visible, int pal) {
    oamSet(&oamSub, 0, x, y, 0, pal, SpriteSize_16x16, SpriteColorFormat_16Color,
           enemy_gfx, -1, false, !visible, false, false, false);
}

// ---------- game data ----------
static int current_map(void) {
    int m = 0;
    for (int i = 0; i < NUM_MAPS; i++) if (level >= map_start[i]) m = i;
    return m;
}
static const char *enemy_name(void) {
    if (level < 10) return "Linh sat";
    if (level < 100) return "Ong lon";
    if (level < 200) return "Tim thuoc";
    if (level < 500) return "Hai chi em quy";
    if (level < 1050) return "Ong khong lo";
    return "Ngoai hanh tinh";
}
static int enemy_pal(void) { return 15 - (level < 10 ? 0 : level < 100 ? 1 : level < 200 ? 2 : level < 500 ? 3 : level < 1050 ? 4 : 5); }
static bool is_boss(void) { return level % 10 == 0; }
static int enemy_max_hp(void) { return (3 + level / 20) * (is_boss() ? 3 : 1); }
static int time_limit(void) { return 2 + (level * 88) / MAX_LEVEL + (is_boss() ? 5 : 0); } // 2..90s (+boss)
static int tool_damage(void) { return 5 * tool_lvl; }

static void draw_top(void) {
    consoleSelect(&topScreen);
    consoleClear();
    int n = 0;
    for (int i = 0; i < NUM_ANIMALS; i++) n += owned[i];
    printf("== RESCUE ANIMAL ==\n\n");
    printf("Xu: %d\n", coins);
    printf("Level: %d / %d\n", level, MAX_LEVEL);
    printf("Ban do: %s\n", map_names[current_map()]);
    printf("Da cuu: %d   Thu: %d/%d\n", rescued, n, NUM_ANIMALS);
    printf("Dung cu: Lv%d  x%d luot\n", tool_lvl, tool_charges);
    show_animals();
}

static int gacha(void) {
    int idx;
    if (rand() % 10000 == 0) idx = LION;           // 0.01%
    else do { idx = rand() % NUM_ANIMALS; } while (idx == LION);
    owned[idx] = true;
    return idx;
}

int main(void) {
    videoSetMode(MODE_0_2D | DISPLAY_SPR_ACTIVE | DISPLAY_SPR_1D_LAYOUT);
    videoSetModeSub(MODE_0_2D | DISPLAY_SPR_ACTIVE | DISPLAY_SPR_1D_LAYOUT);
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    vramSetBankC(VRAM_C_SUB_BG);
    vramSetBankD(VRAM_D_SUB_SPRITE);
    consoleInit(&topScreen, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, true, true);
    consoleInit(&botScreen, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0, false, true);
    init_gfx();
    srand(time(NULL));

    int state = S_MENU, sel = 0, scroll = 0;
    bool redraw = true;
    bool fighting = false;
    int hp = 0, timer = 0, ex = 120, ey = 100, vx = 1, vy = 1;
    const char *msg = "";
    char lastgot[32] = "";

    while (1) {
        swiWaitForVBlank();
        oamUpdate(&oamMain);
        oamUpdate(&oamSub);
        scanKeys();
        u32 down = keysDown();
        touchPosition t = {0};
        bool touched = down & KEY_TOUCH;
        if (touched) touchRead(&t);

        if (state != S_PLAY) show_enemy(0, 0, false, 0);

        if (state == S_MENU) {
            if (down & KEY_UP) { sel--; redraw = true; }
            if (down & KEY_DOWN) { sel++; redraw = true; }
            if (sel < 0) sel = 2;
            if (sel > 2) sel = 0;
            if (touched) {
                int row = (t.py / 8) - 6;
                if (row >= 0 && row <= 4 && row % 2 == 0) { sel = row / 2; down |= KEY_A; }
            }
            if (down & KEY_A) {
                state = sel == 0 ? S_PLAY : sel == 1 ? S_SHOP : S_LIST;
                fighting = false; msg = ""; scroll = 0; redraw = true;
                if (state != S_LIST) sel = 0;
                continue;
            }
        } else if (down & KEY_B) {
            state = S_MENU; sel = 0; fighting = false; redraw = true; continue;
        } else if (state == S_PLAY) {
            if (!fighting) {
                if (down & (KEY_A | KEY_TOUCH)) {
                    fighting = true;
                    hp = enemy_max_hp();
                    timer = time_limit() * 60;
                    ex = 120; ey = 90; vx = 1 + level / 400; vy = 1;
                    msg = "Cham/bam A vao ke dich!";
                    redraw = true;
                }
            } else {
                int dmg = 0;
                if (down & KEY_A) dmg = 1;
                if (touched && t.px + 8 >= ex && t.px <= ex + 24 && t.py + 8 >= ey && t.py <= ey + 24) dmg = 1;
                if ((down & KEY_X) && tool_charges > 0) {
                    tool_charges--; dmg = tool_damage(); timer += 180; msg = "Dung cu da nang! +3s";
                }
                if (dmg) { hp -= dmg; redraw = true; }
                // enemy movement (bounces; bosses faster)
                int sp = is_boss() ? 2 : 1;
                ex += vx * sp; ey += vy * sp;
                if (ex < 4 || ex > 236) vx = -vx;
                if (ey < 70 || ey > 170) vy = -vy;
                if ((timer % 45) == 0) { vx = (rand() % 2 ? 1 : -1) * (1 + rand() % 2 + level / 400); }
                show_enemy(ex, ey, true, enemy_pal());
                if (hp <= 0) {
                    fighting = false;
                    show_enemy(0, 0, false, 0);
                    rescued++;
                    coins += 10 + level / 10 + (is_boss() ? 50 : 0);
                    int m = current_map();
                    int a = m * 4 + rand() % 4;       // each map frees 4 animals
                    owned[a] = true;
                    snprintf(lastgot, sizeof lastgot, "%s", animal_names[a]);
                    if (++xp >= 3 && level < MAX_LEVEL) { xp = 0; level++; }
                    msg = "Cuu thanh cong!";
                    redraw = true; draw_top();
                } else if (--timer <= 0) {
                    fighting = false;
                    show_enemy(0, 0, false, 0);
                    msg = "Het gio! Thu lai.";
                    redraw = true;
                } else if (timer % 60 == 0) redraw = true;
            }
        } else if (state == S_SHOP) {
            if (down & KEY_A) {
                if (coins >= GACHA_COST) {
                    coins -= GACHA_COST;
                    int g = gacha();
                    snprintf(lastgot, sizeof lastgot, "%s%s", animal_names[g], g == LION ? " (VIP!)" : "");
                    msg = "Quay duoc:";
                } else { msg = "Khong du xu!"; lastgot[0] = 0; }
                redraw = true; draw_top();
            }
            if ((down & KEY_X)) {
                if (coins >= TOOL_CHARGE_COST) { coins -= TOOL_CHARGE_COST; tool_charges++; msg = "Mua them 1 luot dung cu"; }
                else msg = "Khong du xu!";
                lastgot[0] = 0; redraw = true; draw_top();
            }
            if ((down & KEY_Y)) {
                int cost = 200 * tool_lvl;
                if (coins >= cost) { coins -= cost; tool_lvl++; msg = "Nang cap dung cu!"; }
                else msg = "Khong du xu!";
                lastgot[0] = 0; redraw = true; draw_top();
            }
        } else if (state == S_LIST) {
            if (down & KEY_UP) { sel--; redraw = true; }
            if (down & KEY_DOWN) { sel++; redraw = true; }
            if (sel < 0) sel = 0;
            if (sel >= NUM_ANIMALS) sel = NUM_ANIMALS - 1;
            scroll = sel < 18 ? 0 : sel - 17;
        }

        if (redraw) {
            if (state == S_MENU || state == S_SHOP) draw_top();
            consoleSelect(&botScreen);
            consoleClear();
            switch (state) {
            case S_MENU:
                printf("== MENU ==\n\n\n\n\n\n");
                printf("%s Choi\n\n", sel == 0 ? ">" : " ");
                printf("%s Cua hang\n\n", sel == 1 ? ">" : " ");
                printf("%s Danh sach thu\n", sel == 2 ? ">" : " ");
                break;
            case S_PLAY:
                printf("%s%s  Lv%d  %s\n", is_boss() ? "[BOSS] " : "", enemy_name(), level, map_names[current_map()]);
                if (fighting) printf("HP: %d/%d   Gio: %ds\nX: dung cu (x%d, %d dmg)\n", hp, enemy_max_hp(), timer / 60, tool_charges, tool_damage());
                else printf("Cham man hinh / A de bat dau\nB: ve menu\n");
                printf("%s\n", msg);
                if (!fighting && lastgot[0]) printf("Da cuu: %s\n", lastgot);
                break;
            case S_SHOP:
                printf("== CUA HANG ==\n\n");
                printf("A: quay thu  (%d xu)\n", GACHA_COST);
                printf("   Su tu VIP: 0.01%%\n");
                printf("X: +1 luot dung cu (%d xu)\n", TOOL_CHARGE_COST);
                printf("Y: nang cap dung cu (%d xu)\n\n", 200 * tool_lvl);
                printf("%s %s\n\nB: ve menu\n", msg, lastgot);
                break;
            case S_LIST:
                printf("== DANH SACH THU (20) ==\n");
                for (int i = scroll; i < NUM_ANIMALS && i < scroll + 18; i++)
                    printf("%s %2d %s\n", i == sel ? ">" : " ", i + 1, owned[i] ? animal_names[i] : "???");
                break;
            }
            redraw = false;
        }
    }
    return 0;
}
