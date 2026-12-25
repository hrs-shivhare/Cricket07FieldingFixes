#ifndef C07_FOREIGN_HOOK_H
#define C07_FOREIGN_HOOK_H

enum {
    FOREIGN_SCORE_TICK,
    FOREIGN_GROUND_RESPONSE,
    FOREIGN_PLAYER_DRAW,
    FOREIGN_TRACK,
    FOREIGN_ROLL,
    FOREIGN_CONTACT,
    FOREIGN_COUNT
};

typedef struct ForeignState {
    unsigned calls[FOREIGN_COUNT];
    void *pointer[FOREIGN_COUNT];
    float value[FOREIGN_COUNT];
    float second_radius;
} ForeignState;

typedef ForeignState *(*ForeignStateFn)(void);
typedef void *(*ForeignHookFn)(int which);

#endif
