/* Stands in for another plugin (such as Cricket 07 Reborn) that hooked the
 * shared call sites before FieldingFixes. native_test redirects the private
 * executable copy's calls here, then checks that FieldingFixes chains through. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "foreign_hook.h"

static ForeignState state;

static void foreign_score_tick(void) { ++state.calls[FOREIGN_SCORE_TICK]; }

static void foreign_ground_response(void *ball, void *surface, float impact_time) {
    ++state.calls[FOREIGN_GROUND_RESPONSE];
    state.pointer[FOREIGN_GROUND_RESPONSE] = ball;
    state.value[FOREIGN_GROUND_RESPONSE] = impact_time;
    (void)surface;
}

static void __attribute__((thiscall)) foreign_player_draw(void *renderer, void *view, const BYTE *model,
        void *transform, float step, const void *pose, void *position, unsigned translucent,
        unsigned skip_geometry) {
    ++state.calls[FOREIGN_PLAYER_DRAW];
    state.pointer[FOREIGN_PLAYER_DRAW] = renderer;
    state.value[FOREIGN_PLAYER_DRAW] = step;
    (void)view; (void)model; (void)transform; (void)pose; (void)position;
    (void)translucent; (void)skip_geometry;
}

static int foreign_track(void *path, float first_radius, float second_radius, const float *impact) {
    ++state.calls[FOREIGN_TRACK];
    state.pointer[FOREIGN_TRACK] = path;
    state.value[FOREIGN_TRACK] = first_radius;
    state.second_radius = second_radius;
    (void)impact;
    return 2;
}

static int foreign_roll(float probability) {
    ++state.calls[FOREIGN_ROLL];
    state.value[FOREIGN_ROLL] = probability;
    return 1;
}

static int foreign_contact(const float *stump, const float *ball) {
    ++state.calls[FOREIGN_CONTACT];
    state.pointer[FOREIGN_CONTACT] = (void *)ball;
    (void)stump;
    return 0;
}

__declspec(dllexport) ForeignState *foreign_state(void) { return &state; }

__declspec(dllexport) void *foreign_hook(int which) {
    switch (which) {
    case FOREIGN_SCORE_TICK: return (void *)foreign_score_tick;
    case FOREIGN_GROUND_RESPONSE: return (void *)foreign_ground_response;
    case FOREIGN_PLAYER_DRAW: return (void *)foreign_player_draw;
    case FOREIGN_TRACK: return (void *)foreign_track;
    case FOREIGN_ROLL: return (void *)foreign_roll;
    case FOREIGN_CONTACT: return (void *)foreign_contact;
    default: return NULL;
    }
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)module; (void)reason; (void)reserved;
    return TRUE;
}
