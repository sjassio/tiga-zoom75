#ifndef ANIMAL_ART_H
#define ANIMAL_ART_H

#include "extras.h"

/* The drawings of animals.c, made by tools/gen_animals.py. See that script for
 * the row encoding. */
typedef struct {
    u16 first;      /* index in ANIMAL_FRAMES */
    u8  frames;     /* 0 = this animal has no such pose */
    u8  w, h;       /* box around all frames, its bottom is the ground */
    s8  left;       /* left side of the box from the animal's middle */
} AnimalPose;

extern const AnimalPose ANIMAL_POSES[ANIMAL_COUNT][POSE_COUNT];
extern const u32 ANIMAL_FRAMES[];       /* offset of each frame in ANIMAL_DATA */
extern const u8  ANIMAL_DATA[];
extern const u16 ANIMAL_PALETTE[ANIMAL_COUNT][24];

#endif
