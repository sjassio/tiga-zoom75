#ifndef EXTRAS_H
#define EXTRAS_H

#include "common.h"

/* Extra pages of the clock screen: each one lives in its own file and is
 * listed once in extras.c. To remove a page, delete its line there and its
 * file; nothing else refers to it. (The cat drawings in cat.c are shared by
 * the pet and the game.) A page covers the whole screen, 320 x 172. */
typedef struct {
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

void extras_typed(u32 t_ms);

/* The pages */
extern const ExtraPage page_goal, page_pet, page_combo, page_game;

/* Screensaver (saver.c): drawn over the clock page when nobody types. */
extern volatile u8 g_saver;                 /* SAVER_*; host-pokeable */
enum { SAVER_MIX, SAVER_LIFE, SAVER_SHAPE, SAVER_BOUNCE, SAVER_OFF, SAVER_COUNT };
#define SAVER_IDLE_MS 60000u
void saver_start(void);
int  saver_tick(void);
void saver_draw(GfxFb *fb, GfxColor ink, GfxColor bg, int full);

/* Drawing helpers shared with the main pages (screen_neon.c). */
#define PAGE_SIDE 12                        /* gap to the side edges */
u16  blend565(u16 fg, u16 bg, int num, int den);
int  u2s(char *b, u32 v);                   /* digits, no terminator */
int  fmt_num(char *b, u32 v);               /* 12.345, terminated */
int  big_num(GfxFb *fb, int x, int y, u32 v, GfxColor c);
void text_center(GfxFb *fb, const GfxFont *f, int x0, int W, int y,
                 const char *t, GfxColor c);
void sample_time(char *b);                  /* HH:MM in the chosen format */
void draw_type_rle(GfxFb *fb, const char *s, GfxColor fg, GfxColor bg);

/* The cat (cat.c) */
enum { CAT_RUN1, CAT_RUN2, CAT_SIT, CAT_SLEEP };
int  cat_width(int pose);                   /* in cat pixels */
int  cat_height(int pose);
void cat_draw(GfxFb *fb, int pose, int x, int y, int scale, GfxColor ink, GfxColor bg);

#endif /* EXTRAS_H */
