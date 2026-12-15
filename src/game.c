#include "game.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ أدوات عامة */
typedef struct { float x, y, w, h; } Box;
static int hit(const Box *a, const Box *b) {
    return a->x < b->x + b->w && a->x + a->w > b->x && a->y < b->y + b->h && a->y + a->h > b->y;
}
static float fmaxf_(float a, float b) { return a > b ? a : b; }
static float fminf_(float a, float b) { return a < b ? a : b; }
static float tri(float t) { t = t - (int)t; if (t < 0) t += 1; return t < 0.5f ? t * 2 : 2 - t * 2; }

static uint32_t rng_s = 1;
static uint32_t rnd(void) { rng_s ^= rng_s << 13; rng_s ^= rng_s >> 17; rng_s ^= rng_s << 5; return rng_s; }
static float rf(float a, float b) { return a + (b - a) * ((rnd() & 0xFFFF) / 65535.0f); }

#define FLOORY 440.0f
#define CAMY   195.0f

/* ------------------------------------------------------------ الصوتيات (مؤثرات مولّدة + موسيقى) */
typedef struct { float f, df, ph, vol; int len, pos, delay, saw; } Voice;
static Voice voices[6];
static void sfx(float f0, float f1, float sec, float vol, int saw, int delay) {
    for (int i = 0; i < 6; i++) if (voices[i].pos >= voices[i].len) {
        Voice *v = &voices[i];
        v->len = (int)(sec * 48000); v->pos = 0; v->f = f0; v->df = (f1 - f0) / (sec * 48000);
        v->ph = 0; v->vol = vol; v->saw = saw; v->delay = (int)(delay * 800);
        return;
    }
}
#define SFX_JUMP()  sfx(330, 700, .12f, .18f, 0, 0)
#define SFX_EMBER() sfx(1000, 1600, .08f, .14f, 0, 0)
#define SFX_HIT()   sfx(260, 90, .16f, .22f, 1, 0)
#define SFX_HURT()  sfx(180, 60, .35f, .26f, 1, 0)
#define SFX_DASH()  sfx(500, 200, .10f, .12f, 1, 0)
#define SFX_WIN()   do { sfx(523, 523, .14f, .2f, 0, 0); sfx(659, 659, .14f, .2f, 0, 8); sfx(784, 784, .14f, .2f, 0, 16); sfx(1046, 1046, .3f, .2f, 0, 24); } while (0)

static volatile int g_track = 0;
static int cur_track = -1;
static int16_t *music = NULL;
static long music_frames = 0, music_pos = 0;

static void load_track(int t) {
    char path[96];
    free(music); music = NULL; music_frames = 0; music_pos = 0;
    if (t == 0) snprintf(path, sizeof path, "/app0/assets/music/menu.raw");
    else snprintf(path, sizeof path, "/app0/assets/music/world%02d.raw", t);
    long sz = 0; unsigned char *d = plat_load(path, &sz);
    if (d) { music = (int16_t *)d; music_frames = sz / 4; }
}

void game_audio_fill(int16_t *out, int frames) {
    int want = g_track;
    if (want != cur_track) { cur_track = want; load_track(want); }
    for (int i = 0; i < frames; i++) {
        int l = 0, r = 0;
        if (music && music_frames > 0) {
            l = music[music_pos * 2] * 6 / 10; r = music[music_pos * 2 + 1] * 6 / 10;
            if (++music_pos >= music_frames) music_pos = 0;
        }
        for (int k = 0; k < 6; k++) {
            Voice *v = &voices[k];
            if (v->pos >= v->len) continue;
            if (v->delay > 0) { v->delay--; continue; }
            v->ph += v->f / 48000.0f; if (v->ph >= 1) v->ph -= 1;
            float s = v->saw ? (v->ph * 2 - 1) : (v->ph < 0.5f ? 1.0f : -1.0f);
            float env = 1.0f - (float)v->pos / (float)v->len;
            int a = (int)(s * env * v->vol * 32000);
            l += a; r += a; v->f += v->df; v->pos++;
        }
        if (l > 32767) l = 32767;
        if (l < -32768) l = -32768;
        if (r > 32767) r = 32767;
        if (r < -32768) r = -32768;
        out[i * 2] = (int16_t)l; out[i * 2 + 1] = (int16_t)r;
    }
}

/* ------------------------------------------------------------ الصور */
#define BGW 320
#define BGH 180
static uint32_t *bg[12];
static uint32_t *playerImg;              /* 6 حركات × 8 × 96x80 */
static uint32_t *enemyImg;               /* 11 عالم × 8 × 48x48 */
static uint8_t  *fontAdv, *fontImg;
static uint8_t   palette[11][9];

static uint32_t *load_rgba(const char *path, long expect) {
    long sz = 0; unsigned char *d = plat_load(path, &sz);
    if (!d) return NULL;
    long n = sz / 4; if (expect && n < expect) { free(d); return NULL; }
    uint32_t *o = (uint32_t *)malloc(n * 4);
    for (long i = 0; i < n; i++) o[i] = ((uint32_t)d[i * 4 + 3] << 24) | ((uint32_t)d[i * 4] << 16) | ((uint32_t)d[i * 4 + 1] << 8) | d[i * 4 + 2];
    free(d); return o;
}

/* ------------------------------------------------------------ المستوى */
#define MAXG 48
#define MAXP 64
#define MAXH 64
#define MAXE 40
#define MAXM 200
typedef struct { float x, y, minx, maxx; int dir, alive, hp, boss, inv, charge, cd, fly; float anim; } Enemy;
typedef struct { float x, y; int got; } Ember;
static struct {
    int world, idx, boss, bossDead, ng, np, nh, ne, nem, ncp;
    float len, goalx, goaly;
    Box g[MAXG], pl[MAXP], hz[MAXH];
    Enemy e[MAXE];
    Ember em[MAXM];
    float cp[16];
} L;

static void addg(float x, float y, float w, float h) { if (L.ng < MAXG) L.g[L.ng++] = (Box){x, y, w, h}; }
static void addp(float x, float y, float w) { if (L.np < MAXP) L.pl[L.np++] = (Box){x, y, w, 14}; }
static void addh(float x, float w) { if (L.nh < MAXH) L.hz[L.nh++] = (Box){x, FLOORY - 16, w, 16}; }
static void adde(float x, float mn, float mx, int fly) {
    if (L.ne >= MAXE) return;
    Enemy *e = &L.e[L.ne++]; memset(e, 0, sizeof *e);
    e->x = x; e->minx = mn; e->maxx = mx; e->dir = (rnd() & 1) ? 1 : -1; e->alive = 1; e->hp = 1; e->fly = fly;
    e->anim = rf(0, 8);
}
static void adda(float x, float y) { if (L.nem < MAXM) { L.em[L.nem].x = x; L.em[L.nem].y = y; L.em[L.nem].got = 0; L.nem++; } }

static const char *WORLD_NAME[12] = { "", "FORGOTTEN CAVE", "CURSED FOREST", "TOXIC MUSHROOM CAVE", "SKELETON CASTLE", "LAVA KINGDOM",
    "ICE KINGDOM", "OLD GRAVEYARD", "TEMPLE OF SECRETS", "CRYSTAL MINE", "DARK CASTLE", "THE FINAL WORLD" };

static void gen_level(int world, int idx) {
    memset(&L, 0, sizeof L);
    L.world = world; L.idx = idx;
    rng_s = (uint32_t)world * 7919u + (uint32_t)idx * 104729u + 12345u;
    for (int i = 0; i < 5; i++) rnd();
    float d = ((world - 1) * 10 + (idx - 1)) / 109.0f;
    int fly = (world == 6 || world == 7);

    if (idx == 10) {                                     /* مواجهة الحارس */
        L.boss = 1; L.len = (world == 11) ? 1600.0f : 1400.0f;
        float sh = (float)(world % 3) * 40.0f;
        addg(0, FLOORY, L.len, 200);
        addp(220 + sh, 350, 100); addp(L.len * .5f - 55, 325 - (world % 2) * 15, 110); addp(L.len - 340 - sh, 350, 100);
        if (world >= 6) addp(L.len * .5f - 200, 270, 80);
        adda(260 + sh, 320); adda(L.len * .5f, 295 - (world % 2) * 15); adda(L.len - 290 - sh, 320);
        for (int i = 0; i < 8; i++) adda(150 + i * (L.len - 300) / 7.0f, FLOORY - 28);
        adde(L.len * .65f, 280, L.len - 160, 0);
        Enemy *b = &L.e[0]; b->boss = 1; b->hp = 7 + world / 2; b->cd = 120;
        L.goalx = L.len - 100; L.goaly = FLOORY;
        L.cp[0] = 60; L.ncp = 1;
        return;
    }
    L.len = 2800.0f + idx * 150.0f + world * 70.0f;
    float x = 0; int run = 0, last = 0;
    while (!last) {
        float rl = (run == 0) ? 480.0f : rf(250, 520);
        if (x + rl > L.len - 420) { rl = L.len - x; last = 1; }
        addg(x, FLOORY, rl, 200);
        if (run > 0 && (run % 2) == 0 && L.ncp < 16) L.cp[L.ncp++] = x + 30;
        float a = x + (run == 0 ? 200 : 120), b = x + rl - (last ? 330 : 120);
        int slots = (int)((b - a) / 130.0f);
        for (int s = 0; s < slots; s++) {
            float cx = a + s * 130.0f + 65.0f; float r = rf(0, 1);
            float ps = 0.18f + 0.40f * d, pe = 0.22f + 0.30f * d;
            if (run == 0) { ps = 0; pe = 0; }
            if (r < ps) {                                /* أشواك */
                float w = rf(34, 52); addh(cx - w / 2, w);
                adda(cx - 30, FLOORY - 28); adda(cx, FLOORY - 78); adda(cx + 30, FLOORY - 28);
            } else if (r < ps + pe) {                    /* عدو يجول */
                float mn = fmaxf_(x + 30, cx - 85), mx = fminf_(x + rl - 30, cx + 85);
                adde(cx, mn, mx, fly);
                adda(cx - 40, FLOORY - 28); adda(cx + 40, FLOORY - 28);
            } else {
                adda(cx - 24, FLOORY - 28); adda(cx, FLOORY - 28); adda(cx + 24, FLOORY - 28);
                if (rf(0, 1) < 0.35f) { addp(cx - 28, FLOORY - 70 - rf(0, 12), 56); adda(cx, FLOORY - 100); }
            }
        }
        x += rl;
        if (!last) {
            float gap = rf(56, 74 + 30 * d);
            if (gap > 80) { addp(x + gap / 2 - 26, FLOORY - 48, 52); adda(x + gap / 2, FLOORY - 78); }
            else adda(x + gap / 2, FLOORY - 80);
            x += gap; run++;
        }
    }
    L.goalx = L.len - 150; L.goaly = FLOORY;
    if (L.ncp == 0) { L.cp[0] = 60; L.ncp = 1; }
}

/* ------------------------------------------------------------ اللاعب والحالة */
typedef struct {
    float x, y, vx, vy; int g, face, coy, jb, dash, dashcd, atk, atkcd, inv, hp, jumpHeld; float anim;
} Player;
static Player P;
static float camX;
static int collected, cpIndex, winTimer, deadFlash;
static float cpx;
static int maxhp = 3;

enum { ST_TITLE, ST_SELECT, ST_PLAY, ST_PAUSE, ST_WIN, ST_END };
static int state = ST_TITLE;
static int selW = 1, selI = 1, unlocked = 0, totalEmbers = 0, tick = 0;
static uint32_t prevBtn = 0;
static int cheatAll = 0;

#define SAVEPATH "/data/amber_save.bin"
static void save_progress(void) {
    int32_t s[3] = { 0x41424D52, unlocked, totalEmbers };
    plat_save(SAVEPATH, s, sizeof s);
}
static void load_progress(void) {
    long sz = 0; unsigned char *d = plat_load(SAVEPATH, &sz);
    if (d && sz >= 12) { int32_t *s = (int32_t *)d; if (s[0] == 0x41424D52) { unlocked = s[1]; totalEmbers = s[2]; } }
    free(d);
    if (unlocked < 0 || unlocked > 110) unlocked = 0;
}

static void respawn(void) {
    P.x = cpx; P.y = FLOORY - 22 - 1; P.vx = P.vy = 0; P.g = 0; P.dash = 0; P.atk = 0; P.inv = 90;
    camX = P.x - 240; if (camX < 0) camX = 0;
}
static void start_level(int w, int i) {
    gen_level(w, i);
    memset(&P, 0, sizeof P);
    maxhp = L.boss ? 5 : 3; P.hp = maxhp; P.face = 1; cpx = 60; collected = 0; cpIndex = -1; winTimer = 0; deadFlash = 0;
    respawn(); P.inv = 0;
    g_track = w; state = ST_PLAY;
}

static int solid_move_x(float dx) {
    P.x += dx;
    Box pb = { P.x, P.y, 14, 22 };
    for (int i = 0; i < L.ng + L.np; i++) {
        const Box *s = i < L.ng ? &L.g[i] : &L.pl[i - L.ng];
        if (hit(&pb, s)) { P.x = dx > 0 ? s->x - 14 : s->x + s->w; pb.x = P.x; P.vx = 0; }
    }
    if (P.x < 0) { P.x = 0; P.vx = 0; }
    if (P.x > L.len - 14) { P.x = L.len - 14; P.vx = 0; }
    return 0;
}
static int solid_move_y(float dy) {
    int ground = 0;
    P.y += dy;
    Box pb = { P.x, P.y, 14, 22 };
    for (int i = 0; i < L.ng + L.np; i++) {
        const Box *s = i < L.ng ? &L.g[i] : &L.pl[i - L.ng];
        if (hit(&pb, s)) {
            if (dy > 0) { P.y = s->y - 22; ground = 1; } else { P.y = s->y + s->h; }
            pb.y = P.y; P.vy = 0;
        }
    }
    return ground;
}

static void hurt(void) {
    if (P.inv > 0) return;
    P.hp--; P.inv = 100; P.vy = -5; P.vx = -P.face * 4; P.dash = 0; SFX_HURT();
    if (P.hp <= 0) { deadFlash = 40; }
}

static void enemy_box(const Enemy *e, Box *b) {
    float ey = e->fly ? FLOORY - 38 : FLOORY;
    if (e->boss) { b->w = 46; b->h = 70; } else { b->w = 22; b->h = 30; }
    b->x = e->x - b->w / 2; b->y = ey - b->h;
}

static void update_play(uint32_t btn, uint32_t press, int lx) {
    int Lk = (btn & B_LEFT) || lx < -50, Rk = (btn & B_RIGHT) || lx > 50;
    if (press & B_CROSS) P.jb = 7;
    int jumpHeld = (btn & B_CROSS) != 0;
    if (press & (B_SQUARE | B_R1 | B_R2)) { if (P.dashcd <= 0 && P.dash <= 0) { P.dash = 10; P.dashcd = 38; SFX_DASH(); } }
    if (press & (B_CIRCLE | B_TRI)) { if (P.atkcd <= 0) { P.atk = 18; P.atkcd = 24; } }
    if (press & B_OPTIONS) { state = ST_PAUSE; return; }

    if (P.jb > 0) P.jb--;
    if (P.dashcd > 0) P.dashcd--;
    if (P.atkcd > 0) P.atkcd--;
    if (P.atk > 0) P.atk--;
    if (P.inv > 0) P.inv--;

    if (deadFlash > 0) {
        if (--deadFlash == 0) { int w = L.world, i = L.idx; start_level(w, i); }
        return;
    }
    if (P.dash > 0) {
        P.dash--; P.vx = P.face * 8.0f; P.vy = 0;
    } else {
        float a = P.g ? 0.95f : 0.62f;
        if (Lk && !Rk) { P.vx -= a; P.face = -1; }
        else if (Rk && !Lk) { P.vx += a; P.face = 1; }
        else P.vx *= P.g ? 0.7f : 0.93f;
        if (P.vx > 3) P.vx = 3; if (P.vx < -3) P.vx = -3;
        P.vy += 0.5f; if (P.vy > 11) P.vy = 11;
    }
    if (P.g) P.coy = 8; else if (P.coy > 0) P.coy--;
    if (P.jb > 0 && P.coy > 0) { P.vy = -9.5f; P.coy = 0; P.jb = 0; P.g = 0; SFX_JUMP(); }
    if (!jumpHeld && P.vy < -3.5f && P.dash <= 0) P.vy = -3.5f;

    solid_move_x(P.vx);
    P.g = solid_move_y(P.vy);
    if (P.g && (P.vx<0?-P.vx:P.vx) > 0.5f) P.anim += 1; else if (P.g) P.anim += 0.6f; else P.anim += 0.6f;

    if (P.y > 520) {                                     /* سقوط */
        P.hp--; SFX_HURT();
        if (P.hp <= 0) deadFlash = 40; else respawn();
    }
    /* نقاط الحفظ */
    for (int i = 0; i < L.ncp; i++) if (P.x > L.cp[i] && L.cp[i] > cpx) { cpx = L.cp[i]; SFX_EMBER(); }

    Box pb = { P.x, P.y, 14, 22 };
    for (int i = 0; i < L.nh; i++) if (hit(&pb, &L.hz[i])) hurt();
    for (int i = 0; i < L.nem; i++) if (!L.em[i].got) {
        Box eb = { L.em[i].x - 8, L.em[i].y - 8, 16, 16 };
        if (hit(&pb, &eb)) { L.em[i].got = 1; collected++; SFX_EMBER(); }
    }
    /* الأعداء */
    Box atkb = { 0, 0, 0, 0 };
    int atkActive = P.atk > 4 && P.atk < 15;
    if (atkActive) { atkb.w = 36; atkb.h = 32; atkb.y = P.y - 6; atkb.x = P.face > 0 ? P.x + 14 : P.x - 36; }
    for (int i = 0; i < L.ne; i++) {
        Enemy *e = &L.e[i];
        if (!e->alive) continue;
        e->anim += 0.15f;
        if (e->inv > 0) e->inv--;
        if (e->boss) {
            float spd = 0.9f + 0.1f * L.world;
            if (e->charge > 0) { e->charge--; spd = 3.2f + 0.1f * L.world; }
            else if (--e->cd <= 0) { e->charge = 40; e->cd = 150 - L.world * 4; e->dir = (P.x > e->x) ? 1 : -1; }
            e->x += e->dir * spd;
            if (e->x < e->minx) { e->x = e->minx; e->dir = 1; }
            if (e->x > e->maxx) { e->x = e->maxx; e->dir = -1; }
        } else {
            e->x += e->dir * 0.6f;
            if (e->x < e->minx) { e->x = e->minx; e->dir = 1; }
            if (e->x > e->maxx) { e->x = e->maxx; e->dir = -1; }
        }
        Box eb; enemy_box(e, &eb);
        if (atkActive && hit(&atkb, &eb) && e->inv <= 0) {
            e->hp--; e->inv = e->boss ? 30 : 5; SFX_HIT();
            if (e->hp <= 0) {
                e->alive = 0;
                if (e->boss) { L.bossDead = 1; SFX_WIN(); for (int k = 0; k < 8; k++) adda(e->x - 70 + k * 20, FLOORY - 28 - (k & 1) * 22); }
                else { adda(e->x, FLOORY - 30); }
            }
        } else if (e->alive && hit(&pb, &eb)) hurt();
    }
    /* العلم */
    Box gb = { L.goalx - 10, L.goaly - 64, 28, 64 };
    if ((!L.boss || L.bossDead) && hit(&pb, &gb)) {
        state = ST_WIN; winTimer = 0; SFX_WIN();
        totalEmbers += collected;
        int n = (L.world - 1) * 10 + L.idx; if (n > unlocked) unlocked = n;
        save_progress();
    }
    camX += ((P.x - 240) - camX) * 0.12f;
    if (camX < 0) camX = 0; if (camX > L.len - VW) camX = L.len - VW;
}

/* ------------------------------------------------------------ الرسم */
static uint32_t *FB;
static inline void px(int x, int y, uint32_t c) { if ((unsigned)x < VW && (unsigned)y < VH) FB[y * VW + x] = c; }
static void rect(int x, int y, int w, int h, uint32_t c) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y, x1 = x + w > VW ? VW : x + w, y1 = y + h > VH ? VH : y + h;
    for (int j = y0; j < y1; j++) { uint32_t *r = FB + j * VW; for (int i = x0; i < x1; i++) r[i] = c; }
}
static uint32_t RGB(int r, int g, int b) { return 0xFF000000u | (uint32_t)(r << 16) | (uint32_t)(g << 8) | (uint32_t)b; }
static uint32_t mix(uint32_t a, uint32_t b, int t /*0..256*/) {
    uint32_t ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255, br = (b >> 16) & 255, bg2 = (b >> 8) & 255, bb = b & 255;
    return RGB((int)(ar + ((int)(br - ar) * t >> 8)), (int)(ag + ((int)(bg2 - ag) * t >> 8)), (int)(ab + ((int)(bb - ab) * t >> 8)));
}
static void blit(const uint32_t *img, int iw, int ih, int dx, int dy, int flip, int sc) {
    for (int j = 0; j < ih * sc; j++) {
        int yy = dy + j; if ((unsigned)yy >= VH) continue;
        const uint32_t *row = img + (j / sc) * iw;
        for (int i = 0; i < iw * sc; i++) {
            int xx = dx + i; if ((unsigned)xx >= VW) continue;
            int sx = i / sc; if (flip) sx = iw - 1 - sx;
            uint32_t c = row[sx];
            if ((c >> 24) >= 128) FB[yy * VW + xx] = c | 0xFF000000u;
        }
    }
}
static void draw_bg(int w, float cam) {
    const uint32_t *b = bg[w];
    if (!b) { rect(0, 0, VW, VH, RGB(20, 20, 40)); return; }
    int off = (int)(cam * 0.25f);
    for (int y = 0; y < VH; y++) {
        const uint32_t *row = b + (y / 2) * BGW; uint32_t *o = FB + y * VW;
        for (int x = 0; x < VW; x++) {
            int t = (x + off) % 1280; if (t < 0) t += 1280; if (t >= 640) t = 1279 - t;
            uint32_t c = row[t / 2];
            o[x] = ((c >> 1) & 0x7F7F7F7Fu) + ((c >> 2) & 0x3F3F3F3Fu) | 0xFF000000u;
        }
    }
}
static int text_w(const char *s, int sc) { return (int)strlen(s) * 7 * sc; }
static void text(int x, int y, const char *s, uint32_t col, int sc) {
    if (!fontImg) return;
    for (; *s; s++) {
        int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?';
        const uint8_t *g = fontImg + (c - 32) * 8 * 12;
        for (int pass = 0; pass < 2; pass++) {
            int ox = pass == 0 ? sc : 0, oy = pass == 0 ? sc : 0; uint32_t cc = pass == 0 ? 0xFF000000u : col;
            for (int j = 0; j < 12; j++) for (int i = 0; i < 8; i++) if (g[j * 8 + i]) rect(x + i * sc + ox, y + j * sc + oy, sc, sc, cc);
        }
        x += 7 * sc;
    }
}
static void text_c(int y, const char *s, uint32_t col, int sc) { text((VW - text_w(s, sc)) / 2, y, s, col, sc); }

static void draw_world(void) {
    int cx = (int)camX, cy = (int)CAMY;
    const uint8_t *pl = palette[L.world - 1];
    uint32_t top = RGB(pl[0], pl[1], pl[2]), fill = RGB(pl[3], pl[4], pl[5]), pcol = RGB(pl[6], pl[7], pl[8]);
    draw_bg(L.world, camX);
    for (int i = 0; i < L.ng; i++) {
        int x = (int)L.g[i].x - cx, y = (int)L.g[i].y - cy;
        rect(x, y, (int)L.g[i].w, VH - y, fill);
        rect(x, y, (int)L.g[i].w, 4, top);
        for (int k = 0; k < (int)L.g[i].w; k += 14) rect(x + k, y + 8 + (k * 7 % 23), 6, 3, mix(fill, top, 40));
    }
    for (int i = 0; i < L.np; i++) {
        int x = (int)L.pl[i].x - cx, y = (int)L.pl[i].y - cy;
        rect(x, y, (int)L.pl[i].w, 14, pcol); rect(x, y, (int)L.pl[i].w, 3, mix(pcol, 0xFFFFFFFFu, 90));
        rect(x, y + 11, (int)L.pl[i].w, 3, mix(pcol, 0xFF000000u, 100));
    }
    for (int i = 0; i < L.nh; i++) {                     /* أشواك */
        int x0 = (int)L.hz[i].x - cx, y0 = (int)L.hz[i].y - cy, w = (int)L.hz[i].w;
        for (int bx = 0; bx < w; bx += 10) for (int r = 0; r < 16; r++) {
            int half = (10 * (16 - r)) / 32; int cxs = x0 + bx + 5;
            rect(cxs - half, y0 + r, half * 2 + 1, 1, r < 6 ? RGB(235, 240, 250) : RGB(150, 160, 180));
        }
    }
    for (int i = 0; i < L.ncp; i++) {                    /* فوانيس الحفظ */
        int x = (int)L.cp[i] - cx, y = (int)FLOORY - cy; int on = L.cp[i] <= cpx;
        rect(x, y - 26, 3, 26, RGB(90, 70, 50)); rect(x - 4, y - 36, 11, 10, on ? RGB(255, 210, 90) : RGB(90, 90, 100));
        if (on) rect(x - 6, y - 38, 15, 14, mix(RGB(255, 200, 80), 0xFF000000u, 160));
    }
    for (int i = 0; i < L.nem; i++) if (!L.em[i].got) {   /* الجمرات */
        int x = (int)L.em[i].x - cx, y = (int)(L.em[i].y + (tri((tick + i * 7) / 60.0f) - 0.5f) * 5) - cy;
        if (x < -12 || x > VW + 12) continue;
        for (int r = -7; r <= 7; r++) { int w = 7 - (r < 0 ? -r : r); rect(x - w, y + r, w * 2 + 1, 1, mix(RGB(255, 120, 30), 0xFF000000u, 100)); }
        for (int r = -5; r <= 5; r++) { int w = 5 - (r < 0 ? -r : r); rect(x - w, y + r, w * 2 + 1, 1, RGB(255, 190, 60)); }
        for (int r = -2; r <= 2; r++) { int w = 2 - (r < 0 ? -r : r); rect(x - w, y + r, w * 2 + 1, 1, RGB(255, 245, 190)); }
    }
    /* العلم */
    {
        int x = (int)L.goalx - cx, y = (int)L.goaly - cy; int open = !L.boss || L.bossDead;
        rect(x, y - 64, 3, 64, RGB(200, 200, 210));
        for (int r = 0; r < 22; r++) rect(x + 3, y - 64 + r, 26 - (r > 11 ? (r - 11) * 2 : r < 11 ? 0 : 0), 1, open ? RGB(255, 170, 40) : RGB(90, 90, 100));
    }
    /* الأعداء */
    for (int i = 0; i < L.ne; i++) {
        Enemy *e = &L.e[i]; if (!e->alive) continue;
        int fr = (int)e->anim & 7; const uint32_t *img = enemyImg ? enemyImg + ((L.world - 1) * 8 + fr) * 48 * 48 : NULL;
        float ey = e->fly ? FLOORY - 38 + (tri(e->anim / 6) - 0.5f) * 8 : FLOORY;
        if (img) {
            if (e->boss) blit(img, 48, 48, (int)e->x - 53 - cx, (int)ey - 106 - cy, e->dir > 0, 2 + 0);
            else blit(img, 48, 48, (int)e->x - 24 - cx, (int)ey - 48 - cy, e->dir > 0, 1);
        } else { Box b; enemy_box(e, &b); rect((int)b.x - cx, (int)b.y - cy, (int)b.w, (int)b.h, RGB(200, 40, 40)); }
        if (e->boss) {
            int hpmax = 7 + L.world / 2; rect(VW / 2 - 100, 28, 200, 8, RGB(40, 0, 0)); rect(VW / 2 - 100, 28, 200 * e->hp / hpmax, 8, RGB(230, 50, 40));
        }
    }
    /* اللاعب */
    if (!(P.inv > 0 && (tick & 4)) && deadFlash == 0) {
        int an = 0; int f = P.face > 0 ? 0 : 1;
        int fr;
        if (P.atk > 0) { an = 4 + f; fr = (18 - P.atk) * 8 / 18; }
        else if (P.g && (P.vx > 0.5f || P.vx < -0.5f)) { an = 2 + f; fr = (int)(P.anim / 5) & 7; }
        else { an = 0 + f; fr = (int)(P.anim / 8) & 7; }
        if (fr > 7) fr = 7;
        if (playerImg) blit(playerImg + (an * 8 + fr) * 96 * 80, 96, 80, (int)P.x + 7 - 46 - cx, (int)P.y + 22 - 58 - cy, 0, 1);
        else rect((int)P.x - cx, (int)P.y - cy, 14, 22, RGB(255, 170, 60));
    }
    /* الواجهة */
    for (int i = 0; i < maxhp; i++) {
        uint32_t c = i < P.hp ? RGB(235, 50, 60) : RGB(70, 40, 45);
        for (int r = -6; r <= 6; r++) { int w = 6 - (r < 0 ? -r : r); rect(14 + i * 20 - w, 16 + r, w * 2 + 1, 1, c); }
    }
    char buf[96]; snprintf(buf, sizeof buf, "EMBERS %d", collected); text(12, 30, buf, RGB(255, 200, 90), 1);
    snprintf(buf, sizeof buf, "%d-%d  %s", L.world, L.idx, WORLD_NAME[L.world]); text(VW - text_w(buf, 1) - 12, 10, buf, RGB(230, 230, 240), 1);
}

static void draw_title(void) {
    draw_bg(1, tick * 0.8f);
    text_c(80, "THE LOST EMBER", RGB(255, 190, 70), 3);
    text_c(124, "PS4 EDITION", RGB(230, 230, 240), 1);
    if ((tick / 30) & 1) text_c(230, "PRESS X TO START", RGB(255, 255, 255), 2);
    text_c(330, "L1 + R1 : UNLOCK ALL LEVELS", RGB(170, 170, 190), 1);
    if (cheatAll) text_c(310, "ALL LEVELS UNLOCKED", RGB(120, 255, 140), 1);
}
static void draw_select(void) {
    draw_bg(selW, tick * 0.6f);
    char b[96]; snprintf(b, sizeof b, "WORLD %d", selW); text_c(30, b, RGB(255, 190, 70), 2);
    text_c(66, WORLD_NAME[selW], RGB(240, 240, 250), 2);
    for (int i = 1; i <= 10; i++) {
        int n = (selW - 1) * 10 + i; int ok = cheatAll || n <= unlocked + 1;
        int x = 70 + (i - 1) * 52, y = 150;
        uint32_t c = ok ? RGB(40, 50, 80) : RGB(25, 25, 30);
        rect(x, y, 44, 44, i == selI ? RGB(255, 200, 80) : RGB(10, 10, 14)); rect(x + 2, y + 2, 40, 40, c);
        snprintf(b, sizeof b, "%d", i); text(x + 22 - text_w(b, 1) / 2, y + 16, b, ok ? RGB(255, 255, 255) : RGB(90, 90, 100), 1);
        if (i == 10) text(x + 2, y + 46, "BOSS", RGB(255, 90, 80), 1);
    }
    snprintf(b, sizeof b, "TOTAL EMBERS: %d", totalEmbers); text_c(240, b, RGB(255, 200, 90), 1);
    text_c(290, "LEFT/RIGHT: WORLD   UP/DOWN: LEVEL   X: PLAY   O: BACK", RGB(210, 210, 225), 1);
    text_c(310, "IN GAME:  X JUMP   SQUARE DASH   O ATTACK   OPTIONS PAUSE", RGB(210, 210, 225), 1);
}

/* ------------------------------------------------------------ الواجهة العامة */
int game_init(void) {
    char path[96]; int miss = 0;
    for (int w = 1; w <= 11; w++) { snprintf(path, sizeof path, "/app0/assets/gfx/bg%02d.raw", w); bg[w] = load_rgba(path, BGW * BGH); if (!bg[w]) miss++; }
    playerImg = load_rgba("/app0/assets/gfx/player.raw", 6 * 8 * 96 * 80); if (!playerImg) miss++;
    enemyImg = load_rgba("/app0/assets/gfx/enemy.raw", 11 * 8 * 48 * 48); if (!enemyImg) miss++;
    long sz = 0; unsigned char *p = plat_load("/app0/assets/gfx/pal.raw", &sz);
    if (p && sz >= 99) memcpy(palette, p, 99); else miss++;
    free(p);
    unsigned char *f = plat_load("/app0/assets/gfx/font.raw", &sz);
    if (f && sz >= 95 + 95 * 96) { fontAdv = f; fontImg = f + 95; } else miss++;
    load_progress();
    selW = unlocked / 10 + 1; if (selW > 11) selW = 11;
    selI = unlocked % 10 + 1; if (unlocked >= 110) { selW = 11; selI = 10; }
    g_track = 0; state = ST_TITLE;
    return miss;
}

void game_update(uint32_t btn, int lx, int ly) {
    (void)ly;
    uint32_t press = btn & ~prevBtn; prevBtn = btn; tick++;
    switch (state) {
    case ST_TITLE:
        g_track = 0;
        if ((btn & B_L1) && (btn & B_R1)) cheatAll = 1;
        if (press & B_CROSS) state = ST_SELECT;
        break;
    case ST_SELECT:
        g_track = 0;
        if (press & B_LEFT) { selW = selW > 1 ? selW - 1 : 11; }
        if (press & B_RIGHT) { selW = selW < 11 ? selW + 1 : 1; }
        if (press & B_UP) { selI = selI > 1 ? selI - 1 : 10; }
        if (press & B_DOWN) { selI = selI < 10 ? selI + 1 : 1; }
        if (press & B_CIRCLE) state = ST_TITLE;
        if (press & B_CROSS) { int n = (selW - 1) * 10 + selI; if (cheatAll || n <= unlocked + 1) start_level(selW, selI); }
        break;
    case ST_PLAY: update_play(btn, press, lx); break;
    case ST_PAUSE:
        if (press & (B_CROSS | B_OPTIONS)) state = ST_PLAY;
        if (press & B_SQUARE) start_level(L.world, L.idx);
        if (press & B_CIRCLE) { state = ST_SELECT; g_track = 0; }
        break;
    case ST_WIN:
        winTimer++;
        if (winTimer > 20 && (press & B_CROSS)) {
            int n = (L.world - 1) * 10 + L.idx;
            if (n >= 110) { state = ST_END; break; }
            int w = L.world, i = L.idx + 1; if (i > 10) { i = 1; w++; }
            selW = w; selI = i; start_level(w, i);
        }
        if (winTimer > 20 && (press & B_CIRCLE)) { selW = L.world; selI = L.idx; state = ST_SELECT; g_track = 0; }
        break;
    case ST_END:
        if (press & B_CROSS) { state = ST_TITLE; g_track = 0; }
        break;
    }
}

void game_draw(uint32_t *fb) {
    FB = fb;
    switch (state) {
    case ST_TITLE: draw_title(); break;
    case ST_SELECT: draw_select(); break;
    case ST_PLAY: draw_world(); break;
    case ST_PAUSE:
        draw_world(); for (int i = 0; i < VW * VH; i++) FB[i] = (FB[i] >> 2 & 0x3F3F3F3Fu) | 0xFF000000u;
        text_c(110, "PAUSED", RGB(255, 200, 80), 3);
        text_c(190, "X : RESUME", RGB(255, 255, 255), 2); text_c(220, "SQUARE : RESTART LEVEL", RGB(255, 255, 255), 1);
        text_c(240, "O : LEVEL SELECT", RGB(255, 255, 255), 1);
        break;
    case ST_WIN: {
        draw_world();
        for (int i = 0; i < VW * VH; i++) FB[i] = ((FB[i] >> 1) & 0x7F7F7F7Fu) | 0xFF000000u;
        char b[64]; text_c(90, "LEVEL COMPLETE", RGB(255, 200, 80), 3);
        snprintf(b, sizeof b, "EMBERS: %d", collected); text_c(160, b, RGB(255, 255, 255), 2);
        text_c(230, "X : NEXT LEVEL     O : LEVEL SELECT", RGB(255, 255, 255), 1);
        break; }
    case ST_END:
        draw_bg(11, tick * 1.0f);
        text_c(110, "THE END", RGB(255, 200, 80), 4); text_c(190, "YOU FINISHED ALL 110 LEVELS", RGB(255, 255, 255), 1);
        text_c(230, "PRESS X", RGB(255, 255, 255), 2);
        break;
    }
}
