#include "extras.h"

/* The extra pages, in Fn+PgUp order after the stats page. */
const ExtraPage *const EXTRA_PAGES[] = {
    &page_goal,       /* page_goal.c   daily goal and streak */
    &page_pet,        /* page_pet.c    typing pet */
    &page_combo,      /* page_combo.c  combo counter */
    &page_game,       /* page_game.c   dino jump */
    &page_keyboard,   /* page_keyboard.c what the keyboard says about itself */
};
_Static_assert(sizeof EXTRA_PAGES / sizeof EXTRA_PAGES[0] <= 8 - PAGE_BIT_EXTRA,
               "g_pages_off has no bit left for this page");
const int EXTRA_COUNT = (int)(sizeof EXTRA_PAGES / sizeof EXTRA_PAGES[0]);

void extras_typed(u32 t_ms)
{
    for (int i = 0; i < EXTRA_COUNT; i++)
        if (EXTRA_PAGES[i]->typed) EXTRA_PAGES[i]->typed(t_ms);
}
