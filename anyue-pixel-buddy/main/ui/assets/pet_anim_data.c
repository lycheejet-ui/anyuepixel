#include "pet_anim_data.h"

#include <stddef.h>

static const pet_anim_step_t s_anim_idle[] = { {0, 700}, {1, 700}, {0, 700}, {1, 700}, {0, 700}, {2, 90}, {3, 110}, {4, 90} };
static const pet_anim_step_t s_anim_blink[] = { {0, 1500}, {2, 90}, {3, 110}, {4, 90} };
static const pet_anim_step_t s_anim_walk[] = { {11, 150}, {12, 150}, {13, 150}, {14, 150} };
static const pet_anim_step_t s_anim_scan[] = { {15, 120}, {16, 120}, {17, 120}, {18, 120}, {19, 120}, {20, 120}, {21, 120}, {22, 120} };
static const pet_anim_step_t s_anim_happy[] = { {23, 300}, {24, 300}, {25, 300}, {26, 300} };
static const pet_anim_step_t s_anim_curious[] = { {27, 350}, {28, 350}, {29, 350}, {30, 350} };
static const pet_anim_step_t s_anim_surprised[] = { {31, 150}, {32, 200}, {33, 200}, {34, 600} };
static const pet_anim_step_t s_anim_sleepy[] = { {35, 500}, {36, 500}, {37, 500}, {38, 500} };
static const pet_anim_step_t s_anim_wake_up[] = { {39, 400}, {40, 250}, {41, 250}, {42, 500}, {43, 250}, {44, 600} };
static const pet_anim_step_t s_anim_low_battery[] = { {45, 400}, {46, 400}, {47, 400}, {48, 400} };
static const pet_anim_step_t s_anim_found[] = { {5, 600}, {6, 600} };
static const pet_anim_step_t s_anim_route[] = { {7, 600}, {8, 600} };
static const pet_anim_step_t s_anim_done[] = { {9, 600}, {10, 600} };

const pet_anim_def_t pet_anims[PET_ANIM_COUNT] = {
    [PET_ANIM_IDLE] = { "idle", s_anim_idle, 8, true },
    [PET_ANIM_BLINK] = { "blink", s_anim_blink, 4, false },
    [PET_ANIM_WALK] = { "walk", s_anim_walk, 4, true },
    [PET_ANIM_SCAN] = { "scan", s_anim_scan, 8, true },
    [PET_ANIM_HAPPY] = { "happy", s_anim_happy, 4, false },
    [PET_ANIM_CURIOUS] = { "curious", s_anim_curious, 4, true },
    [PET_ANIM_SURPRISED] = { "surprised", s_anim_surprised, 4, false },
    [PET_ANIM_SLEEPY] = { "sleepy", s_anim_sleepy, 4, true },
    [PET_ANIM_WAKE_UP] = { "wake-up", s_anim_wake_up, 6, false },
    [PET_ANIM_LOW_BATTERY] = { "low-battery", s_anim_low_battery, 4, true },
    [PET_ANIM_FOUND] = { "found", s_anim_found, 2, false },
    [PET_ANIM_ROUTE] = { "route", s_anim_route, 2, false },
    [PET_ANIM_DONE] = { "done", s_anim_done, 2, false },
};

int pet_anim_find(const char *name)
{
    if (name == NULL) {
        return -1;
    }
    for (int i = 0; i < PET_ANIM_COUNT; i++) {
        const char *a = pet_anims[i].name;
        const char *b = name;
        while (*a != '\0' && *a == *b) { a++; b++; }
        if (*a == '\0' && *b == '\0') {
            return i;
        }
    }
    return -1;
}
