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
    void (*enter)(void);         /* Fn+Enter while the page is up */
    void (*typed)(u32 t_ms);     /* every typing key, whatever page is up */
} ExtraPage;

extern const ExtraPage *const EXTRA_PAGES[];
extern const int EXTRA_COUNT;

/* Pages switched off in the settings, one bit each: focus, stats, then the
 * extra pages in their order. 0 = all pages on. Host-pokeable. */
extern volatile u8 g_pages_off;
#define PAGE_BIT_EXTRA 2                    /* bit of the first extra page */

void extras_typed(u32 t_ms);

/* The pages */
extern const ExtraPage page_goal, page_pet, page_combo, page_game;

/* Screensaver (saver.c): drawn over the clock page when nobody types. */
extern volatile u8 g_saver;                 /* SAVER_*; host-pokeable */
enum { SAVER_PENGUIN, SAVER_OFF, SAVER_COUNT };
#define SAVER_IDLE_MS 60000u
void saver_start(void);
int  saver_tick(void);
void saver_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full);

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
void sample_time(char *b);                  /* HH:MM in the chosen format */
void draw_big_text(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg);  /* digits, as one typed key */
void draw_word(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg);      /* the same font, for words */

/* Animals and scenery (animals.c), in their own colours. The first PET_COUNT
 * can be chosen as the pet. */
enum { ANIMAL_DOG, ANIMAL_CAT, ANIMAL_PENGUIN, ANIMAL_MALTESE, ANIMAL_DINO, ANIMAL_SCENE, ANIMAL_COUNT };
#define PET_COUNT 4
enum { POSE_RUN, POSE_SIT, POSE_SLEEP, POSE_SLIDE, POSE_GALLOP, POSE_COUNT };
                                            /* slide: penguin only; gallop: the dogs */
enum { POSE_HEART, POSE_CLOUD, POSE_CACTUS, POSE_FLYER };                      /* of ANIMAL_SCENE */
#define RUN_FRAMES 6                        /* one stride, trot or gallop */
enum { SIT_STILL, SIT_BLINK, SIT_LOOK };    /* frames of POSE_SIT; look: penguin only */
enum { DINO_STILL, DINO_ROAR, DINO_HIT };   /* frames of the dino's POSE_SIT */
typedef struct { int x, y, w, h; } Box;
/* x = the middle, ground = the row under the feet. Returns the box to clear
 * before the next frame. The plain version is all in one colour. */
int  animal_has(int animal, int pose);
Box  animal_draw(GfxFb *fb, int animal, int pose, int frame, int x, int ground, GfxColor bg);
Box  animal_draw_plain(GfxFb *fb, int animal, int pose, int frame, int x, int ground,
                       GfxColor c, GfxColor bg);

#endif /* EXTRAS_H */
