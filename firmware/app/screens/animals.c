#include "extras.h"

/* Pixel animals, all facing right. One character is one pixel:
 *   '#' main   'd' shade   'b' coat   'w' wing   'o' orange
 *   'e' eye (background colour)   'x' eye (always dark)   others see-through
 * On a light background the penguin's coat is the dark colour, so it is black
 * and white either way round. */

static const char *const CAT_RUN1[] = {
    "......................#..#.",
    "......................####.",
    "##...................######",
    ".##..................###e##",
    "..#..................######",
    "..##....############.####..",
    "...####################....",
    "....###################....",
    "....###################....",
    "....##################.....",
    "...##################......",
    "..####...........#####.....",
    ".###...............####....",
    "##...................##....",
};
static const char *const CAT_RUN2[] = {
    "......................#..#.",
    "......................####.",
    ".....................######",
    "#....................###e##",
    "##...................######",
    ".###....############.####..",
    "...####################....",
    "....###################....",
    "....###################....",
    "....##################.....",
    ".....################......",
    "......####....#####........",
    ".......####..####..........",
    "........##....##...........",
};
static const char *const CAT_SIT[] = {
    ".............#..#.",
    ".............####.",
    "............######",
    "............###e##",
    "............######",
    "..........######..",
    "........#######...",
    ".......########...",
    "......#########...",
    ".....##########...",
    ".....##########...",
    "#....######.###...",
    "##..#######.###...",
    ".##########.####..",
};
static const char *const CAT_SLEEP[] = {
    "......#########.......",
    "....#############.#..#",
    "...##############.####",
    "..####################",
    "..###############ee#ee",
    "..####################",
    "..###################.",
    ".#####eeeeeeeee#####..",
    "..################....",
};

static const char *const DOG_RUN1[] = {
    "....................#####...",
    "...................dd####...",
    "##.................ddd#e###.",
    ".##................ddd#####d",
    "..#................ddd######",
    "..##...############.dd###...",
    "...#####################....",
    "....####################....",
    "....###dddd############.....",
    "....###ddddd###########.....",
    "....###################.....",
    "...####.........#######.....",
    "..####............####......",
    ".###...............####.....",
    "##...................##.....",
};
static const char *const DOG_RUN2[] = {
    "....................#####...",
    "#..................dd####...",
    "##.................ddd#e###.",
    ".#.................ddd#####d",
    ".##................ddd######",
    "..##...############.dd###...",
    "...#####################....",
    "....####################....",
    "....###dddd############.....",
    "....###ddddd###########.....",
    "....###################.....",
    ".....#####....######........",
    "......####...####...........",
    ".......###...###............",
    "........##...##.............",
};
static const char *const DOG_SIT[] = {
    "............#####...",
    "...........dd####...",
    "...........ddd#e###.",
    "...........ddd#####d",
    "...........ddd######",
    "............dd###...",
    "..........######....",
    ".........#######....",
    "........########....",
    ".......#########....",
    "......##########....",
    "......##########....",
    "#.....######.###....",
    "##...#######.###....",
    ".###########.####...",
};
static const char *const DOG_SLEEP[] = {
    ".....##########.........",
    "...##############.......",
    "..################.###..",
    "..###############dd####.",
    ".################ddd#eee",
    ".################ddd####",
    ".#####eeeeeeeeee#dd####d",
    "..######################",
};

#define PENGUIN_TOP                \
    ".....bbbbbb.......",          \
    "....bbbbbbbb......",          \
    "...bbbbbb##bb.....",          \
    "...bbbbb##x#b.....",          \
    "...bbbbb####oooo..",          \
    "...bbbbbb###ooo...",          \
    "....bbbb###b......",          \
    "...bbbbb####b.....",          \
    "..bbbbb######b....",          \
    "..bbwwb#######b..."
static const char *const PENGUIN_WALK1[] = {
    PENGUIN_TOP,
    ".bbwwwb#######b...",
    ".bbwwwb#######b...",
    ".bwwwwb#######b...",
    "bbwwwbb#######b...",
    "bwwwbbb#######b...",
    ".wwbbbb######bb...",
    "..bbbbbb#####b....",
    "...bbbbbb###bb....",
    "....bbbbbbbbb.....",
    "...ooo.....oo.....",
    "..ooo......oooo...",
};
static const char *const PENGUIN_WALK2[] = {
    PENGUIN_TOP,
    ".bbwwwb#######b...",
    "bbwwwwb#######b...",
    "bwwwwbb#######b...",
    "wwwwbbb#######b...",
    "ww.bbbb#######b...",
    "...bbbb######bb...",
    "..bbbbbb#####b....",
    "...bbbbbb###bb....",
    "....bbbbbbbbb.....",
    ".....oo..oo.......",
    ".....oooooooo.....",
};
static const char *const PENGUIN_SIT[] = {
    PENGUIN_TOP,
    ".bbwwwb#######b...",
    ".bbwwwb#######b...",
    ".bwwwwb#######b...",
    ".bwwwwb#######b...",
    ".bbwwbb#######b...",
    ".bbwwbb######bb...",
    "..bbbbbb#####b....",
    "...bbbbbb###bb....",
    "....bbbbbbbbb.....",
    "....ooo..ooo......",
    "....oooo.oooo.....",
};
static const char *const PENGUIN_SLEEP[] = {
    ".....bbbbbb.......",
    "....bbbbbbbb......",
    "...bbbbbb##bb.....",
    "...bbbbb####b.....",
    "...bbbbb#xxx......",
    "...bbbbbb###ooo...",
    "....bbbb###boo....",
    "...bbbbb####b.....",
    "..bbbbb######b....",
    "..bbwwb#######b...",
    ".bbwwwb#######b...",
    ".bwwwwb#######b...",
    ".bwwwwb#######b...",
    ".bbwwbb######bb...",
    "..bbbbbb#####b....",
    "...bbbbbbbbbb.....",
    "....oooo.oooo.....",
};
static const char *const PENGUIN_SLIDE[] = {
    ".....................bbbb....",
    "....................bbbbbb...",
    ".......bbbbbbbbbbb.bbbbb##b..",
    "o...bbbbbbbbbbbbbbbbbbb##x#..",
    "oobbbbbwwwwwwwwbbbbbbb####ooo",
    ".obbbbbbbwwwwwwwwbbbbb####oo.",
    "oobbbbbbbbbbbb##########b....",
    "o..bbb#################b.....",
    ".....################........",
};

/* A plated dinosaur, for the game. */
static const char *const DINO_RUN1[] = {
    "............dd..............",
    "........dd.dddd.dd..........",
    "....dd.ddddddddddddd........",
    "....dddd#########dddd.......",
    ".....##############dd.####..",
    "....#################.##e##.",
    "...#########################",
    "#.#####################.###.",
    ".#####################......",
    "..####################......",
    "....#################.......",
    "...#####........#####.......",
    "..####............####......",
    ".####..............####.....",
};
static const char *const DINO_RUN2[] = {
    "............dd..............",
    "........dd.dddd.dd..........",
    "....dd.ddddddddddddd........",
    "....dddd#########dddd.......",
    ".....##############dd.####..",
    "....#################.##e##.",
    "#..#########################",
    "#.#####################.###.",
    ".#####################......",
    "..####################......",
    "....#################.......",
    ".....#####....#####.........",
    "......####....####..........",
    "......#####...#####.........",
};

typedef struct { const char *const *rows; u8 w, h; } Pose;
#define P(a, w) { a, w, (u8)(sizeof a / sizeof a[0]) }
static const Pose POSES[ANIMAL_COUNT][POSE_COUNT] = {
    [ANIMAL_DOG]     = { P(DOG_RUN1, 28), P(DOG_RUN2, 28), P(DOG_SIT, 20), P(DOG_SLEEP, 24) },
    [ANIMAL_CAT]     = { P(CAT_RUN1, 27), P(CAT_RUN2, 27), P(CAT_SIT, 18), P(CAT_SLEEP, 22) },
    [ANIMAL_PENGUIN] = { P(PENGUIN_WALK1, 18), P(PENGUIN_WALK2, 18), P(PENGUIN_SIT, 18),
                         P(PENGUIN_SLEEP, 18), P(PENGUIN_SLIDE, 29) },
    [ANIMAL_DINO]    = { P(DINO_RUN1, 28), P(DINO_RUN2, 28), P(DINO_RUN2, 28), P(DINO_RUN2, 28) },
};

int animal_width(int animal, int pose)  { return POSES[animal][pose].w; }
int animal_height(int animal, int pose) { return POSES[animal][pose].h; }

static int light(GfxColor c) { return (c >> 11) * 2 + (c >> 5 & 63) * 2 + (c & 31); }

void animal_draw(GfxFb *fb, int animal, int pose, int x, int y, int scale,
                 GfxColor ink, GfxColor bg)
{
    const Pose *p = &POSES[animal][pose];
    int dark_bg = light(ink) > light(bg);
    GfxColor shade = blend565(ink, bg, 1, 2);
    GfxColor coat = shade, wing = blend565(ink, bg, 1, 3), mainc = ink;
    if (animal == ANIMAL_PENGUIN && !dark_bg) {
        coat = ink; wing = blend565(ink, bg, 2, 3); mainc = blend565(ink, bg, 1, 8);
    }
    for (int r = 0; r < p->h; r++) {
        const char *s = p->rows[r];
        for (int c = 0; c < p->w; ) {
            int n = 1;
            while (c + n < p->w && s[c + n] == s[c]) n++;
            GfxColor col = bg;
            int on = 1;
            switch (s[c]) {
            case '#': col = mainc; break;
            case 'd': col = shade; break;
            case 'b': col = coat; break;
            case 'w': col = wing; break;
            case 'o': col = 0xFC80; break;
            case 'x': col = dark_bg ? bg : ink; break;
            case 'e': break;
            default:  on = 0; break;
            }
            if (on) GfxFillRect(fb, x + c * scale, y + r * scale, n * scale, scale, col);
            c += n;
        }
    }
}
