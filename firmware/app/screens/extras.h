#ifndef EXTRAS_H
#define EXTRAS_H

#include "common.h"

/* Extra pages of the clock screen: each one lives in its own file and is
 * listed once in extras.c. To remove a page, delete its line there and its
 * file; nothing else refers to it. (The drawings in animals.c are
 * shared by the pet, the game and the screensaver.) A page covers the whole screen, 320 x 172. */
typedef struct {
    const char *name;            /* in the list of pages in the settings */
    /* full = the screen holds something else: paint everything. Otherwise only
     * what changed since the last draw has to be painted. */
    void (*draw)(GfxFb *fb, GfxColor ink, GfxColor bg, int full);
    int  (*tick)(u32 now);       /* while the page is up; 1 = draw again */
    /* The rest is optional (NULL). */
    void (*key)(u8 code);        /* a key pressed while the page is up */
    void (*held)(u8 code);       /* the same key held down, again and again */
    void (*enter)(void);         /* Fn+Enter while the page is up */
    void (*typed)(u32 t_ms);     /* every typing key, whatever page is up */
} ExtraPage;

extern const ExtraPage *const EXTRA_PAGES[];
extern const int EXTRA_COUNT;

/* Pages switched off in the settings, one bit each: focus, stats, then the
 * extra pages in their order. 0 = all pages on. Host-pokeable. */
extern volatile u8 g_page;                  /* the page that is up (screen_neon.c) */
extern volatile u8 g_pages_off;
#define PAGE_BIT_EXTRA 2                    /* bit of the first extra page */

void extras_typed(u32 t_ms);

/* The pages */
extern const ExtraPage page_goal, page_pet, page_combo, page_game;

/* Screensaver (saver.c): drawn over the clock page or the daily goal when nobody types. */
extern volatile u8 g_saver;                 /* SAVER_*; host-pokeable */
#define SAVER_IDLE_MS 60000u
#ifdef CUSTOM_SAVER
/* `make CUSTOM_SAVER=folder` adds a screensaver of your own from the .c files in that
 * folder. One of them defines this. */
typedef struct {
    const char *name;                       /* on the settings page */
    GfxColor (*back)(GfxColor bg);          /* the colour behind it; bg: the one from the settings */
    void (*start)(void);
    int  (*tick)(void);                     /* 1: draw again */
    void (*draw)(GfxFb *fb, GfxColor ink, GfxColor bg, int full);
} CustomSaver;
extern const CustomSaver custom_saver;
enum { SAVER_PENGUIN, SAVER_OFF, SAVER_CUSTOM, SAVER_COUNT };
static inline int saver_on(void) { return g_saver != SAVER_OFF; }
static inline GfxColor saver_back(GfxColor bg) { return g_saver == SAVER_CUSTOM ? custom_saver.back(bg) : bg; }
#else
enum { SAVER_PENGUIN, SAVER_OFF, SAVER_COUNT };
static inline int saver_on(void) { return g_saver < SAVER_OFF; }
static inline GfxColor saver_back(GfxColor bg) { return bg; }
#endif
void saver_start(void);
int  saver_tick(void);
void saver_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full);

/* The daily goal is reached (goal_party.c): a flame over the clock, the
 * stats and the daily goal page, until Esc. */
void party_start(void);
int  party_tick(u32 now);
void party_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full);
u32  goal_pct(u32 keys);                    /* of the daily goal; goes on past 100 */

/* The keyboard's own status, opened from the settings (kbd_status.c). */
int  kbd_status_changed(void);              /* since it was last drawn */
void kbd_status_draw(GfxFb *fb, GfxColor ink, GfxColor bg);

extern volatile u8 g_pet;                   /* which animal the pet is; host-pokeable */

/* Drawing helpers shared with the main pages (screen_neon.c). */
#define PAGE_EDGE 3                         /* kept free all round */
#define PAGE_SIDE 12                        /* gap to the side edges */
u16  blend565(u16 fg, u16 bg, int num, int den);
int  u2s(char *b, u32 v);                   /* digits, no terminator */
int  fmt_num(char *b, u32 v);               /* 12.345, terminated */
int  big_num(GfxFb *fb, int x, int y, u32 v, GfxColor c);
void text_center(GfxFb *fb, const GfxFont *f, int x0, int W, int y,
                 const char *t, GfxColor c);
/* A line that says which keys do what: small text with drawn arrows, centred. */
#define HINT_UP     "\1"
#define HINT_DOWN   "\2"
#define HINT_LEFT   "\3"
#define HINT_RIGHT  "\4"
#define HINT_UPDOWN HINT_UP HINT_DOWN
#define HINT_SIDES  HINT_LEFT HINT_RIGHT
int  hint_width(const char *t);
void draw_hint(GfxFb *fb, int x0, int W, int y, const char *t, GfxColor c);
void draw_arrow(GfxFb *fb, int x, int y, char dir, GfxColor c);   /* 9 x 9 */
void sample_time(char *b);                  /* HH:MM in the chosen format */
void draw_big_text(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg);  /* digits, as one typed key */
void draw_big_thousands(GfxFb *fb, u32 v, GfxColor fg, GfxColor bg);      /* 1.000 to 9.999 */
void draw_word(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg);      /* the same font, for words */

/* Animals and scenery (animals.c), in their own colours. The first PET_COUNT
 * can be chosen as the pet. */
enum { ANIMAL_DOG, ANIMAL_CAT, ANIMAL_PENGUIN, ANIMAL_MALTESE, ANIMAL_CHICK, ANIMAL_DINO, ANIMAL_SCENE, ANIMAL_COUNT };
#define PET_COUNT 4
enum { POSE_RUN, POSE_SIT, POSE_SLEEP, POSE_SLIDE, POSE_GALLOP, POSE_WALK, POSE_CANTER,
       POSE_SLIP, POSE_COUNT };             /* slide: the penguins; gallop, walk, canter: the dogs;
                                             * slip: the big penguin */
enum { POSE_HEART, POSE_CLOUD, POSE_CACTUS, POSE_FLYER, POSE_FISH };           /* of ANIMAL_SCENE */
#define RUN_FRAMES 6                        /* one stride, in every gait */
enum { SIT_STILL, SIT_BLINK, SIT_LOOK };    /* frames of POSE_SIT; look: the penguins */
enum { DINO_STILL, DINO_ROAR, DINO_HIT };   /* frames of the dino's POSE_SIT */
enum { SLIDE_FLAT, SLIDE_SLOPE, SLIDE_DIVE, SLIDE_LEAP };   /* frames of the chick's POSE_SLIDE */
enum { FISH_UP, FISH_FLAT, FISH_DOWN, FISH_BACK };     /* frames of POSE_FISH; back: to the left */
typedef struct { int x, y, w, h; } Box;
/* x = the middle, ground = the row under the feet. Returns the box to clear
 * before the next frame. The plain version is all in one colour. */
int  animal_has(int animal, int pose);
Box  animal_box(int animal, int pose, int x, int ground);
Box  animal_draw(GfxFb *fb, int animal, int pose, int frame, int x, int ground);
Box  animal_draw_plain(GfxFb *fb, int animal, int pose, int frame, int x, int ground,
                       GfxColor c);

#endif /* EXTRAS_H */
