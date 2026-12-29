#include "extras.h"
#include "gfx_shapes.h"

/* Screensaver: after a minute without a key the clock page or the daily goal makes
 * way for a penguin. It has a few small adventures that take turns; any key brings
 * the page back.
 *
 * A scene is two functions: one that moves things (every FRAME_MS) and one that
 * paints what stands still. What moves is put in s_actor[], and only the
 * places where an actor was or is are painted again. To remove a scene, delete
 * its functions and its line in SCENES. */

#ifdef CUSTOM_SAVER
volatile u8 g_saver __attribute__((used)) = SAVER_CUSTOM;
#else
volatile u8 g_saver __attribute__((used)) = SAVER_PENGUIN;
#endif

#define FRAME_MS  33u
#define ICE_Y     150             /* the ground */
#define OUT       70              /* this far off the screen the big penguin is gone */
#define OUT_SMALL 36
#define IN        40              /* and this far when it walks in */
#define IN_SMALL  24
#define PAUSE     20              /* frames with nobody there, between two scenes */

#define C_ICE     0x9EBE          /* the scenery has its own colours, like the animals */
#define C_SHINE   0xEFDF
#define C_ROCK    0x5B70
#define C_ROCK_D  0x4A8D
#define C_SNOW    0xEFBF
#define C_SNOW_D  0xB61B
#define C_WATER   0x2BB5
#define C_WAVE    0x7DFB
#define C_FLAG    0xE28A
#define C_ROD     0xA3A8

/* ---- what moves ---- */
enum { K_NONE, K_ANIMAL, K_SPLASH, K_FLAG, K_ROD, K_FLOE, K_WAVES };
typedef struct {
    u8  kind, animal, pose, frame;
    int x, y;                     /* the middle, and the row under the feet */
} Actor;
#define ACTORS 5
static Actor s_actor[ACTORS];
static int   s_floor;             /* nothing is drawn below this row: under water */

static int s_act, s_t;            /* act of the scene, frames in this act */
static int s_x16, s_v16;          /* the penguin's place and speed, in 1/16 px */
static int s_ground;              /* 1/16 px walked: keeps the feet in step */
static u32 s_ms;
static u8  s_scene, s_new;        /* s_new: another scene, paint everything */

static void act(int a) { s_act = a; s_t = 0; }

static void put(int slot, int kind, int x, int y) { s_actor[slot] = (Actor){ .kind = (u8)kind, .x = x, .y = y }; }
static void put_animal(int slot, int animal, int pose, int frame, int x, int y)
{
    s_actor[slot] = (Actor){ K_ANIMAL, (u8)animal, (u8)pose, (u8)frame, x, y };
}

/* Walk on by v16 and give the frame that goes with it; a stride is len px. */
static int walk(int v16, int len)
{
    s_x16 += v16;
    s_ground = (s_ground + v16) % (len * 16);
    return s_ground * RUN_FRAMES / (len * 16);
}
#define STRIDE_BIG   20
#define STRIDE_SMALL 11

static int hop(int t, int frames, int high) { return GfxSinQ12(t % frames * 180 / frames) * high >> 12; }
static int blink(int t) { return t % 50 < 4 ? SIT_BLINK : SIT_STILL; }

/* ---- 1: walks in, looks around, hops, slides off ---- */
static int classic_step(void)
{
    int x = s_x16 / 16;
    if (s_act == 0) {
        put_animal(0, ANIMAL_PENGUIN, POSE_RUN, walk(13, STRIDE_BIG), x, ICE_Y);
        if (x >= LCD_W / 2) act(1);
    } else if (s_act == 1) {
        put_animal(0, ANIMAL_PENGUIN, POSE_SIT, s_t >= 21 && s_t < 57 ? SIT_LOOK : blink(s_t), x, ICE_Y);
        if (s_t >= 90) act(2);
    } else if (s_act == 2) {
        put_animal(0, ANIMAL_PENGUIN, POSE_SIT, SIT_STILL, x, ICE_Y - hop(s_t, 18, 16));
        if (s_t >= 35) act(3);
    } else {
        s_x16 += 32 + s_t * 2;
        put_animal(0, ANIMAL_PENGUIN, POSE_SLIDE, 0, x, ICE_Y);
    }
    return x > LCD_W + OUT;
}

/* ---- 2: a patch of ice ---- */
#define RINK_X0 84
#define RINK_X1 262
static int ice_step(void)
{
    int x = s_x16 / 16;
    if (s_act == 0) {                            /* no idea what is coming */
        put_animal(0, ANIMAL_PENGUIN, POSE_RUN, walk(16, STRIDE_BIG), x, ICE_Y);
        if (x >= RINK_X0 + 6) { s_v16 = 62; act(1); }
    } else if (s_act == 1) {                     /* no grip at all */
        s_x16 += s_v16;
        if (s_t % 2 == 0 && s_v16 > 26) s_v16--;
        put_animal(0, ANIMAL_PENGUIN, POSE_SLIP, s_t / 5 & 1, x, ICE_Y + 1);
        if (x >= RINK_X1 - 12) act(2);
    } else if (s_act == 2) {                     /* back on the snow with a jump */
        s_x16 += 24;
        put_animal(0, ANIMAL_PENGUIN, POSE_SIT, SIT_STILL, x, ICE_Y - hop(s_t, 16, 14));
        if (s_t >= 15) act(3);
    } else if (s_act == 3) {                     /* what was that? */
        put_animal(0, ANIMAL_PENGUIN, POSE_SIT, s_t >= 14 && s_t < 58 ? SIT_LOOK : blink(s_t), x, ICE_Y);
        if (s_t >= 75) act(4);
    } else {
        put_animal(0, ANIMAL_PENGUIN, POSE_RUN, walk(16, STRIDE_BIG), x, ICE_Y);
    }
    return x > LCD_W + OUT;
}
static void snow_line(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    GfxFillRect(fb, 0, ICE_Y, LCD_W, 2, blend565(ink, bg, 1, 2));
}
static void ice_back(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    snow_line(fb, ink, bg);
    for (int i = 0; i < 9; i++) {                /* flat on top, round below */
        int in = i < 3 ? 0 : (i - 2) * (i - 2) / 2;
        GfxFillRect(fb, RINK_X0 + in, ICE_Y + i, RINK_X1 - RINK_X0 - 2 * in, 1, i == 0 ? C_SHINE : C_ICE);
    }
    static const u8 SHINE[4][3] = { { 18, 3, 26 }, { 60, 5, 14 }, { 96, 3, 34 }, { 142, 4, 18 } };
    for (int i = 0; i < 4; i++) GfxFillRect(fb, RINK_X0 + SHINE[i][0], ICE_Y + SHINE[i][1], SHINE[i][2], 1, C_SHINE);
}

/* ---- 3: up a mountain and down the other side on its belly ---- */
#define PEAK_X  182
#define PEAK_Y  66
#define FOOT_X  14                /* where the way up starts */
static int slope16(int x)         /* the row of the ground at x, in 1/16 px */
{
    int up = x < PEAK_X ? (x - FOOT_X) * 8 : (LCD_W + 4 - x) * 947 / 100;     /* both reach the top */
    if (up < 0) up = 0;
    int y = ICE_Y * 16 - up;
    return y < PEAK_Y * 16 ? PEAK_Y * 16 : y;
}
static int climb_step(void)
{
    int x = s_x16 / 16, y = slope16(x) / 16;
    if (s_act >= 1) put(1, K_FLAG, PEAK_X + 14, slope16(PEAK_X + 14) / 16);
    if (s_act == 0) {
        put_animal(0, ANIMAL_CHICK, POSE_RUN, walk(x < FOOT_X ? 13 : 11, STRIDE_SMALL), x, y + (x > FOOT_X ? 2 : 0));
        if (x >= PEAK_X - 6) act(1);
    } else if (s_act == 1) {                     /* the flag is up: hurray */
        put_animal(0, ANIMAL_CHICK, POSE_SIT, SIT_STILL, x, y + 1 - (s_t < 48 ? hop(s_t, 16, 12) : 0));
        if (s_t >= 60) act(2);
    } else if (s_act == 2) {                     /* the view */
        put_animal(0, ANIMAL_CHICK, POSE_SIT, s_t < 40 ? SIT_LOOK : blink(s_t), x, y + 1);
        if (s_t >= 75) { s_v16 = 20; act(3); }
    } else {
        s_x16 += s_v16;
        s_v16 += 3;
        int flat = x < PEAK_X + 10;
        put_animal(0, ANIMAL_CHICK, POSE_SLIDE, flat ? SLIDE_FLAT : SLIDE_SLOPE, x, y + (flat ? 1 : 14));
    }
    return x > LCD_W + OUT_SMALL && s_t > 60;
}
static void column(GfxFb *fb, int x, int top16, int y1, GfxColor c, GfxColor bg)   /* with a soft top */
{
    int y = top16 / 16;
    if (y >= y1) return;
    GfxFillRect(fb, x, y, 1, 1, blend565(c, bg, 16 - top16 % 16, 16));
    GfxFillRect(fb, x, y + 1, 1, y1 - y - 1, c);
}
static void climb_back(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    GfxColor far = blend565(C_ROCK, bg, 1, 3);
    for (int x = fb->clip.x0; x < fb->clip.x1; x++) {
        int d = x < 78 ? 78 - x : x - 78;        /* a lower one, far away */
        int top = slope16(x), dark = x > PEAK_X;
        column(fb, x, (92 + d) * 16 - d * 4, ICE_Y, far, bg);
        if (top >= ICE_Y * 16) continue;
        GfxColor behind = (92 + d) * 16 - d * 4 < top ? far : bg;
        column(fb, x, top, ICE_Y, dark ? C_ROCK_D : C_ROCK, behind);
        int k = x % 22, edge = PEAK_Y + 24 + (k < 11 ? k : 22 - k);              /* a jagged edge of snow */
        column(fb, x, top, edge, dark ? C_SNOW_D : C_SNOW, behind);
    }
    snow_line(fb, ink, bg);
}

/* ---- 4: fishing ---- */
#define FISHER_X 112
#define HOLE_X   196
#define ROD_X    172              /* the tip */
#define ROD_Y    96
static int fish_step(void)
{
    int x = s_x16 / 16;
    s_actor[2].kind = s_actor[3].kind = K_NONE;
    if (s_act == 0) {
        put_animal(0, ANIMAL_CHICK, POSE_RUN, walk(13, STRIDE_SMALL), x, ICE_Y);
        if (x >= FISHER_X) act(1);
        return 0;
    }
    if (s_act == 6) {                            /* off with dinner on its head */
        put_animal(0, ANIMAL_CHICK, POSE_RUN, walk(16, STRIDE_SMALL), x, ICE_Y);
        put_animal(2, ANIMAL_SCENE, POSE_FISH, FISH_BACK, x, ICE_Y - 44 + 14);
        s_actor[1].kind = K_NONE;
        return x > LCD_W + OUT_SMALL;
    }
    int up = 0, frame = blink(s_t);
    int bite = (s_act == 1 && s_t > 80) || (s_act == 3 && s_t > 60);
    put(1, K_ROD, s_act == 5 ? 0 : 1, bite ? s_t / 2 % 2 * 3 : 0);
    if (s_act == 1 && s_t >= 105) act(2);
    else if (s_act == 2 || s_act == 4) {         /* a fish: the first one falls back in */
        int n = 36, high = 74;
        int away = s_act == 4 ? (HOLE_X - FISHER_X) * s_t / n : 0;
        int end = s_act == 4 ? 44 * s_t / n : 0; /* it ends on the head */
        put_animal(2, ANIMAL_SCENE, POSE_FISH, s_act == 4 ? FISH_BACK : s_t < 13 ? FISH_UP : s_t < 23 ? FISH_FLAT : FISH_DOWN,
                   HOLE_X - away, ICE_Y + 14 - end - (GfxSinQ12(s_t * 180 / n) * high >> 12));
        if (s_t < 14 || s_act == 2) put(3, K_SPLASH, HOLE_X, s_t < 14 ? s_t : s_t - 28);
        if (s_act == 2 && s_t < 42 && s_t >= n) s_actor[2].kind = K_NONE;
        if (s_t >= (s_act == 2 ? 42 : n)) act(s_act + 1);
        frame = SIT_STILL;
    } else if (s_act == 3 && s_t >= 85) act(4);
    else if (s_act == 5) {                       /* got one */
        up = hop(s_t, 16, 12);
        put_animal(2, ANIMAL_SCENE, POSE_FISH, FISH_BACK, FISHER_X, ICE_Y - 44 + 14 - up);
        if (s_t >= 47) { act(6); }
    }
    put_animal(0, ANIMAL_CHICK, POSE_SIT, frame, FISHER_X, ICE_Y - up);
    return 0;
}
static void fish_back(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    snow_line(fb, ink, bg);
    static const u8 HALF[7] = { 14, 19, 21, 21, 20, 17, 11 };
    for (int i = 0; i < 7; i++) {
        GfxFillRect(fb, HOLE_X - HALF[i] - 2, ICE_Y - 1 + i, 2 * HALF[i] + 4, 1, C_ICE);
        if (i > 0 && i < 6) GfxFillRect(fb, HOLE_X - HALF[i] + 1, ICE_Y - 1 + i, 2 * HALF[i] - 2, 1, C_WATER);
    }
}

/* ---- 5: on a floe over the sea, with a dive ---- */
#define SEA_Y    138
#define FLOE_W   84
#define FLOE_T   7                /* above the water */
static int floe_x16;
static int bob(void) { return GfxSinQ12((int)(s_ms / 8u % 360u)) * 2 >> 12; }
static int floe_step(void)
{
    if (s_act == 0 && s_t == 1) floe_x16 = -60 * 16;
    floe_x16 += 9;
    int fx = floe_x16 / 16, top = SEA_Y - FLOE_T + bob();
    put(1, K_FLOE, fx, top);
    put(3, K_WAVES, 0, 0);
    s_actor[2].kind = K_NONE;
    s_floor = SEA_Y + 1;
    int t = s_t, n = 26;
    if (s_act == 0) {                            /* enjoys the ride */
        put_animal(0, ANIMAL_CHICK, POSE_SIT, t % 160 > 60 && t % 160 < 95 ? SIT_LOOK : blink(t), fx, top + 1);
        if (fx >= 92) act(1);
    } else if (s_act == 1 || s_act == 3) {       /* in, and out again on the other side */
        int out = s_act == 3;
        int far = out ? -74 * (n - t) / n : 74 * t / n;
        int y = top - (GfxSinQ12(t * 180 / n) * 46 >> 12) + (out ? 44 * (n - t) / n : 44 * t / n);
        put_animal(0, ANIMAL_CHICK, out && t > 18 ? POSE_SIT : POSE_SLIDE,
                   out ? (t > 18 ? SIT_STILL : SLIDE_LEAP) : t < 8 ? SLIDE_FLAT : t < 15 ? SLIDE_SLOPE : SLIDE_DIVE, fx + far, y);
        if (out && t < 14) put(2, K_SPLASH, fx - 74, t);
        if (t >= n) { s_v16 = fx + 74; act(s_act + 1); }
    } else if (s_act == 2) {                     /* under water */
        s_actor[0].kind = K_NONE;
        if (t < 14) put(2, K_SPLASH, s_v16, t);
        if (t >= 55) act(3);
    } else {
        put_animal(0, ANIMAL_CHICK, POSE_SIT, blink(t), fx, top + 1 - (t < 32 ? hop(t, 16, 10) : 0));
    }
    return fx > LCD_W + FLOE_W / 2 + 4;
}
static void floe_back(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    (void)ink; (void)bg;
    GfxFillRect(fb, 0, SEA_Y + 2, LCD_W, LCD_H - SEA_Y - 2, C_WATER);
}

/* ---- 6: out with the little ones ---- */
static int family_step(void)
{
    static const u8 BACK[2] = { 62, 100 };
    int x = s_x16 / 16;
    if (s_act == 0 || s_act == 3) {
        int f = walk(13, STRIDE_BIG);
        put_animal(0, ANIMAL_PENGUIN, POSE_RUN, f, x, ICE_Y);
        for (int i = 0; i < 2; i++)
            put_animal(1 + i, ANIMAL_CHICK, POSE_RUN, x * RUN_FRAMES / STRIDE_SMALL + 600 + i * 3, x - BACK[i], ICE_Y);
        if (s_act == 0 && x >= 200) act(1);
    } else if (s_act == 1) {                     /* everybody there? */
        put_animal(0, ANIMAL_PENGUIN, POSE_SIT, s_t >= 10 && s_t < 90 ? SIT_LOOK : SIT_STILL, x, ICE_Y);
        for (int i = 0; i < 2; i++) {
            int t = s_t - 30 - i * 18;           /* one by one: here! */
            put_animal(1 + i, ANIMAL_CHICK, POSE_SIT, blink(s_t + i * 20), x - BACK[i], ICE_Y - (t > 0 && t < 16 ? hop(t, 16, 14) : 0));
        }
        if (s_t >= 100) act(2);
    } else {                                     /* the big one slides off, the others after it */
        s_v16 = s_t * 32 + s_t * s_t;
        put_animal(0, ANIMAL_PENGUIN, POSE_SLIDE, 0, x + s_v16 / 16, ICE_Y);
        for (int i = 0; i < 2; i++) {
            int t = s_t - 22 - i * 14;
            if (t <= 0) put_animal(1 + i, ANIMAL_CHICK, POSE_SIT, SIT_STILL, x - BACK[i], ICE_Y);
            else        put_animal(1 + i, ANIMAL_CHICK, POSE_SLIDE, SLIDE_FLAT, x - BACK[i] + (t * 32 + t * t) / 16, ICE_Y);
        }
        return s_t > 110;
    }
    return 0;
}

typedef struct {
    int  (*step)(void);           /* 1 = the scene is over */
    void (*back)(GfxFb *fb, GfxColor ink, GfxColor bg);
    int  from;                    /* where the penguin starts */
} Scene;
static const Scene SCENES[] = {
    { classic_step, snow_line,  -IN },
    { ice_step,     ice_back,   -IN },
    { climb_step,   climb_back, -IN_SMALL },
    { family_step,  snow_line,  -IN },
    { fish_step,    fish_back,  -IN_SMALL },
    { floe_step,    floe_back,  0 },
};
#define SCENE_COUNT ((int)(sizeof SCENES / sizeof SCENES[0]))
static int s_pause;

static void begin(void)
{
    for (int i = 0; i < ACTORS; i++) s_actor[i].kind = K_NONE;
    s_x16 = SCENES[s_scene].from * 16;
    s_v16 = s_ground = s_pause = 0;
    s_floor = LCD_H;
    s_new = 1;
    act(0);
}

void saver_start(void)
{
#ifdef CUSTOM_SAVER
    custom_saver.start();                        /* both: the setting can change meanwhile */
#endif
    static u8 again;                             /* another one than last time */
    if (again) s_scene = (u8)((s_scene + 1) % SCENE_COUNT);
    again = 1;
    begin();
    s_ms = fr_millis();
}

int saver_tick(void)
{
#ifdef CUSTOM_SAVER
    if (g_saver == SAVER_CUSTOM) return custom_saver.tick();
#endif
    u32 now = fr_millis();
    if (now - s_ms < FRAME_MS) return 0;
    s_ms = now;
    if (s_pause) {
        if (++s_pause < PAUSE) return 0;
        s_scene = (u8)((s_scene + 1) % SCENE_COUNT);
        begin();
        return 1;
    }
    s_t++;
    if (SCENES[s_scene].step()) s_pause = 1;
    return 1;
}

/* ---- drawing ---- */
#define DROPS 7
static void splash(GfxFb *fb, int cx, int t)
{
    static const s8 VX[DROPS] = { -9, -6, -3, 0, 4, 6, 9 };
    static const u8 VY[DROPS] = { 22, 30, 37, 41, 35, 31, 21 };
    if (t < 0) return;
    for (int i = 0; i < DROPS; i++) {
        int up = (VY[i] * t - 3 * t * t) / 8;
        if (up >= 0) GfxFillRect(fb, cx + VX[i] * t / 5, s_floor < LCD_H ? SEA_Y - up - 3 : ICE_Y - up - 3, 3, 3, C_WAVE);
    }
}

static Box actor_box(const Actor *a)
{
    switch (a->kind) {
    case K_ANIMAL: return animal_box(a->animal, a->pose, a->x, a->y);
    case K_SPLASH: return (Box){ a->x - 28, 74, 60, ICE_Y - 74 };
    case K_FLAG:   return (Box){ a->x - 1, a->y - 28, 18, 30 };
    case K_ROD:    return (Box){ FISHER_X + 8, ROD_Y - 2, HOLE_X - FISHER_X - 4, ICE_Y - ROD_Y + 7 };
    case K_FLOE:   return (Box){ a->x - FLOE_W / 2 - 1, a->y, FLOE_W + 2, FLOE_T + 9 };
    case K_WAVES:  return (Box){ 0, SEA_Y - 1, LCD_W, 13 };
    default:       return (Box){ 0, 0, 0, 0 };
    }
}

static void actor_draw(GfxFb *fb, const Actor *a, GfxColor ink)
{
    switch (a->kind) {
    case K_ANIMAL:
        if (s_floor < LCD_H) {                   /* what is under water is not seen */
            GfxClip c = GfxFbPushClip(fb, (GfxBoundingBox){ 0, 0, LCD_W, s_floor });
            animal_draw(fb, a->animal, a->pose, a->frame, a->x, a->y);
            GfxFbPopClip(fb, c);
        } else animal_draw(fb, a->animal, a->pose, a->frame, a->x, a->y);
        break;
    case K_SPLASH: splash(fb, a->x, a->y); break;
    case K_FLAG:
        GfxFillRect(fb, a->x, a->y - 27, 2, 29, ink);
        for (int i = 0; i < 11; i++) GfxFillRect(fb, a->x + 2, a->y - 27 + i, i < 6 ? 3 + 2 * i : 23 - 2 * i, 1, C_FLAG);
        break;
    case K_ROD: {                                /* x: the line is out, y: a tug */
        int tip = ROD_Y + a->y;
        GfxLine(fb, FISHER_X + 11, ICE_Y - 16, ROD_X, tip, C_ROD);
        GfxLine(fb, FISHER_X + 11, ICE_Y - 15, ROD_X, tip + 1, C_ROD);
        if (!a->x) break;
        GfxLine(fb, ROD_X, tip, HOLE_X, ICE_Y - 2 + a->y, blend565(ink, C_ROCK, 1, 2));
        GfxFillRect(fb, HOLE_X - 2, ICE_Y - 3 + a->y, 5, 3, C_FLAG);
        GfxFillRect(fb, HOLE_X - 2, ICE_Y + a->y, 5, 2, C_SNOW);
        break;
    }
    case K_FLOE:
        for (int i = 0; i < FLOE_T + 8; i++) {
            int in = i < 2 ? 2 - i : i <= FLOE_T ? 0 : (i - FLOE_T) * 3;
            GfxFillRect(fb, a->x - FLOE_W / 2 + in, a->y + i, FLOE_W - 2 * in, 1,
                        i < 4 ? C_SNOW : i <= FLOE_T ? C_ICE : blend565(C_ICE, C_WATER, 1, 3));
        }
        break;
    case K_WAVES: {
        int far = (int)(s_ms / 60u % 40u), near = (int)(s_ms / 35u % 64u);
        for (int x = -far; x < LCD_W; x += 40) GfxFillRect(fb, x, SEA_Y + 1, 22, 1, C_WAVE);
        for (int x = -near; x < LCD_W; x += 64) GfxFillRect(fb, x, SEA_Y + 9, 14, 2, C_WAVE);
        break;
    }
    default: break;
    }
}

/* Farthest first: the penguin before its floe would stand behind it. */
static void paint(GfxFb *fb, GfxColor ink, GfxColor bg)
{
    GfxFillRect(fb, 0, 0, LCD_W, LCD_H, bg);
    SCENES[s_scene].back(fb, ink, bg);
    for (int i = ACTORS - 1; i >= 0; i--) actor_draw(fb, &s_actor[i], ink);
}

void saver_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full)
{
#ifdef CUSTOM_SAVER
    if (g_saver == SAVER_CUSTOM) { custom_saver.draw(fb, ink, bg, full); return; }
#endif
    static Box was[ACTORS];                      /* where they were drawn */
    if (s_new) { s_new = 0; full = 1; }
    if (full) paint(fb, ink, bg);
    for (int i = 0; i < ACTORS; i++) {
        Box o = was[i], n = actor_box(&s_actor[i]);
        was[i] = n;
        if (full) continue;
        if (!n.w) n = o;
        if (!o.w) o = n;
        if (!n.w) continue;
        int x0 = o.x < n.x ? o.x : n.x, y0 = o.y < n.y ? o.y : n.y;
        int x1 = o.x + o.w > n.x + n.w ? o.x + o.w : n.x + n.w;
        int y1 = o.y + o.h > n.y + n.h ? o.y + o.h : n.y + n.h;
        GfxClip c = GfxFbPushClip(fb, (GfxBoundingBox){ (s16)x0, (s16)y0, (s16)(x1 - x0), (s16)(y1 - y0) });
        if (fb->clip.x0 < fb->clip.x1 && fb->clip.y0 < fb->clip.y1) paint(fb, ink, bg);
        GfxFbPopClip(fb, c);
    }
}
