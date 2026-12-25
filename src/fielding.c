#include "fielding.h"
#include <string.h>
#include <stdio.h>
#include <math.h>

_Static_assert(sizeof(void *) == 4, "Cricket07FieldingFixes requires 32-bit x86");

/* All VAs below belong to the supported 1.0 executable, image base 0x400000. */
#define RVA(va) ((uint32_t)((va) - 0x400000u))
#define VA_CONTACT_CALL       0x0055bb3cu
#define VA_EXCEPTIONAL_GATE   0x005aa0eau
#define VA_EXCEPTIONAL_ALLOW  0x005aa0fbu
#define VA_EXCEPTIONAL_REJECT 0x005a9e80u
#define VA_DIVE_REJECT_4B     0x005a9ca4u
#define VA_DIVE_REJECT_4C     0x005a9cadu
#define VA_DIVE_REJECT_4D     0x005a9cb6u
#define VA_DIVE_REJECT_4E     0x005a9cbfu
#define VA_ACTION_ELIGIBILITY_CALL 0x005b2d83u
#define VA_ACTION_REACH_CALL  0x005b32a5u
#define VA_CANDIDATE_APPEND_CALL 0x005b359du
#define VA_CANDIDATE_SCAN_CALL 0x005b371cu
#define VA_COLLISION_ACCURACY 0x005aa3f8u
#define VA_COLLISION_RESUME   0x005aa416u
#define VA_FIELDING_UPDATE    0x005b8a00u
#define VA_FIELDING_UPDATE_RESUME 0x005b8a0au
#define VA_FIELDING_STATE_FLAGS 0x009dc45cu
#define VA_INITIAL_SELECTOR   0x005b80e3u
#define VA_KEEPER_PLACEMENT   0x005b255du
#define VA_FIELDER_PLACEMENT  0x005a34f0u
#define VA_PLAYER_DRAW_CALL   0x004027afu
#define VA_PLAYER_DRAW        0x005870c0u
#define VA_PLAYER_ALPHA       0x0058741du
#define VA_PLAYER_ALPHA_RESUME 0x00587435u
#define VA_ACCURACY           0x005ad6b0u
#define VA_ARM_DIVISOR        0x005ae711u
#define VA_ARM_RESUME         0x005ae726u
#define VA_UNEVEN_GATE        0x005476f4u
#define VA_UNEVEN_GATE_RESUME 0x00547706u
#define VA_GROUND_RESPONSE_CALL 0x00547727u
#define VA_GROUND_RESPONSE    0x00546300u
#define VA_AGILITY_TABLE      0x007985f9u
#define VA_MULTIPLIER         0x00789378u
#define VA_PLAYER_FROM_STATE  0x00597d50u
#define VA_LBW_CALL            0x00552a7du
#define VA_LBW_FIRST_CONTACT   0x005d2f1du
#define VA_LBW_SECOND_CONTACT  0x005d306du
#define VA_LBW_BAD_LINE_ROLL   0x00552a98u
#define VA_LBW_CLEAR_ROLL      0x00552b06u
#define VA_OUTFIELD_40M_BYPASS 0x005a5f30u
#define VA_OUTFIELD_HIGH_CATCH 0x005a6023u
#define VA_SLIP_KEEPER_BYPASS  0x005c1fb9u
#define VA_KEEPER_CATCH_ATTACH 0x005bc15eu
#define VA_BYE_RESET_CALL      0x0059641bu
#define VA_BYE_RELEASE_CALL    0x00571ad2u
#define VA_BYE_POSSESSION_CALL 0x0054a473u
#define VA_BYE_GATE_TAIL       0x005cd492u
#define VA_BYE_PREPARE_CALL    0x005d0338u
#define VA_FIRST_RUN_CALL      0x005d0390u
#define VA_BYE_KEEPER_TAKE     0x005be196u
#define VA_BYE_KEEPER_READY    0x005be283u

typedef float *(__attribute__((thiscall)) *FF_Accuracy)(void *manager, float *target);
typedef void *(__attribute__((thiscall)) *FF_PlayerFromState)(void *state);
typedef void (__attribute__((thiscall)) *FF_Contact)(void *contact_system, uint32_t first, uint32_t second);
typedef void (__attribute__((cdecl)) *FF_GroundResponse)(void *ball, void *surface, float impact_time);
typedef int (__attribute__((thiscall)) *FF_ActionEligibility)(void *manager, unsigned action, float angle);
typedef float (__attribute__((thiscall)) *FF_ActionReach)(void *manager, unsigned action);
typedef void (__attribute__((thiscall)) *FF_CandidateAppend)(void *list, const int *candidate);
typedef void (__attribute__((thiscall)) *FF_CandidateScan)(void *manager, void *list);
typedef void (__attribute__((thiscall)) *FF_FieldingActorUpdate)(void *actor, float step);
typedef void (__attribute__((thiscall)) *FF_FielderPlacement)(void *actor, float *position);
typedef BYTE *(__attribute__((cdecl)) *FF_NativeSingleton)(void);
typedef const char *(__attribute__((thiscall)) *FF_CameraName)(void *);
typedef const BYTE *(__attribute__((thiscall)) *FF_CatchRow)(const void *);
typedef int (__attribute__((thiscall)) *FF_RangeRoll)(void *,int,int);
typedef void (__attribute__((thiscall)) *FF_PlayerDraw)(void *,void *,const BYTE *,void *,
                                        float,const void *,void *,unsigned,unsigned);

typedef struct FF_Patch {
    BYTE *at;
    BYTE expected[64];
    BYTE replacement[64];
    size_t size;
    DWORD protection;
    /* Chainable E8 call sites only: the hook calls *through instead of the
     * native target. If another plugin's module already owns the call, the
     * installer stores that target here and hooks over it. */
    void **through;
    void *chained;
    HMODULE chained_owner;
} FF_Patch;

static BYTE *ff_image;
static FF_Config ff_config;
static FF_Log ff_log;
static volatile LONG ff_status;
static volatile LONG ff_contact_count;
static volatile LONG ff_deadline;
static volatile LONG ff_rng_state;
static volatile LONG ff_uneven_count;
static void *volatile ff_uneven_ball;
static float ff_uneven_fraction;
static FF_Accuracy ff_accuracy_original;
static void *ff_accuracy_trampoline;
static FF_Contact ff_contact_original;
static void *ff_ground_response_through;
static FF_ActionEligibility ff_action_eligibility_original;
static FF_ActionReach ff_action_reach_original;
static FF_CandidateAppend ff_candidate_append_original;
static FF_CandidateScan ff_candidate_scan_original;
static void *ff_active_scan_manager;
static volatile LONG ff_scan_depth;
static volatile LONG ff_ordinary_candidate_found;
static volatile LONG ff_dive_roll_evaluated;
static volatile LONG ff_dive_roll_passed;
static volatile LONG ff_first_ground_dive_candidate;
static volatile LONG ff_first_spectacular_weight;
typedef struct FF_ByeDelivery {
    BYTE *controller;
    const BYTE *ball;
    const BYTE *striker;
    float striker_z;
    int end;
    BOOL passed;
    BOOL fielded;
    BOOL committed;
    BOOL ready;
    BOOL resolved;
    BOOL declined;
    float ready_at;
    float resolved_at;
    BYTE *keeper;
    BYTE *thrower;
    const BYTE *throw_wicket;
    float throw_aim_offset;
    float throw_deadline;
    BYTE *break_keeper;
    float break_deadline;
    BOOL runout_called;
    unsigned logged_wickets;
    BOOL score_logged;
} FF_ByeDelivery;

typedef struct FF_ByeWicketTrace {
    int checked_end;
    int striker_grounded;
    int non_striker_grounded;
    int verdict_event;
    unsigned check_calls;
    BYTE armed;
    BYTE already_checked;
} FF_ByeWicketTrace;

static FF_ByeDelivery ff_bye;
static FF_ByeWicketTrace *ff_bye_wicket_trace;
static const BYTE *ff_bye_aim_wicket;
void *ff_selector_native = (void *)(uintptr_t)0x005b46d0u;
void *ff_fielding_update_resume;
void *ff_fielding_state_flags;
void *ff_exception_allow;
void *ff_exception_reject;
void *ff_collision_accuracy_resume;
void *ff_arm_strength_resume;
void *ff_uneven_gate_resume;
void *ff_player_alpha_resume;
void *ff_keeper_attach_resume;
void *ff_keeper_attach_miss;
void *ff_keeper_attach_world;
void *ff_bye_gate_allow;
void *ff_bye_gate_reject;
void *ff_bye_estimate;
void *ff_bye_first_start;
void *ff_bye_backend;
void *ff_bye_keeper_take_resume;
void *ff_bye_keeper_wait;
void *ff_bye_keeper_busy;
void *ff_bye_keeper_ready_resume;
void *ff_bye_keeper_started;
void *ff_bye_keeper_finish_resume;
void *ff_bye_keeper_timeout;
void *ff_bye_keeper_tick_done;
void *ff_bye_miss_end;
void *ff_bye_miss_resume;
void *ff_bye_keeper_idle;
void *ff_bye_score_runout;
void *ff_bye_score_runs;
const int ff_accuracy_offset_base = 150;
float ff_two_hundred = 200.0f;
static DWORD ff_lbw_tls = TLS_OUT_OF_INDEXES;
/* "Through" targets of the call sites another plugin (Cricket 07 Reborn) may
 * hook as well. Each starts at the native target (NULL for the two LBW rolls,
 * which FieldingFixes replaces outright) and becomes the other plugin's hook
 * when the installer chains over it. */
static void *ff_lbw_track_through;
static void *ff_lbw_first_contact_through;
static void *ff_lbw_second_contact_through;
static void *ff_lbw_bad_line_roll_through;
static void *ff_lbw_clear_roll_through;
static void *ff_bye_score_tick_through;
static void *ff_player_draw_through;
volatile unsigned ff_arm_strength_divisor = 5;

static void say(const char *line) { if (ff_log) ff_log(line); }
static BYTE decoded(unsigned raw);

static unsigned throw_accuracy(const BYTE *record) {
    return decoded((*(const uint32_t *)(record+0x7c)>>18)&0x3fu);
}

typedef void (__attribute__((thiscall)) *FF_NativeAction)(void *);
typedef int (__attribute__((thiscall)) *FF_ReleaseBall)(void *);
typedef float *(__attribute__((thiscall)) *FF_ActorPosition)(const void *, float *);
typedef BYTE *(__attribute__((thiscall)) *FF_WicketEnd)(void *);
typedef void (__attribute__((cdecl)) *FF_PublishEvent)(void *);
typedef void (__attribute__((thiscall)) *FF_FielderAction)(void *,void *);
typedef int (__attribute__((thiscall)) *FF_FieldingActionType)(void *,int);
typedef BYTE (__attribute__((thiscall)) *FF_BatterGrounded)(const void *,int);
typedef BYTE (__attribute__((thiscall)) *FF_StumperPredicate)(const void *);
typedef void (__attribute__((thiscall)) *FF_WicketImpact)(void *,int,const void *,const void *,const void *);
typedef int (__attribute__((cdecl)) *FF_ThrowSolve)(const float *,const float *,float,float *);
typedef void (__attribute__((thiscall)) *FF_ThrowFallback)(void *,const float *,const float *,float);
typedef void (__attribute__((thiscall)) *AnimationPlay)(void *,void *,float,float,int,float,int,int,int,int);

static BYTE *bye_ball_controller(void) {
    BYTE *world=((FF_NativeSingleton)(ff_image+RVA(0x00403ce0u)))();
    return world?*(BYTE **)(world+0x28f4):NULL;
}

static BYTE *bye_match(void) {
    return ((FF_NativeSingleton)(ff_image+RVA(0x004ec220u)))();
}

static const char *bye_delivery_type(const BYTE *match) {
    return (match[0x21218]&1)?"no-ball":(match[0x21218]&2)?"wide":"legal or uncalled";
}

static void __attribute__((thiscall)) bye_reset(void *manager) {
    ff_bye=(FF_ByeDelivery){0};
    ((FF_NativeAction)(ff_image+RVA(0x005a7980u)))(manager);
}

static int __attribute__((thiscall)) bye_release(void *bowler) {
    const int result=((FF_ReleaseBall)(ff_image+RVA(0x0056cee0u)))(bowler);
    BYTE *controller=bye_ball_controller();
    const BYTE *backend=((FF_NativeSingleton)(ff_image+RVA(0x0040bad0u)))();
    const BYTE *team=((FF_NativeSingleton)(ff_image+RVA(0x0055e290u)))();
    float position[3];
    ff_bye=(FF_ByeDelivery){0};
    if (!controller || !backend || !team) return result;
    const int end=(int8_t)backend[0x1c2];
    const BYTE *ball=*(const BYTE **)(controller+0xdc);
    const BYTE *striker=*(const BYTE *const *)(team+0xb8);
    if ((end!=1 && end!=-1) || !ball || !striker || *(const void **)(controller+0xe4)) return result;
    ((FF_ActorPosition)(ff_image+RVA(0x0042c500u)))(striker,position);
    if (!isfinite(position[2]) || !(end*(*(const float *)(ball+0x2c8)-position[2])<0.0f))
        return result;
    ff_bye=(FF_ByeDelivery){.controller=controller,.ball=ball,.striker=striker,
                            .striker_z=position[2],.end=end};
    return result;
}

static void bye_mark_resolved(void);

/* This central event is emitted after possession has been assigned to any
 * fielder. Latch it even when the fielder releases the ball before another Run poll. */
static void __attribute__((cdecl)) bye_possession(void *event) {
    if (ff_bye.controller && bye_ball_controller()==ff_bye.controller &&
        *(const void **)(ff_bye.controller+0xe4)) {
        ff_bye.fielded=TRUE;
        const BYTE *keeper=((FF_NativeSingleton)(ff_image+RVA(0x005bd5c0u)))();
        if (keeper && *(const void *const *)(keeper+4)==*(const void **)(ff_bye.controller+0xe4))
            bye_mark_resolved();
    }
    ((FF_PublishEvent)(ff_image+RVA(0x0059eb10u)))(event);
}

static BOOL bye_same_delivery(void) {
    return ff_bye.controller && bye_ball_controller()==ff_bye.controller &&
           *(const BYTE **)(ff_bye.controller+0xdc)==ff_bye.ball;
}

static float bye_now(void) { return *(const float *)(ff_image+RVA(0x009cfc7cu)); }

static void bye_mark_resolved(void) {
    ff_bye.passed=TRUE;
    if (!ff_bye.resolved) {
        ff_bye.resolved=TRUE;
        ff_bye.resolved_at=bye_now();
    }
}

static void bye_update(void) {
    if (!bye_same_delivery()) return;
    if (!ff_bye.ready && *(const int *)(ff_bye.striker+0x2bc)==0x0f) {
        ff_bye.ready=TRUE;
        ff_bye.ready_at=bye_now();
    }
    const BYTE *keeper=((FF_NativeSingleton)(ff_image+RVA(0x005bd5c0u)))();
    if (keeper && keeper[0x168]) bye_mark_resolved();
}

static BOOL bye_grace(void) {
    if (ff_config.bye_window_ms<=0.0f || ff_config.bye_hard_limit_ms<=0.0f) return FALSE;
    const float now=bye_now();
    const float hard=ff_bye.resolved_at+ff_config.bye_hard_limit_ms/1000.0f;
    const float start=fmaxf(ff_bye.resolved_at,ff_bye.ready_at);
    return now<hard && (!ff_bye.ready || now<start+ff_config.bye_window_ms/1000.0f);
}

static BOOL bye_window(const BYTE *runner) {
    if (!bye_same_delivery() || ff_bye.declined || (runner[0x3c]&8)) return FALSE;
    const BYTE *match=bye_match();
    if (!match || (match[0x21218]&0x0c) || match[0x2121c]) return FALSE;
    bye_update();
    if (!ff_bye.ready || (ff_bye.resolved && !bye_grace())) return FALSE;
    if (ff_bye.fielded && (!ff_bye.keeper || *(const void **)(ff_bye.controller+0xe4)!=
                           *(void **)(ff_bye.keeper+4))) return FALSE;
    if (!ff_bye.passed) {
        const float z=*(const float *)(ff_bye.ball+0x2c8);
        ff_bye.passed=ff_bye.end*(z-ff_bye.striker_z)>=0.0f;
        if (ff_bye.passed) {
            char line[160];
            snprintf(line,sizeof(line),"Early byes: delivery passed striker (%s, Z=%.2f).",
                     bye_delivery_type(match),z);
            say(line);
        }
    }
    return ff_bye.passed;
}

/* Called only after every stock gate condition and the stock keeper-miss test.
 * Allow this fourth opening condition from human input and start sites only. */
int FF_AllowEarlyBye(const BYTE *runner, const BYTE *return_address, int keeper_missed) {
    const uintptr_t site=(uintptr_t)return_address-(uintptr_t)ff_image;
    if (site!=RVA(0x005cfe83u) && site!=RVA(0x005cfe8eu) &&
        site!=RVA(0x005d024fu) && site!=RVA(0x005d036cu)) return keeper_missed;
    if (keeper_missed && (!bye_same_delivery() || ff_bye.committed || (runner[0x3c]&8)))
        return 1;
    return bye_window(runner);
}

int FF_StartQueuedBye(const BYTE *runner) {
    return *(const int *)(runner+0x48)==1 && bye_window(runner);
}

static BOOL bye_keeper_has_ball(const BYTE *keeper) {
    return bye_same_delivery() && *(const void **)(ff_bye.controller+0xe4)==
                                   *(const void *const *)(keeper+4) &&
           *(const void *const *)(keeper+4)!=NULL;
}

typedef int (__attribute__((thiscall)) *FF_BattersSafe)(const void *);
static const BYTE *bye_bat_team(void) {
    return ((FF_NativeSingleton)(ff_image+RVA(0x0055e290u)))();
}

static BYTE *bye_world(void) {
    return ((FF_NativeSingleton)(ff_image+RVA(0x00403ce0u)))();
}

static BYTE *bye_near_wicket(void) {
    BYTE *world=bye_world();
    return world?((FF_WicketEnd)(ff_image+RVA(0x00403360u)))(world):NULL;
}

static BOOL bye_wicket_broken(void) {
    const BYTE *world=bye_world();
    return world && (*(const int *)(world+0x2a6c) || *(const int *)(world+0x2dbc));
}

static void bye_publish_runout(void *event) {
    if (ff_bye_wicket_trace) ff_bye_wicket_trace->verdict_event=0x78;
    if (ff_bye.committed && bye_same_delivery() && bye_wicket_broken()) {
        ff_bye.runout_called=TRUE;
        say("Early byes: native run-out check found a batter short of the crease.");
    }
    ((FF_PublishEvent)(ff_image+RVA(0x0059eb10u)))(event);
}

static void bye_publish_safe(void *event) {
    if (ff_bye_wicket_trace) ff_bye_wicket_trace->verdict_event=0x55;
    ((FF_PublishEvent)(ff_image+RVA(0x0059eb10u)))(event);
}

static void bye_check_runout(void) {
    FF_ByeWicketTrace *trace=ff_bye_wicket_trace;
    if (trace && trace->check_calls++==0) {
        trace->armed=ff_image[RVA(0x009e1700u)];
        trace->already_checked=ff_image[RVA(0x009e1701u)];
    }
    ((void (*)(void))(ff_image+RVA(0x005cf740u)))();
}

static int bye_grounded(const void *batter,int end) {
    if (!batter) return -1;
    return ((FF_BatterGrounded)(ff_image+RVA(0x0055dd00u)))(batter,end)!=0;
}

static BYTE __attribute__((thiscall)) bye_grounded_striker(const void *batter,int end) {
    const int grounded=bye_grounded(batter,end);
    if (ff_bye_wicket_trace) {
        ff_bye_wicket_trace->checked_end=end;
        ff_bye_wicket_trace->striker_grounded=grounded;
    }
    return grounded==1;
}

static BYTE __attribute__((thiscall)) bye_grounded_non_striker(const void *batter,int end) {
    const int grounded=bye_grounded(batter,end);
    if (ff_bye_wicket_trace) ff_bye_wicket_trace->non_striker_grounded=grounded;
    return grounded==1;
}

static const char *bye_grounding_label(int grounded) {
    if (grounded<0) return "unavailable";
    return grounded?"in":"short";
}

/* This runs around the stock wicket impact, before the live runners can
 * advance. The evaluator's two original grounding calls are logged separately
 * from the physical-end sample, which also covers a skipped evaluator. */
static void __attribute__((thiscall)) bye_wicket_impact(BYTE *wicket,int stump,const void *first,
                                                       const void *second,const void *third) {
    const FF_WicketImpact impact=(FF_WicketImpact)(ff_image+RVA(0x005d55b0u));
    if (!ff_bye.committed || ff_bye_wicket_trace || !bye_same_delivery()) {
        impact(wicket,stump,first,second,third);
        return;
    }
    const BYTE *world=bye_world();
    const int end=wicket==world+0x29e0?1:wicket==world+0x2d30?2:0;
    const unsigned end_mask=end?1u<<(end-1):0;
    if (!end_mask || (ff_bye.logged_wickets&end_mask) || *(const int *)(wicket+0x8c)) {
        impact(wicket,stump,first,second,third);
        return;
    }

    const BYTE *team=bye_bat_team();
    const int striker=team?bye_grounded(*(const void *const *)(team+0xb8),end):-1;
    const int non_striker=team?bye_grounded(*(const void *const *)(team+0xbc),end):-1;
    const BYTE *match=bye_match();
    const BYTE *state=((FF_NativeSingleton)(ff_image+RVA(0x00595360u)))();
    const int phase=state?*(const int *)(state+0xc):-1;
    const BOOL striker_end=wicket==bye_near_wicket();
    FF_ByeWicketTrace trace={
        .striker_grounded=-1,.non_striker_grounded=-1,
        .armed=ff_image[RVA(0x009e1700u)],.already_checked=ff_image[RVA(0x009e1701u)]
    };
    ff_bye_wicket_trace=&trace;
    impact(wicket,stump,first,second,third);
    ff_bye_wicket_trace=NULL;
    if (!*(const int *)(wicket+0x8c)) return;

    ff_bye.logged_wickets|=end_mask;
    const char *verdict="no decision event";
    if (trace.verdict_event==0x78) verdict="out";
    else if (trace.verdict_event==0x55) verdict="not out";
    else if (!trace.check_calls) verdict="skipped: evaluator not called";
    else if (!trace.armed) verdict="skipped: not armed";
    else if (trace.already_checked) verdict="skipped: already checked";
    else if (!trace.checked_end) verdict="skipped: no eligible wicket";
    char line[400];
    snprintf(line,sizeof(line),
             "Early byes wicket: struck=%s (end %d, Z=%.3f m), %s, phase=%d; "
             "grounding at struck end: striker=%s non-striker=%s; "
             "native verdict=%s (event=0x%02X, checks=%u, armed=%u, already-checked=%u); "
             "native checked end=%d striker=%s non-striker=%s; wicket flags=%d/%d/%d.",
             striker_end?"striker's end":"bowler's end",end,*(const float *)(wicket+0xc),
             match?bye_delivery_type(match):"unknown delivery",phase,
             bye_grounding_label(striker),bye_grounding_label(non_striker),
             verdict,(unsigned)trace.verdict_event,trace.check_calls,(unsigned)trace.armed,
             (unsigned)trace.already_checked,trace.checked_end,bye_grounding_label(trace.striker_grounded),
             bye_grounding_label(trace.non_striker_grounded),*(const int *)(wicket+0x8c),
             *(const int *)(wicket+0x90),*(const int *)(wicket+0x94));
    say(line);
}

static void bye_mark_wicket_eligible(void) {
    /* Stock collection sets this bit before a wicket impact can be a run-out. */
    ((void (*)(void))(ff_image+RVA(0x00595580u)))();
    ff_image[RVA(0x009e1700u)]=1;
}

static void bye_schedule_keeper_timeout(void) {
    if (*(const float *)(ff_image+RVA(0x007f1834u))<=0.0f)
        ((void (*)(float))(ff_image+RVA(0x0054f790u)))(3.0f);
}

static float *__attribute__((thiscall)) bye_throw_target(void *manager,float *target) {
    if (!ff_bye_aim_wicket) return ((FF_Accuracy)(ff_image+RVA(VA_ACCURACY)))(manager,target);
    const float *stump=(const float *)(ff_bye_aim_wicket+4);
    target[0]=stump[0]+ff_bye.throw_aim_offset;
    target[1]=stump[1]+0.45f;
    target[2]=stump[2]+ff_bye.throw_aim_offset;
    return target;
}

static void __attribute__((thiscall)) bye_throw_fallback(BYTE *manager,const float *target,
                                                        const float *origin,float speed) {
    if (ff_bye_aim_wicket) {
        const float dx=target[0]-origin[0], dy=target[1]-origin[1], dz=target[2]-origin[2];
        const float minimum=sqrtf(9.8f*(dy+sqrtf(dx*dx+dy*dy+dz*dz)));
        if (isfinite(minimum)) {
            const FF_ThrowSolve solve=(FF_ThrowSolve)(ff_image+RVA(0x00542060u));
            if (!solve(target,origin,fmaxf(speed,minimum+0.5f),(float *)(manager+0xdc))) return;
        }
        say("Early byes: stump-target solve failed. Using the native throw fallback.");
    }
    ((FF_ThrowFallback)(ff_image+RVA(0x005aa3a0u)))(manager,target,origin,speed);
}

static BOOL bye_begin_keeper_throw(BYTE *actor,const BYTE *wicket) {
    BYTE *manager=((FF_NativeSingleton)(ff_image+RVA(0x005a4ac0u)))();
    if (!manager || actor!=*(BYTE **)(manager+0x74) || *(int *)(actor+0x280)!=0xa ||
        !*(void **)(manager+0x198) || (manager[0x14a]&0x0a)) return FALSE;
    const BYTE *record=((FF_WicketEnd)(ff_image+RVA(0x00597d50u)))(actor);
    if (!record) return FALSE;
    const BYTE *table=manager+((record[0x85]&2)?0xafc:0x458);
    const FF_FieldingActionType action_type=(FF_FieldingActionType)(ff_image+RVA(0x005a0fa0u));
    int action=0x0f;
    /* A loaded ordinary collection row selects the stock stand-and-throw
     * planner. The keeper's collection itself has already finished. */
    while (action<=0x27 && (!*(const void *const *)(table+0x14*action) ||
                           action_type(manager+0x1b0,action)!=1)) ++action;
    if (action>0x27) return FALSE;

    ((FF_FielderAction)(ff_image+RVA(0x005aebb0u)))(manager,actor);
    *(int *)(manager+0xb0)=action;
    *(int *)(manager+0x150)=0xa; /* Striker's end, including the native receiver lookup. */
    ((FF_NativeAction)(ff_image+RVA(0x005a6cb0u)))(manager);
    manager[0x148]|=8; /* Request a separate ThrowTask after the existing collection. */
    const BYTE old_runout=ff_image[RVA(0x009e1700u)];
    const float random01=*(const float *)(actor+0x2d0);
    const float throw_roll=(random01>=0.0f && random01<=1.0f)?random01:0.5f;
    ff_bye.throw_aim_offset=4.0f*FF_CorrectAccuracyOffset(throw_roll,throw_accuracy(record));
    ff_bye_aim_wicket=wicket;
    ((FF_FielderAction)(ff_image+RVA(0x005af0c0u)))(manager,actor);
    ff_bye_aim_wicket=NULL;
    manager[0x148]&=(BYTE)~8u;
    const BYTE *task=*(const BYTE **)(actor+0x2a8);
    if (!task || *(const void *const *)task!=ff_image+RVA(0x007a55d0u)) {
        ff_image[RVA(0x009e1700u)]=old_runout;
        return FALSE;
    }

    *(int *)(manager+0x6c)=9; /* Native throw tick, including the release marker. */
    *(float *)(manager+0x178)=*(const float *)(manager+0x15c);
    ff_bye.thrower=actor;
    ff_bye.throw_wicket=wicket;
    ff_bye.throw_deadline=bye_now()+4.0f;
    bye_mark_wicket_eligible();
    bye_schedule_keeper_timeout();
    return TRUE;
}

static void __attribute__((thiscall)) bye_native_throw_tick(BYTE *manager,BYTE *actor) {
    const BOOL held=ff_bye.thrower && actor==ff_bye.thrower && bye_same_delivery() &&
                    *(const void **)(ff_bye.controller+0xe4)==actor;
    if (held) ff_bye_aim_wicket=ff_bye.throw_wicket;
    ((FF_FielderAction)(ff_image+RVA(0x005af450u)))(manager,actor);
    if (!held) return;
    ff_bye_aim_wicket=NULL;
    if (!*(const void **)(ff_bye.controller+0xe4) && *(const int *)(manager+0x6c)==10)
        say("Early byes: native fielder throw released the ball from the keeper.");
}

static void __attribute__((thiscall)) bye_keeper_break_wicket(BYTE *wicket) {
    BYTE *keeper=ff_bye.break_keeper;
    const BYTE *match=keeper?bye_match():NULL;
    if (match && !match[0x2121c] && bye_keeper_has_ball(keeper) &&
        wicket==bye_near_wicket() && !*(const int *)(wicket+0x8c)) {
        bye_mark_wicket_eligible();
        say("Early byes: armed native run-out at the keeper's held-ball bail-break marker.");
    }
    ((FF_NativeAction)(ff_image+RVA(0x005d5c00u)))(wicket);
}

int FF_FinishKeeperByeBreak(BYTE *keeper) {
    if (ff_bye.break_keeper!=keeper || !bye_same_delivery()) return 0;
    ff_bye.break_keeper=NULL;
    ff_image[RVA(0x009e1700u)]=0;
    return 1;
}

static BOOL bye_batters_safe(void) {
    const BYTE *team=bye_bat_team();
    return team && ((FF_BattersSafe)(ff_image+RVA(0x0055e220u)))(team);
}

int FF_QueueKeeperByeRunout(BYTE *keeper) {
    if (!bye_keeper_has_ball(keeper)) return 0;
    const BYTE *match=bye_match();
    const BYTE *wicket=bye_near_wicket();
    if (!match || (match[0x21218]&0x0c) || match[0x2121c] ||
        !wicket || *(const int *)(wicket+0x8c)) return 0;
    ff_bye.fielded=TRUE;
    bye_mark_resolved();
    if (!ff_bye.committed && !bye_batters_safe()) {
        ff_bye.declined=TRUE;
        return 0;
    }
    ff_bye.keeper=keeper;
    return 1;
}

/* A clean take stays in the stock collection wait until a run starts. */
int FF_StartKeeperByeRunout(BYTE *keeper,int busy) {
    if (ff_bye.keeper!=keeper) return 0;
    const BYTE *match=bye_match();
    if (!bye_keeper_has_ball(keeper) || !match || match[0x2121c]) {
        ff_bye.keeper=NULL;
        return 2;
    }
    if (busy) return 0;
    bye_update();
    if (!ff_bye.committed && bye_grace()) return 3;
    ff_bye.keeper=NULL;
    if (!ff_bye.committed) return 0;
    const BYTE *wicket=bye_near_wicket();
    if (!wicket || *(const int *)(wicket+0x8c)) return 2;

    const FF_StumperPredicate in_reach=(FF_StumperPredicate)(ff_image+RVA(0x005c37a0u));
    if (in_reach(keeper)) {
        const FF_StumperPredicate start_break=(FF_StumperPredicate)(ff_image+RVA(0x005c56b0u));
        if (!start_break(keeper)) {
            say("Early byes: native held-ball run-out setup declined.");
            return 2;
        }
        keeper[0x169]=0;
        keeper[0x160]=0;
        ff_bye.break_keeper=keeper;
        ff_bye.break_deadline=bye_now()+4.0f;
        bye_schedule_keeper_timeout();
        say("Early byes: keeper started the native held-ball bail break.");
        return 1;
    }

    BYTE *actor=*(BYTE **)(keeper+4);
    if (!bye_begin_keeper_throw(actor,wicket)) {
        say("Early byes: keeper throw setup unavailable. Using the native delivery timeout.");
        return 2;
    }
    keeper[0x160]=0;
    char line[188];
    snprintf(line,sizeof(line),"Early byes: keeper handed off to the native fielder throw at the striker's stumps (%s, wicket Z=%.3f m, aim offset X/Z=%+.3f m).",
             bye_delivery_type(match),*(const float *)(wicket+0xc),ff_bye.throw_aim_offset);
    say(line);
    return 4;
}

int FF_RunoutNeedsWicket(void) {
    return ff_bye.committed && bye_same_delivery() && !bye_wicket_broken();
}

static BOOL bye_runner_active(const BYTE *runner) {
    const int phase=*(const int *)(runner+0x1c);
    const int movement=*(const int *)(runner+0x20);
    return phase==2 || phase==3 || (movement>=2 && movement<=5);
}

static BOOL bye_scoring_must_wait(void) {
    if (!bye_same_delivery()) return FALSE;
    const BYTE *match=bye_match();
    if (!match || match[0x2121c] || match[0x21219]) return FALSE;
    if (!ff_bye.committed) return FALSE;
    if (ff_bye.runout_called) return FALSE;
    const BYTE *manager=((FF_NativeSingleton)(ff_image+RVA(0x005a4ac0u)))();
    if (manager && (manager[0x14c] || manager[0x14d])) return FALSE;
    const BYTE *runs=manager?*(const BYTE *const *)(manager+0x198):NULL;
    const int state=manager?*(const int *)(manager+0x6c):0;
    return (ff_bye.thrower && (state==9 || state==10) && bye_now()<ff_bye.throw_deadline) ||
           (ff_bye.break_keeper && bye_now()<ff_bye.break_deadline) ||
           (runs && (bye_runner_active(runs+4) || bye_runner_active(runs+0x50)));
}

static void bye_scoring_tick(void) {
    bye_update();
    if (bye_scoring_must_wait()) return;
    ((void (*)(void))ff_bye_score_tick_through)();
    if (!ff_bye.logged_wickets || ff_bye.score_logged || !bye_same_delivery()) return;
    const BYTE *state=((FF_NativeSingleton)(ff_image+RVA(0x00595360u)))();
    const BYTE *match=bye_match();
    if (!state || !match || *(const int *)(state+0xc)!=16) return;
    ff_bye.score_logged=TRUE;
    char line[144];
    snprintf(line,sizeof(line),"Early byes scoring: dismissal=%u%s, recorded runs=%u (%s).",
             (unsigned)match[0x2121c],match[0x2121c]==5?" (run-out)":"",
             (unsigned)*(const uint16_t *)(match+0x21216),bye_delivery_type(match));
    say(line);
}

int FF_DeferKeeperMissEnd(void) {
    if (!bye_same_delivery()) return 0;
    const BYTE *match=bye_match();
    if (!match || match[0x2121c] || match[0x21219]) return 0;
    bye_update();
    return ff_bye.committed?bye_scoring_must_wait():(ff_bye.resolved && bye_grace());
}

#define FF_SAVE_NATIVE "pushfl\n\tpushal\n\tmovl %esp,%ebx\n\t" \
    "subl $528,%esp\n\tandl $-16,%esp\n\tmovl %esp,%edi\n\tfxsave (%edi)\n\tfninit\n\tcld\n\t"
#define FF_RESTORE_NATIVE "fxrstor (%edi)\n\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\t"

__attribute__((naked)) static void bye_gate_bridge(void) {
    __asm__ volatile(
        FF_SAVE_NATIVE
        "xorl %ecx,%ecx\n\tcmpb $0,0x168(%eax)\n\tsetne %cl\n\t"
        "subl $4,%esp\n\tpushl %ecx\n\tpushl 48(%ebx)\n\tpushl %ebp\n\tcall _FF_AllowEarlyBye\n\t"
        "testl %eax,%eax\n\tjnz 2f\n\t"
        FF_RESTORE_NATIVE "jmp *_ff_bye_gate_reject\n\t"
        "2: " FF_RESTORE_NATIVE
        "1: jmp *_ff_bye_gate_allow\n\t");
}

__attribute__((naked)) static void bye_prepare_bridge(void) {
    __asm__ volatile(
        "call *_ff_bye_estimate\n\t"
        FF_SAVE_NATIVE
        "subl $12,%esp\n\tpushl %ebp\n\tcall _FF_StartQueuedBye\n\t"
        "testl %eax,%eax\n\tjnz 1f\n\t"
        FF_RESTORE_NATIVE "ret\n\t"
        "1: " FF_RESTORE_NATIVE "addl $4,%esp\n\tjmp *_ff_bye_first_start\n\t");
}

__attribute__((naked)) static void bye_keeper_take_bridge(void) {
    __asm__ volatile(
        "addl $4,%esp\n\t"
        FF_SAVE_NATIVE
        "subl $12,%esp\n\tpushl %esi\n\tcall _FF_QueueKeeperByeRunout\n\t"
        "testl %eax,%eax\n\tjnz 1f\n\t"
        FF_RESTORE_NATIVE "call *_ff_bye_backend\n\tjmp *_ff_bye_keeper_take_resume\n\t"
        "1: " FF_RESTORE_NATIVE "jmp *_ff_bye_keeper_wait\n\t");
}

__attribute__((naked)) static void bye_keeper_ready_bridge(void) {
    __asm__ volatile(
        "movl 4(%esi),%ecx\n\tcall *_ff_bye_keeper_busy\n\t"
        FF_SAVE_NATIVE
        "movzbl %al,%eax\n\tsubl $8,%esp\n\tpushl %eax\n\tpushl %esi\n\tcall _FF_StartKeeperByeRunout\n\t"
        "cmpl $1,%eax\n\tje 1f\n\t"
        "cmpl $2,%eax\n\tje 2f\n\t"
        "cmpl $3,%eax\n\tje 3f\n\tcmpl $4,%eax\n\tje 4f\n\t"
        FF_RESTORE_NATIVE "jmp *_ff_bye_keeper_ready_resume\n\t"
        "1: " FF_RESTORE_NATIVE "jmp *_ff_bye_keeper_started\n\t"
        "2: " FF_RESTORE_NATIVE "jmp *_ff_bye_keeper_timeout\n\t"
        "3: " FF_RESTORE_NATIVE "jmp *_ff_bye_keeper_tick_done\n\t"
        "4: " FF_RESTORE_NATIVE "jmp *_ff_bye_keeper_idle\n\t");
}

__attribute__((naked)) static void bye_keeper_finish_bridge(void) {
    __asm__ volatile(
        FF_SAVE_NATIVE
        "subl $12,%esp\n\tpushl %esi\n\tcall _FF_FinishKeeperByeBreak\n\t"
        "testl %eax,%eax\n\tjnz 1f\n\t"
        FF_RESTORE_NATIVE "movb %al,0x009e1700\n\tjmp *_ff_bye_keeper_finish_resume\n\t"
        "1: " FF_RESTORE_NATIVE "jmp *_ff_bye_keeper_idle\n\t");
}

#define FF_SCORE_RETURN "popl %ebx\n\tpopl %edi\n\tpopl %esi\n\tpopl %ebp\n\taddl $4,%esp\n\t"
__attribute__((naked)) static void bye_score_bridge(void) {
    __asm__ volatile(
        FF_SAVE_NATIVE
        "call _FF_RunoutNeedsWicket\n\ttestl %eax,%eax\n\tjnz 1f\n\t"
        FF_RESTORE_NATIVE FF_SCORE_RETURN "jmp *_ff_bye_score_runout\n\t"
        "1: " FF_RESTORE_NATIVE FF_SCORE_RETURN "jmp *_ff_bye_score_runs\n\t");
}

__attribute__((naked)) static void bye_miss_end_bridge(void) {
    __asm__ volatile(
        FF_SAVE_NATIVE
        "call _FF_DeferKeeperMissEnd\n\ttestl %eax,%eax\n\tjnz 1f\n\t"
        FF_RESTORE_NATIVE "call *_ff_bye_miss_end\n\tmovb $0,0x160(%esi)\n\t"
        "jmp *_ff_bye_miss_resume\n\t"
        "1: " FF_RESTORE_NATIVE "jmp *_ff_bye_miss_resume\n\t");
}

static BOOL readable(const void *p, size_t size) {
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t at = (uintptr_t)p;
    if (!p || !size || size > UINTPTR_MAX - at) return FALSE;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return FALSE;
    return at + size <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
}

static void __attribute__((thiscall)) keeper_placement(void *actor, float *position) {
    static const float stock_depths[] = {11.0f,16.0f,19.5f};
    static const char *const styles[] = {"slow/spin","medium","fast"};
    static LONG logged[3];
    float pitch_depth = fabsf(position[2]);
    /* The keeper-only call receives one of three exact stock depths. The
     * native setup already encoded the bowling end and batting hand in XYZ. */
    for (unsigned i=0; i<3; ++i) {
        if (pitch_depth != stock_depths[i]) continue;
        const FF_KeeperPosition *setting = &ff_config.keeper_positions[i];
        position[0] = copysignf(1.0f,position[0])*setting->off_side_offset;
        position[2] = copysignf(10.02f+setting->depth_behind_stumps,position[2]);
        if (InterlockedCompareExchange(&logged[i],1,0) == 0) {
            char line[192];
            snprintf(line,sizeof(line),"Keeper placement (%s): X=%+.3f m, Y=%.3f m, Z=%+.3f m; depth behind stumps=%.3f m.",
                     styles[i],position[0],position[1],position[2],setting->depth_behind_stumps);
            say(line);
        }
        break;
    }
    ((FF_FielderPlacement)(ff_image+RVA(VA_FIELDER_PLACEMENT)))(actor,position);
}

static float player_camera_transparency(const BYTE *model, const void *pose_source) {
    const uint32_t role = *(const uint32_t *)(model-4); /* CPlayer + 0x280. */
    float percent;
    BYTE *world;
    void *camera;
    const char *name;
    if (role == 0x0a) percent = ff_config.keeper_transparency;
    else if (role == 0x0c) percent = ff_config.batter_transparency;
    else return -1;
    /* 004023B0 uses this pose-source vtable for live players. Its separate
     * replay pose source must keep native rendering. */
    if (percent < 0 || *(const void *const *)pose_source != ff_image+RVA(0x007856b4u))
        return -1;
    world = ((FF_NativeSingleton)(ff_image+RVA(0x00403ce0u)))();
    camera = world ? *(void **)(world+0xc0) : NULL;
    if (!camera) return -1;
    name = ((FF_CameraName)(ff_image+RVA(0x004094b0u)))(camera);
    if (name && (!strcmp(name,"Reverse Blimp") ||
                 !strcmp(name,"Flip Left Handed") || !strcmp(name,"Flip Right Handed")))
        return percent;
    return -1;
}

static void __attribute__((thiscall)) player_draw(void *renderer, void *view, const BYTE *model,
                                  void *transform, float step, const void *pose_source,
                                  void *position, unsigned translucent, unsigned skip_geometry) {
    if ((BYTE)translucent || (BYTE)skip_geometry) {
        const float percent = player_camera_transparency(model,pose_source);
        if (percent == 0) {
            if ((BYTE)translucent) return;
            skip_geometry = 0; /* Draw opaque geometry in its original pass. */
        } else if (percent == 100 && (BYTE)translucent) {
            return; /* Suppress the blended draw and its depth pass. */
        }
    }
    ((FF_PlayerDraw)ff_player_draw_through)(renderer,view,model,transform,step,
                                            pose_source,position,translucent,skip_geometry);
}

void FF_ApplyPlayerCameraAlpha(BYTE *render_state,const BYTE *model,const void *pose_source) {
    const float percent = player_camera_transparency(model,pose_source);
    float first = *(const float *)(ff_image+RVA(0x007f1418u));
    float second = *(const float *)(ff_image+RVA(0x007f141cu));
    if (percent >= 0) {
        first = 1.0f-percent/100.0f;
        second = first;
    }
    *(float *)(render_state+0x106c) = first;
    *(float *)(render_state+0x107c) = second;
}

__attribute__((naked)) static void player_alpha_bridge(void) {
    __asm__ volatile(
        "pushfl\n\tpushal\n\tmovl %esp,%ebx\n\t"
        "subl $528,%esp\n\tandl $-16,%esp\n\tmovl %esp,%edi\n\t"
        "fxsave (%edi)\n\tfninit\n\tcld\n\t"
        "subl $4,%esp\n\tpushl 0x18(%ebp)\n\tpushl 0x0c(%ebp)\n\tpushl %esi\n\t"
        "call _FF_ApplyPlayerCameraAlpha\n\taddl $16,%esp\n\t"
        "fxrstor (%edi)\n\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\t"
        "movl 0x106c(%esi),%ecx\n\tmovl 0x107c(%esi),%edx\n\t"
        "jmp *_ff_player_alpha_resume\n\t");
}

typedef void (__attribute__((thiscall)) *AnimationRate)(void *,float);

static BYTE decoded(unsigned raw) {
    if (!ff_image) return 0;
    if (raw > 62) raw = 62;
    return ff_image[RVA(VA_AGILITY_TABLE) + 2 * raw];
}

/* The dedicated keeper can reach the shared physical-catch success branch
 * directly. Slip behaviour has its own random test and must roll only there. */
int FF_RejectOrdinaryKeeperCatch(const BYTE *behaviour) {
    const BYTE *row;
    void *actor;
    const BYTE *record;
    void *rng;
    int catching, roll;
    if (*(const void *const *)behaviour != ff_image+RVA(0x007a3f38u)) return 0;
    row = ((FF_CatchRow)(ff_image+RVA(0x005bb070u)))(behaviour);
    if (!row || row[0x40]) return 0;
    actor = *(void *const *)(behaviour+4);
    record = ((FF_PlayerFromState)(ff_image+RVA(VA_PLAYER_FROM_STATE)))(actor);
    if (!record) return 0;
    catching = decoded((*(const uint32_t *)(record+0x84)>>25)&0x3f);
    rng = ((FF_NativeSingleton)(ff_image+RVA(0x006f7780u)))();
    roll = ((FF_RangeRoll)(ff_image+RVA(0x006f7b40u)))(rng,1,100);
    return roll > catching+ff_config.close_ordinary_catch_add;
}

__attribute__((naked)) static void keeper_attach_bridge(void) {
    __asm__ volatile(
        "pushfl\n\tpushal\n\tmovl %esp,%ebx\n\t"
        "subl $528,%esp\n\tandl $-16,%esp\n\tmovl %esp,%edi\n\tfxsave (%edi)\n\tfninit\n\tcld\n\t"
        "subl $12,%esp\n\tpushl %esi\n\tcall _FF_RejectOrdinaryKeeperCatch\n\t"
        "testl %eax,%eax\n\tjnz 1f\n\t"
        "fxrstor (%edi)\n\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\t"
        "movl 4(%esi),%edi\n\tcall *_ff_keeper_attach_world\n\tjmp *_ff_keeper_attach_resume\n\t"
        "1: fxrstor (%edi)\n\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\tjmp *_ff_keeper_attach_miss\n\t");
}

/* Fielding locomotion 5A35E0 decodes (record+84 >> 19)&63.
 * The batsman base holds its active player record at +2B4. */
static float running_multiplier(void *actor) {
    BYTE *record;
    unsigned speed;
    float m;
    static void *logged_records[24];
    static unsigned logged_count;
    if (!ff_config.batsman_speed_enabled || !readable(actor,0x2b8)) return 1.0f;
    record = *(BYTE **)((BYTE *)actor + 0x2b4);
    if (!readable(record,0x88)) return 1.0f;
    speed = decoded((*(uint32_t *)(record+0x84) >> 19) & 63u);
    m = ff_config.batsman_speed_base + (float)speed / ff_config.batsman_speed_divisor;
    unsigned n;
    for (n=0;n<logged_count;++n) if (logged_records[n]==record) break;
    if (n==logged_count && logged_count<24) {
        char line[192];
        logged_records[logged_count++] = record;
        snprintf(line,sizeof(line),"Batsman running: record=%p, decoded fielding Speed=%u, multiplier=%.3f.",
                 (void *)record,speed,m);
        say(line);
    }
    return m;
}

typedef void (__attribute__((thiscall)) *RunPhase)(void *,const char *,int,int,float,float);
typedef void (__attribute__((thiscall)) *RunMotion)(void *,void *,float,int,float,float);

static void __attribute__((thiscall)) running_phase(void *runner,const char *name,
                                                   int mirror,int mode,float rate,float reach) {
    void *actor = *(void **)((BYTE *)runner+4);
    ((RunPhase)(ff_image+RVA(0x005cfc80u)))(runner,name,mirror,mode,
                                                       rate*running_multiplier(actor),reach);
    /* Native phase code uses the adjusted rate for its +40 deadline too. */
}

static void __attribute__((thiscall)) first_running_phase(void *runner,const char *name,
                                                   int mirror,int mode,float rate,float reach) {
    if (bye_window(runner) && !ff_bye.committed) {
        ff_bye.committed=TRUE;
        say("Early byes: batter committed to the first run.");
    }
    running_phase(runner,name,mirror,mode,rate,reach);
}

static void __attribute__((thiscall)) running_animation(void *actor,void *sequence,float angle,
                    float rate,int p4,float p5,int p6,int p7,int p8,int p9) {
    ((AnimationPlay)(ff_image+RVA(0x0053d9f0u)))(actor,sequence,angle,
                                     rate*running_multiplier(actor),p4,p5,p6,p7,p8,p9);
}

static void __attribute__((thiscall)) running_motion(void *runner,void *sequence,float angle,
                                                     int mirror,float lateral,float reach) {
    float m = running_multiplier(*(void **)((BYTE *)runner+4));
    float now = *(float *)(ff_image+RVA(0x009cfc7cu));
    float *deadline = (float *)((BYTE *)runner+0x2c);
    *deadline = now + (*deadline-now)/m;
    /* This call reads the actor's adjusted playback rate for warp duration. */
    ((RunMotion)(ff_image+RVA(0x005ce8a0u)))(runner,sequence,angle,mirror,lateral,reach);
}

static void __attribute__((thiscall)) running_rate(void *actor,float rate) {
    ((AnimationRate)(ff_image+RVA(0x0053d5e0u)))(actor,rate*running_multiplier(actor));
}

int FF_ShouldRejectExceptional(float random01, unsigned agility) {
    /* The native branch returns "reject".  Eligibility is therefore A/100:
       retain an exceptional effort when U <= A/100, reject otherwise. */
    if (!isfinite(random01) || agility > 100) return 1;
    return random01 > (float)agility / 100.0f;
}

float FF_CorrectAccuracyOffset(float random01, unsigned accuracy) {
    if (accuracy > 100) accuracy = 100;
    return (random01 - 0.5f) * ((float)ff_accuracy_offset_base - (float)accuracy) / 200.0f;
}

float FF_CorrectCollisionAccuracyOffset(float random01, unsigned accuracy) {
    return FF_CorrectAccuracyOffset(random01,accuracy);
}

unsigned FF_ArmStrengthContribution(unsigned strength, unsigned divisor) {
    if (strength > 100) strength = 100;
    if (divisor < 1 || divisor > 100) divisor = 5;
    return strength / divisor;
}

int FF_UnevenBounceSucceeds(float random01, float probability) {
    if (!isfinite(random01) || !isfinite(probability) || probability <= 0.0f) return 0;
    if (probability >= 1.0f) return random01 >= 0.0f && random01 < 1.0f;
    return random01 >= 0.0f && random01 < probability;
}

int FF_UnevenBounceHorizontalEligible(float horizontal_x, float horizontal_z, float minimum) {
    float horizontal;
    if (!isfinite(horizontal_x) || !isfinite(horizontal_z) || !isfinite(minimum) || minimum < 0.0f)
        return 0;
    horizontal = sqrtf(horizontal_x * horizontal_x + horizontal_z * horizontal_z);
    return isfinite(horizontal) && horizontal >= minimum;
}

float FF_UnevenBounceFraction(float random01, float maximum_fraction) {
    if (!isfinite(random01) || random01 < 0.0f || random01 >= 1.0f ||
        !isfinite(maximum_fraction) || maximum_fraction <= 0.0f) return 0.0f;
    return random01 * maximum_fraction;
}

float FF_UnevenBounceVelocity(float vertical, float horizontal_x, float horizontal_z, float fraction) {
    float horizontal;
    if (!isfinite(vertical) || !isfinite(horizontal_x) || !isfinite(horizontal_z) ||
        !isfinite(fraction) || fraction <= 0.0f) return vertical;
    horizontal = sqrtf(horizontal_x * horizontal_x + horizontal_z * horizontal_z);
    if (!isfinite(horizontal)) return vertical;
    return vertical + horizontal * fraction;
}

static float uneven_random01(void) {
    LONG old_state, new_state;
    uint32_t x;
    do {
        old_state = InterlockedCompareExchange(&ff_rng_state, 0, 0);
        x = (uint32_t)old_state;
        if (!x) x = 0x6d2b79f5u;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        new_state = (LONG)x;
    } while (InterlockedCompareExchange(&ff_rng_state, new_state, old_state) != old_state);
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

/* Only the LBW caller and its two capsule-test call sites are redirected.
 * The original predictor still constructs and destroys its physics copy,
 * samples the trajectory and updates the native replay/commentary marker.
 * A thread-local stack context scopes radius overrides to that one call. */
typedef struct FF_LbwContext { unsigned contact_pass; } FF_LbwContext;
typedef int (__attribute__((cdecl)) *FF_LbwNative)(void *,float,float,const float *);
typedef int (__attribute__((cdecl)) *FF_CapsuleNative)(const float *,const float *);

/* Positive signed x is the offside direction used by native 5D2C90.
 * Inclusive limits; leaves waive impact limits but never pitching limits.
 * Returns 0 for invalid input, which also clears both line results. */
static int lbw_lines(float pitch_x, float impact_x, int end, unsigned left_handed,
                     int *pitching_ok, int *impact_ok) {
    float sign;
    *pitching_ok = *impact_ok = 0;
    if (!isfinite(pitch_x) || !isfinite(impact_x) ||
        (end != 1 && end != -1) || left_handed > 1) return 0;
    sign = (float)end * (left_handed ? -1.0f : 1.0f);
    *pitching_ok = pitch_x * sign >= -0.11f;
    *impact_ok = impact_x >= -0.11f && impact_x <= 0.11f;
    return 1;
}

int FF_LbwLineEligible(float pitch_x, float impact_x, int end,
                       unsigned left_handed, int leaving) {
    int pitching_ok, impact_ok;
    if (!lbw_lines(pitch_x,impact_x,end,left_handed,&pitching_ok,&impact_ok)) return 0;
    return pitching_ok && (leaving || impact_ok);
}

float FF_LbwChance(unsigned pass, int lines) {
    if (pass != 1 && pass != 2) return 0.0f;
    if (!lines) return 0.015f;
    return pass == 1 ? 0.95f : 0.45f;
}

static int lbw_contact(const float *stump, const float *ball, unsigned pass) {
    FF_LbwContext *context = ff_lbw_tls == TLS_OUT_OF_INDEXES ? NULL : TlsGetValue(ff_lbw_tls);
    FF_CapsuleNative native = (FF_CapsuleNative)(pass == 1 ? ff_lbw_first_contact_through
                                                           : ff_lbw_second_contact_through);
    float copy[8];
    int hit;
    if (!context) return native(stump,ball);
    /* radius, unused word, centre xyz, displacement xyz. Never change the
     * caller's capsule, the stump radius or shared executable constants. */
    memcpy(copy,ball,sizeof(copy));
    copy[0] = pass == 1 ? 0.0f : 0.04f;
    hit = native(stump,copy);
    if (hit) context->contact_pass = pass;
    return hit;
}

int __attribute__((cdecl)) FF_LbwFirstContact(const float *stump, const float *ball) {
    return lbw_contact(stump,ball,1);
}
int __attribute__((cdecl)) FF_LbwSecondContact(const float *stump, const float *ball) {
    return lbw_contact(stump,ball,2);
}

/* The one LBW evaluation shared by the umpire hook and FF_EvaluateLbw, so the
 * two can never disagree. track is the tracker call: the hook's through
 * target, or native 5D2C90 for the export. No random number, no match state. */
static int lbw_evaluate(FF_LbwNative track, void *incoming, const float *impact,
                        FF_LbwEvaluation *e) {
    FF_LbwContext context = {0};
    void *previous;
    BYTE *manager, *bowler, *delivery, *batting, *actor, *settings;
    uint32_t descriptor;
    memset(e,0,sizeof(*e));
    e->size = sizeof(*e);
    e->api_version = FF_API_VERSION;
    if (!track || !impact || ff_lbw_tls == TLS_OUT_OF_INDEXES) return 0;
    previous = TlsGetValue(ff_lbw_tls);
    if (!TlsSetValue(ff_lbw_tls,&context)) return 0;
    /* 0.11 also supplies the native line tolerance. The return code is not
     * used: its second pass conflates a near miss with a rejected line.
     * The two scoped collision hooks record which radius actually hit. */
    track(incoming,0.11f,0.11f,impact);
    TlsSetValue(ff_lbw_tls,previous);
    manager = ((FF_NativeSingleton)(ff_image + RVA(0x005a4ac0u)))();
    bowler = manager ? *(BYTE **)(manager + 0x78) : NULL;
    delivery = bowler ? *(BYTE **)(bowler + 0x2f8) : NULL;
    batting = ((FF_NativeSingleton)(ff_image + RVA(0x0055e290u)))();
    actor = batting ? *(BYTE **)(batting + 0xb8) : NULL;
    settings = ((FF_NativeSingleton)(ff_image + RVA(0x0040bad0u)))();
    if (!delivery || !actor || !settings) return 0;
    e->contact_pass = (int32_t)context.contact_pass;
    e->pitch_x = *(float *)(delivery + 0x40);
    e->impact_x = impact[0];
    e->bowling_end = (int32_t)*(signed char *)(settings + 0x1c2);
    e->left_handed = actor[0x2cc] != 0;
    descriptor = *(uint32_t *)(actor + 0xc70);
    e->leaving = !descriptor || (*(uint32_t *)(uintptr_t)(descriptor + 0x1c) & 0x1000u) != 0;
    lbw_lines(e->pitch_x,e->impact_x,e->bowling_end,(unsigned)e->left_handed,
              &e->pitching_ok,&e->impact_ok);
    e->lines_ok = e->pitching_ok && (e->leaving || e->impact_ok);
    e->chance = FF_LbwChance(context.contact_pass,e->lines_ok);
    return 1;
}

int __attribute__((cdecl)) FF_LbwHook(void *incoming, float native_first_radius,
                                     float native_second_radius, const float *impact) {
    FF_LbwEvaluation e;
    float draw;
    (void)native_first_radius; (void)native_second_radius;
    if (!lbw_evaluate((FF_LbwNative)ff_lbw_track_through,incoming,impact,&e)) {
        say("LBW: evaluation unavailable; no dismissal awarded.");
        return 0;
    }
    if (!e.contact_pass) {
        if (ff_config.log_lbw_decisions) say("LBW: neither radius contacts a stump; p=0; decision=NOT OUT.");
        return 0;
    }
    draw = uneven_random01();
    if (ff_config.log_lbw_decisions) {
        char line[256];
        snprintf(line,sizeof(line),"LBW: pass=%s, pitch-x=%.4f, impact-x=%.4f, end=%d, left=%d, leave=%d, lines=%s, p=%.3f, U=%.6f, decision=%s.",
                 e.contact_pass == 1 ? "normal/r0" : "wide/r0.04",
                 e.pitch_x,e.impact_x,(int)e.bowling_end,(int)e.left_handed,(int)e.leaving,
                 e.lines_ok ? "accepted" : "rejected",e.chance,draw,draw < e.chance ? "OUT" : "NOT OUT");
        say(line);
    }
    /* Existing result-2 branch awards LBW; result-1 branch records survival.
     * Both following random calls are replaced by DecisionComplete so this
     * single draw is the complete probability, with native award guards kept. */
    return draw < e.chance ? 2 : 1;
}

BOOL FF_LbwFixEnabled(void) {
    return FF_Status() == 1 && ff_config.lbw_decision_fix && ff_lbw_tls != TLS_OUT_OF_INDEXES;
}

int __attribute__((cdecl)) FF_EvaluateLbw(void *path, const float *impact, FF_LbwEvaluation *out) {
    FF_LbwEvaluation e;
    if (!out || out->size < sizeof(e)) return 0;
    if (!FF_LbwFixEnabled() ||
        !lbw_evaluate((FF_LbwNative)(ff_image + RVA(0x005d2c90u)),path,impact,&e)) {
        const uint32_t size = out->size;
        memset(out,0,sizeof(e));
        out->size = size;
        out->api_version = FF_API_VERSION;
        return 0;
    }
    e.size = out->size;
    memcpy(out,&e,sizeof(e));
    return 1;
}

int __attribute__((cdecl)) FF_LbwDecisionComplete(float native_probability) {
    (void)native_probability;
    return 0;
}

/* The two umpire rolls. Natively both are replaced by "no umpire error", as
 * the hook's single draw is already final. When another plugin hooked a roll
 * first, call it so it sees the roll (Reborn's DRS opens its appeal there),
 * and return its answer, exactly as when that plugin chains over this one. */
typedef int (__attribute__((cdecl)) *FF_LbwRoll)(float);
static int __attribute__((cdecl)) lbw_bad_line_roll(float probability) {
    FF_LbwRoll through = (FF_LbwRoll)ff_lbw_bad_line_roll_through;
    return through ? through(probability) : FF_LbwDecisionComplete(probability);
}
static int __attribute__((cdecl)) lbw_clear_roll(float probability) {
    FF_LbwRoll through = (FF_LbwRoll)ff_lbw_clear_roll_through;
    return through ? through(probability) : FF_LbwDecisionComplete(probability);
}

int FF_IsAutomaticGroundDiveAction(unsigned action) {
    return action >= 0x4bu && action <= 0x4eu;
}

int FF_IsOrdinaryGroundAction(unsigned action) {
    /* The four boundary-foot/slide actions remain exceptional alternatives;
       every other pre-catch action is an ordinary clean ground candidate. */
    if (action >= 0x28u) return 0;
    return action != 0x05u && action != 0x06u && action != 0x1bu && action != 0x1cu;
}

int FF_IsSpectacularCatchAction(unsigned action) {
    return action == 0x2bu || action == 0x2du || action == 0x31u || action == 0x32u ||
           action == 0x35u || action == 0x36u || action == 0x3du || action == 0x40u;
}

unsigned FF_WeightedCopies(float random01, float weight) {
    unsigned copies;
    float fraction;
    if (!isfinite(weight) || weight <= 1.0f) return 1;
    if (weight > 4.0f) weight = 4.0f;
    copies = (unsigned)weight;
    fraction = weight - (float)copies;
    if (fraction > 0.0f && isfinite(random01) && random01 >= 0.0f && random01 < fraction)
        ++copies;
    if (copies < 1) copies = 1;
    if (copies > 4) copies = 4;
    return copies;
}

void __attribute__((thiscall)) FF_CandidateScanHook(void *manager, void *list) {
    LONG depth = InterlockedIncrement(&ff_scan_depth);
    if (depth == 1) {
        InterlockedExchangePointer((PVOID volatile *)&ff_active_scan_manager, manager);
        InterlockedExchange(&ff_ordinary_candidate_found, 0);
        InterlockedExchange(&ff_dive_roll_evaluated, 0);
        InterlockedExchange(&ff_dive_roll_passed, 0);
    }
    if (ff_candidate_scan_original) ff_candidate_scan_original(manager, list);
    if (InterlockedDecrement(&ff_scan_depth) == 0)
        InterlockedExchangePointer((PVOID volatile *)&ff_active_scan_manager, NULL);
}

int __attribute__((thiscall)) FF_ActionEligibilityHook(void *manager, unsigned action, float angle) {
    BYTE *player;
    unsigned agility;
    if (!ff_action_eligibility_original) return 1;
    if (!FF_IsAutomaticGroundDiveAction(action))
        return ff_action_eligibility_original(manager, action, angle);
    if (!ff_config.automatic_ground_dives_enabled ||
        InterlockedCompareExchangePointer((PVOID volatile *)&ff_active_scan_manager, NULL, NULL) != manager ||
        InterlockedCompareExchange(&ff_ordinary_candidate_found, 0, 0)) return 1;
    if (!readable(manager, 0x1368)) return 1;
    player = *(BYTE **)((BYTE *)manager + 0x1364);
    if (!readable(player, 0x80)) return 1;
    agility = decoded(player[0x7f] & 0x3fu);
    if (agility < ff_config.automatic_ground_dive_minimum_agility) return 1;
    if (!InterlockedCompareExchange(&ff_dive_roll_evaluated, 1, 0)) {
        InterlockedExchange(&ff_dive_roll_passed,
                            uneven_random01() < ff_config.automatic_ground_dive_chance);
    }
    if (!InterlockedCompareExchange(&ff_dive_roll_passed, 0, 0)) return 1;
    return ff_action_eligibility_original(manager, action, angle);
}

float __attribute__((thiscall)) FF_ActionReachHook(void *manager, unsigned action) {
    float native_reach = ff_action_reach_original ? ff_action_reach_original(manager, action) : 0.0f;
    if (ff_config.automatic_ground_dives_enabled && FF_IsAutomaticGroundDiveAction(action))
        return ff_config.automatic_ground_dive_reach;
    return native_reach;
}

void __attribute__((thiscall)) FF_CandidateAppendHook(void *list, const int *candidate) {
    unsigned action, copies, i;
    if (!ff_candidate_append_original) return;
    if (!readable(candidate, 7 * sizeof(*candidate))) {
        ff_candidate_append_original(list, candidate);
        return;
    }
    action = (unsigned)candidate[0];
    if (FF_IsOrdinaryGroundAction(action)) InterlockedExchange(&ff_ordinary_candidate_found, 1);
    ff_candidate_append_original(list, candidate);
    if (FF_IsAutomaticGroundDiveAction(action) &&
        InterlockedCompareExchange(&ff_first_ground_dive_candidate, 1, 0) == 0)
        say("First automatic ground-dive candidate reached the final candidate list.");
    if (!ff_config.spectacular_catches_enabled || !FF_IsSpectacularCatchAction(action)) return;
    copies = FF_WeightedCopies(uneven_random01(), ff_config.spectacular_catch_weight);
    for (i = 1; i < copies; ++i) ff_candidate_append_original(list, candidate);
    if (copies > 1 && InterlockedCompareExchange(&ff_first_spectacular_weight, 1, 0) == 0)
        say("First spectacular-catch candidate received its configured selection weight.");
}

int FF_ShouldStartUnevenBounce(void *ball) {
    float *velocity, random01;
    InterlockedExchangePointer((PVOID volatile *)&ff_uneven_ball, NULL);
    if (!ff_config.uneven_bounce_enabled || !ball || !readable((BYTE *)ball + 0x2d8, 12)) return 0;
    velocity = (float *)((BYTE *)ball + 0x2d8);
    if (!FF_UnevenBounceHorizontalEligible(velocity[0], velocity[2],
                                           ff_config.uneven_bounce_minimum_horizontal_speed)) return 0;
    random01 = uneven_random01();
    if (!FF_UnevenBounceSucceeds(random01, ff_config.uneven_bounce_probability)) return 0;
    ff_uneven_fraction = FF_UnevenBounceFraction(uneven_random01(),
                                                  ff_config.uneven_bounce_horizontal_speed_fraction);
    InterlockedExchangePointer((PVOID volatile *)&ff_uneven_ball, ball);
    return 1;
}

void __attribute__((cdecl)) FF_GroundResponseHook(void *ball, void *surface, float impact_time) {
    float *velocity, native_vertical, horizontal, adjusted, selected_fraction;
    LONG count;
    char line[256];
    if (ff_ground_response_through) ((FF_GroundResponse)ff_ground_response_through)(ball, surface, impact_time);
    if (InterlockedCompareExchangePointer((PVOID volatile *)&ff_uneven_ball, NULL, ball) != ball ||
        !readable((BYTE *)ball + 0x2d8, 12)) return;
    selected_fraction = ff_uneven_fraction;
    velocity = (float *)((BYTE *)ball + 0x2d8);
    native_vertical = velocity[1];
    horizontal = sqrtf(velocity[0] * velocity[0] + velocity[2] * velocity[2]);
    adjusted = FF_UnevenBounceVelocity(native_vertical, velocity[0], velocity[2], selected_fraction);
    if (!isfinite(adjusted) || adjusted == native_vertical) return;
    velocity[1] = adjusted;
    count = InterlockedIncrement(&ff_uneven_count);
    if (count == 1) {
        snprintf(line,sizeof(line),"First uneven bounce applied: native-vh=%.4f, horizontal-speed=%.4f, fraction=%.4f (max %.4f), added=%.4f, new-vh=%.4f.",
                 native_vertical,horizontal,selected_fraction,ff_config.uneven_bounce_horizontal_speed_fraction,
                 adjusted-native_vertical,adjusted);
        say(line);
    }
}

unsigned FF_RawThresholdForDecodedGreaterThan(unsigned threshold) {
    unsigned raw;
    for (raw = 0; raw <= 62; ++raw)
        if ((unsigned)decoded(raw) > threshold) return raw ? raw - 1 : 0;
    return 62;
}

unsigned FF_RawThresholdForDecodedAtLeast(unsigned threshold) {
    unsigned raw;
    if (!threshold) return 0;
    for (raw = 0; raw <= 62; ++raw)
        if ((unsigned)decoded(raw) >= threshold) return raw;
    return 62;
}

void FF_StartReaction(void) {
    DWORD now;
    if (!ff_config.reaction_enabled || !ff_config.reaction_delay_ms) return;
    now = GetTickCount();
    InterlockedExchange(&ff_deadline, (LONG)(now + ff_config.reaction_delay_ms));
    if (ff_config.log_contacts && InterlockedIncrement(&ff_contact_count) == 1)
        say("First bat-contact reaction gate armed (further contacts are counted without per-ball log spam).");
}

int FF_ReactionPending(void) {
    DWORD now;
    LONG deadline;
    if (!ff_config.reaction_enabled || !ff_config.reaction_delay_ms) return 0;
    deadline = InterlockedCompareExchange(&ff_deadline, 0, 0);
    now = GetTickCount();
    if ((LONG)(deadline - (LONG)now) > 0) return 1;
    if (deadline) InterlockedCompareExchange(&ff_deadline, 0, deadline);
    return 0;
}

int FF_ShouldRejectExceptionalBridge(void *manager) {
    BYTE *state, *player;
    float random01;
    unsigned agility;
    if (!ff_config.exceptional_agility_fix || !readable(manager, 0x1368)) return 1;
    state = *(BYTE **)((BYTE *)manager + 0x7c);
    player = *(BYTE **)((BYTE *)manager + 0x1364);
    if (!readable(state, 0x2d4) || !readable(player, 0x80)) return 1;
    memcpy(&random01, state + 0x2d0, sizeof(random01));
    agility = decoded(player[0x7f] & 0x3fu);
    return FF_ShouldRejectExceptional(random01, agility);
}

float *__attribute__((thiscall)) FF_AccuracyHook(void *manager, float *target) {
    BYTE *state;
    void *player;
    float random01, old_base, corrected, factor, old_x, new_x;
    unsigned accuracy;
    FF_PlayerFromState player_from_state;
    if (ff_accuracy_original) ff_accuracy_original(manager, target);
    if (!ff_config.accuracy_offset_fix || !target || !readable(manager, 0xb0) || !readable(target, 12)) return target;
    state = *(BYTE **)((BYTE *)manager + 0x7c);
    if (!readable(state, 0x2d4)) return target;
    player_from_state = (FF_PlayerFromState)(ff_image + RVA(VA_PLAYER_FROM_STATE));
    player = player_from_state(state);
    if (!readable(player, 0x80)) return target;
    memcpy(&random01, state + 0x2d0, sizeof(random01));
    if (!isfinite(random01)) return target;
    accuracy = throw_accuracy(player);
    old_base = (random01 - 0.5f) * (float)accuracy / 200.0f;
    corrected = FF_CorrectAccuracyOffset(random01, accuracy);
    old_x = target[0];
    factor = 1.0f;
    if (fabsf(old_base) > 0.000001f) factor = old_x / old_base;
    else {
        /* A=0 makes the broken native offset zero, so its multiplier cannot
           be recovered from X.  The low direct-target branch is identifiable
           by its sub-1.0 Y and applies 4x unless targeting manager+0xAC. */
        factor = (target[1] < 1.0f && state != *(BYTE **)((BYTE *)manager + 0xacu)) ? 4.0f : 1.0f;
    }
    if (!isfinite(factor) || fabsf(factor) > 16.0f) return target;
    new_x = corrected * factor;
    target[0] = new_x;
    target[2] += new_x - old_x;
    return target;
}

/* The contact routine is thiscall with two callee-cleaned stack arguments.
 * A typed wrapper is safer than a naked nested call because the compiler
 * rebuilds both arguments and emits the required RET 8 for the caller. */
void __attribute__((thiscall)) FF_ContactHook(void *contact_system, uint32_t first, uint32_t second) {
    FF_StartReaction();
    if (ff_contact_original) ff_contact_original(contact_system, first, second);
}

/* The native dispatcher at 00598B20 visits the actor array at +0Ch and
 * calls virtual slot +2Ch. During the delay, run that same actor update
 * for the wicketkeeper and for fielders tagged Slip01.anm by 005B1960. */
void __attribute__((thiscall)) FF_UpdateCloseFielders(void *manager, float step) {
    const BYTE *team = manager;
    unsigned i;
    BYTE bowling_slot;
    uint32_t count;
    if (!readable(team,0xdc)) return;
    count = *(const uint32_t *)(team+0x3c);
    if (count > (0x3c-0xc)/4) return;
    bowling_slot = team[0xdb];
    for (i=0; i<count; ++i) {
        BYTE *actor = ((BYTE *const *)(team+0xc))[i];
        const void *const *vtable;
        uint32_t role;
        if (!readable(actor,0x2bc)) continue;
        role = *(const uint32_t *)(actor+0x280);
        if (role != 10 && (role < 1 || role > 9 ||
                          *(const uint32_t *)(actor+0x288) == bowling_slot ||
                          *(const uint32_t *)(actor+0x2b8) != 3)) continue;
        vtable = *(const void *const *const *)actor;
        if (readable(vtable,0x30) && vtable[0x2c/4])
            ((FF_FieldingActorUpdate)vtable[0x2c/4])(actor,step);
    }
}

/* Keep the fielding manager and ordinary actors paused. Resume the normal
 * update after the timer by reproducing the exact displaced prologue:
 *   sub esp,10h; test byte ptr [009DC45C],1
 * before resuming at 005B8A0A with the original registers and test flags. */
__attribute__((naked)) void FF_FieldingUpdateBridge(void) {
    __asm__ volatile(
        "pushfl\n\tpushal\n\tmovl %esp,%ebx\n\t"
        "subl $528,%esp\n\tandl $-16,%esp\n\tmovl %esp,%edi\n\t"
        "fxsave (%edi)\n\tfninit\n\tcld\n\tcall _FF_ReactionPending\n\ttestl %eax,%eax\n\t"
        "pushfl\n\tpopl 32(%ebx)\n\tfxrstor (%edi)\n\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\t"
        "jnz 1f\n\tsubl $16,%esp\n\tpushl %eax\n\tmovl _ff_fielding_state_flags,%eax\n\t"
        "testb $1,(%eax)\n\tpopl %eax\n\tjmp *_ff_fielding_update_resume\n\t"
        "1: jmp _FF_UpdateCloseFielders\n\t");
}

/* A separate trajectory-initialization path can request selection outside the
 * main per-frame update.  Keep only that selector guarded during the delay. */
__attribute__((naked)) void FF_SelectorBridge(void) {
    __asm__ volatile(
        "pushfl\n\tpushal\n\tmovl %esp,%ebx\n\t"
        "subl $528,%esp\n\tandl $-16,%esp\n\tmovl %esp,%edi\n\t"
        "fxsave (%edi)\n\tfninit\n\tcld\n\tcall _FF_ReactionPending\n\ttestl %eax,%eax\n\t"
        "pushfl\n\tpopl 32(%ebx)\n\tfxrstor (%edi)\n\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\t"
        "jnz 1f\n\tjmp *_ff_selector_native\n\t1: ret\n\t");
}

__attribute__((naked)) void FF_ExceptionalBridge(void) {
    __asm__ volatile(
        "pushfl\n\tpushal\n\tmovl %esp,%ebx\n\t"
        "subl $528,%esp\n\tandl $-16,%esp\n\tmovl %esp,%edi\n\t"
        "fxsave (%edi)\n\tfninit\n\tcld\n\tpushl 4(%ebx)\n\t"
        "call _FF_ShouldRejectExceptionalBridge\n\taddl $4,%esp\n\ttestl %eax,%eax\n\t"
        "pushfl\n\tpopl 32(%ebx)\n\tfxrstor (%edi)\n\tmovl %ebx,%esp\n\tpopal\n\tpopfl\n\t"
        "fstp %st(0)\n\tjnz 1f\n\tjmp *_ff_exception_allow\n\t1: jmp *_ff_exception_reject\n\t");
}

/* Replaces the collision-recovery expression (U-.5)*A/100.  At this site
 * EDX contains decoded Accuracy, [ESP+8] contains U-.5, and the x87 stack is
 * empty.  The bridge leaves the corrected offset in ST0 and restores the two
 * local zero initializers that the bounded jump replaces. */
__attribute__((naked)) void FF_CollisionAccuracyBridge(void) {
    __asm__ volatile(
        "movl _ff_accuracy_offset_base,%eax\n\tsubl %edx,%eax\n\tmovl %eax,0x28(%esp)\n\t"
        "fildl 0x28(%esp)\n\tmovl $0,0x28(%esp)\n\tmovl $0,0x2c(%esp)\n\t"
        "fmuls 0x8(%esp)\n\tfdivs _ff_two_hundred\n\tjmp *_ff_collision_accuracy_resume\n\t");
}

/* Replaces the compiler's signed divide-by-10 strength sequence.  EBX is the
 * clamped decoded Arm Strength and [ESP+28] is the native integer contribution
 * local consumed by the following FIADD. */
__attribute__((naked)) void FF_ArmStrengthBridge(void) {
    __asm__ volatile(
        "movl %ebx,%eax\n\txorl %edx,%edx\n\tmovl _ff_arm_strength_divisor,%ecx\n\t"
        "divl %ecx\n\tmovl %eax,0x28(%esp)\n\tjmp *_ff_arm_strength_resume\n\t");
}

/* The native compare has already executed.  A low vertical-speed impact
 * normally stores rolling state 3.  A successful uneven-bounce roll keeps
 * BL true so the original ground response runs; its call is independently
 * redirected to FF_GroundResponseHook, which adds the vertical impulse. */
__attribute__((naked)) void FF_UnevenBounceGateBridge(void) {
    __asm__ volatile(
        "fnstsw %ax\n\ttestb $5,%ah\n\tjp 2f\n\t"
        "pushl %esi\n\tcall _FF_ShouldStartUnevenBounce\n\taddl $4,%esp\n\t"
        "testl %eax,%eax\n\tjnz 1f\n\t"
        "movw $3,0xd4(%esi)\n\txorb %bl,%bl\n\tjmp *_ff_uneven_gate_resume\n\t"
        "1: movb $1,%bl\n\t2: jmp *_ff_uneven_gate_resume\n\t");
}

static void put_call(BYTE *out, BYTE *at, const void *target) {
    uint32_t delta = (uint32_t)(uintptr_t)target - (uint32_t)(uintptr_t)(at + 5);
    out[0] = 0xe8; memcpy(out + 1, &delta, 4);
}
static void put_jump(BYTE *out, BYTE *at, const void *target, size_t size) {
    uint32_t delta = (uint32_t)(uintptr_t)target - (uint32_t)(uintptr_t)(at + 5);
    memset(out, 0x90, size); out[0] = 0xe9; memcpy(out + 1, &delta, 4);
}
static void add(FF_Patch *patches, size_t *count, BYTE *at, const BYTE *expected,
                const BYTE *replacement, size_t size) {
    FF_Patch *p = &patches[(*count)++];
    p->at = at; p->size = size; memcpy(p->expected, expected, size); memcpy(p->replacement, replacement, size);
    p->through = NULL; p->chained = NULL; p->chained_owner = NULL;
}
/* An E8 call site that may already be hooked by another plugin. The hook
 * calls *through, which starts at native_through (the native target, or NULL
 * where the hook replaces the call outright). */
static void add_chainable_call(FF_Patch *patches, size_t *count, BYTE *image, uint32_t site,
                               uint32_t target, const void *hook, void **through,
                               void *native_through) {
    BYTE expected[5], replacement[5];
    BYTE *at = image + RVA(site);
    put_call(expected,at,image+RVA(target));
    put_call(replacement,at,hook);
    add(patches,count,at,expected,replacement,sizeof(expected));
    patches[*count-1].through = through;
    *through = native_through;
}

void *FF_ForeignCallTarget(const BYTE *site, const BYTE *image, size_t image_size, HMODULE *owner) {
    const DWORD executable = PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY;
    const DWORD lookup = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    MEMORY_BASIC_INFORMATION mbi;
    HMODULE module = NULL, self = NULL;
    uint32_t delta;
    const BYTE *target;
    if (owner) *owner = NULL;
    if (!readable(site,5) || site[0] != 0xe8) return NULL;
    memcpy(&delta,site+1,4);
    target = (const BYTE *)(uintptr_t)((uint32_t)(uintptr_t)(site+5) + delta);
    if ((uintptr_t)target - (uintptr_t)image < image_size) return NULL;
    if (!VirtualQuery(target,&mbi,sizeof(mbi)) || mbi.State != MEM_COMMIT || mbi.Type != MEM_IMAGE ||
        !(mbi.Protect & executable) || (mbi.Protect & (PAGE_GUARD|PAGE_NOACCESS))) return NULL;
    if (!GetModuleHandleExW(lookup,(LPCWSTR)(const void *)target,&module) || !module ||
        !GetModuleHandleExW(lookup,(LPCWSTR)(const void *)FF_ForeignCallTarget,&self) ||
        module == self || (const BYTE *)module == image || module == GetModuleHandleW(NULL)) return NULL;
    if (owner) *owner = module;
    return (void *)target;
}

static const char *module_base_name(HMODULE module, char *buffer, DWORD size) {
    DWORD n = GetModuleFileNameA(module,buffer,size);
    if (!n || n >= size) return "unknown module";
    while (n && buffer[n-1] != '\\' && buffer[n-1] != '/') --n;
    return buffer + n;
}

BOOL FF_Install(BYTE *image, const FF_Config *config, FF_Log log) {
    FF_Patch patches[80];
    size_t count = 0, i, writable = 0, chained = 0;
    BYTE replacement[64], *trampoline = NULL;
    DWORD ignored;
    const BYTE contact[] = {0xe8,0x2f,0xc1,0xff,0xff};
    const BYTE fielding_update[] = {0x83,0xec,0x10,0xf6,0x05,0x5c,0xc4,0x9d,0x00,0x01};
    const BYTE initial_selector[] = {0xe8,0xe8,0xc5,0xff,0xff};
    const BYTE exceptional[] = {0xd8,0x99,0xd0,0x02,0x00,0x00,0xdf,0xe0,0xf6,0xc4,0x41,0x0f,0x84,0x85,0xfd,0xff,0xff};
    const BYTE dive_reject_4b[] = {0x0f,0x84,0xd6,0x01,0x00,0x00};
    const BYTE dive_reject_4c[] = {0x0f,0x84,0xcd,0x01,0x00,0x00};
    const BYTE dive_reject_4d[] = {0x0f,0x84,0xc4,0x01,0x00,0x00};
    const BYTE dive_reject_4e[] = {0x0f,0x84,0xbb,0x01,0x00,0x00};
    const BYTE action_eligibility_call[] = {0xe8,0x28,0x6e,0xff,0xff};
    const BYTE action_reach_call[] = {0xe8,0xe6,0x41,0xff,0xff};
    const BYTE candidate_append_call[] = {0xe8,0x5e,0xec,0xfe,0xff};
    const BYTE candidate_scan_call[] = {0xe8,0xcf,0xf3,0xff,0xff};
    const BYTE collision_accuracy[] = {0xdb,0x44,0x24,0x40,0xc7,0x44,0x24,0x28,0,0,0,0,0xc7,0x44,0x24,0x2c,0,0,0,0,0xd8,0x3d,0xa8,0x70,0x78,0,0xd8,0x7c,0x24,0x08};
    const BYTE arm_divisor[] = {0xb8,0x67,0x66,0x66,0x66,0xf7,0xeb,0xc1,0xfa,0x02,0x8b,0xc2,0xc1,0xe8,0x1f,0x03,0xc2,0x89,0x44,0x24,0x28};
    const BYTE uneven_gate[] = {0xdf,0xe0,0xf6,0xc4,0x05,0x7a,0x0b,0x66,0xc7,0x86,0xd4,0x00,0x00,0x00,0x03,0x00,0x32,0xdb};
    const BYTE raw85[] = {0x83,0xff,0x55};
    const BYTE raw81[] = {0x83,0xff,0x51};
    const BYTE raw82[] = {0x83,0xff,0x52};
    const BYTE accuracy[] = {0x83,0xec,0x20,0x56,0x8b,0xf1};
    char line[512];
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS32 *pe;
    ff_log = log;
    if (!image || !config || InterlockedCompareExchange(&ff_status, 0, 0) || !readable(image, sizeof(*dos))) return FALSE;
    dos = (IMAGE_DOS_HEADER *)image;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < (LONG)sizeof(*dos) ||
        !readable(image + dos->e_lfanew, sizeof(*pe))) goto fail;
    pe = (IMAGE_NT_HEADERS32 *)(image + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC || pe->OptionalHeader.ImageBase != 0x400000u ||
        pe->OptionalHeader.SizeOfImage <= RVA(VA_ACCURACY) + sizeof(accuracy)) goto fail;
    ff_image = image; ff_config = *config;
    ff_contact_original = (FF_Contact)(image + RVA(0x00557c70u));
    ff_selector_native = image + RVA(0x005b46d0u);
    ff_fielding_update_resume = image + RVA(VA_FIELDING_UPDATE_RESUME);
    ff_fielding_state_flags = image + RVA(VA_FIELDING_STATE_FLAGS);
    ff_exception_allow = image + RVA(VA_EXCEPTIONAL_ALLOW);
    ff_exception_reject = image + RVA(VA_EXCEPTIONAL_REJECT);
    ff_collision_accuracy_resume = image + RVA(VA_COLLISION_RESUME);
    ff_arm_strength_resume = image + RVA(VA_ARM_RESUME);
    ff_uneven_gate_resume = image + RVA(VA_UNEVEN_GATE_RESUME);
    ff_player_alpha_resume = image + RVA(VA_PLAYER_ALPHA_RESUME);
    ff_keeper_attach_resume = image + RVA(0x005bc166u);
    ff_keeper_attach_miss = image + RVA(0x005bc1f5u);
    ff_keeper_attach_world = image + RVA(0x00403ce0u);
    ff_bye_gate_allow = image + RVA(0x005cd4a1u);
    ff_bye_gate_reject = image + RVA(0x005cd49bu);
    ff_bye_estimate = image + RVA(0x005ce620u);
    ff_bye_first_start = image + RVA(0x005d037du);
    ff_bye_backend = image + RVA(0x0040bad0u);
    ff_bye_keeper_take_resume = image + RVA(0x005be19eu);
    ff_bye_keeper_wait = image + RVA(0x005be1fcu);
    ff_bye_keeper_busy = image + RVA(0x005980c0u);
    ff_bye_keeper_ready_resume = image + RVA(0x005be28bu);
    ff_bye_keeper_started = image + RVA(0x005be347u);
    ff_bye_keeper_finish_resume = image + RVA(0x005be385u);
    ff_bye_keeper_timeout = image + RVA(0x005be263u);
    ff_bye_keeper_tick_done = image + RVA(0x005be531u);
    ff_bye_keeper_idle = image + RVA(0x005be270u);
    ff_bye_score_runout = image + RVA(0x005d0f10u);
    ff_bye_score_runs = image + RVA(0x005d1020u);
    ff_bye_miss_end = image + RVA(0x005ae130u);
    ff_bye_miss_resume = image + RVA(0x005bdfe0u);
    ff_action_eligibility_original = (FF_ActionEligibility)(image + RVA(0x005a9bb0u));
    ff_action_reach_original = (FF_ActionReach)(image + RVA(0x005a7490u));
    ff_candidate_append_original = (FF_CandidateAppend)(image + RVA(0x005a2200u));
    ff_candidate_scan_original = (FF_CandidateScan)(image + RVA(0x005b2af0u));
    ff_arm_strength_divisor = config->arm_strength_divisor;
    if (!InterlockedCompareExchange(&ff_rng_state,0,0)) {
        LARGE_INTEGER counter;
        uint32_t seed = GetTickCount() ^ (uint32_t)(uintptr_t)image;
        if (QueryPerformanceCounter(&counter)) seed ^= counter.LowPart ^ counter.HighPart;
        if (!seed) seed = 0x6d2b79f5u;
        InterlockedExchange(&ff_rng_state,(LONG)seed);
    }
    if (config->reaction_enabled && config->reaction_delay_ms) {
        put_call(replacement, image + RVA(VA_CONTACT_CALL), FF_ContactHook); add(patches,&count,image+RVA(VA_CONTACT_CALL),contact,replacement,5);
        put_jump(replacement,image+RVA(VA_FIELDING_UPDATE),FF_FieldingUpdateBridge,sizeof(fielding_update));
        add(patches,&count,image+RVA(VA_FIELDING_UPDATE),fielding_update,replacement,sizeof(fielding_update));
        put_call(replacement, image + RVA(VA_INITIAL_SELECTOR), FF_SelectorBridge);
        add(patches,&count,image+RVA(VA_INITIAL_SELECTOR),initial_selector,replacement,sizeof(initial_selector));
    }
    {
        BYTE expected[5];
        BYTE *at = image+RVA(VA_KEEPER_PLACEMENT);
        put_call(expected,at,image+RVA(VA_FIELDER_PLACEMENT));
        put_call(replacement,at,keeper_placement);
        add(patches,&count,at,expected,replacement,sizeof(expected));
    }
    if (config->batter_transparency >= 0 || config->keeper_transparency >= 0) {
        const BYTE alpha[] = {0x8b,0x0d,0x18,0x14,0x7f,0x00,0x8b,0x15,0x1c,0x14,0x7f,0x00,
                              0x89,0x8e,0x6c,0x10,0x00,0x00,0x89,0x96,0x7c,0x10,0x00,0x00};
        BYTE *at;
        add_chainable_call(patches,&count,image,VA_PLAYER_DRAW_CALL,VA_PLAYER_DRAW,player_draw,
                           &ff_player_draw_through,image+RVA(VA_PLAYER_DRAW));
        at=image+RVA(VA_PLAYER_ALPHA);
        put_jump(replacement,at,player_alpha_bridge,sizeof(alpha));
        add(patches,&count,at,alpha,replacement,sizeof(alpha));
    }
    {
        const struct { uint32_t va; BYTE original[3]; BYTE add_reg; int adjustment; } thresholds[] = {
            {0x005a6062u,{0x83,0xc0,0x0a},0xc0,config->outfield_ordinary_catch_add},
            {0x005a5fcfu,{0x83,0xc7,0x05},0xc7,config->outfield_ordinary_catch_add},
            {0x005a604au,{0x83,0xe8,0x1e},0xc0,config->outfield_exceptional_catch_add},
            {0x005a5fcau,{0x83,0xef,0x1e},0xc7,config->outfield_exceptional_catch_add},
            {0x005c1fd9u,{0x83,0xc7,0x05},0xc7,config->close_ordinary_catch_add},
            {0x005c1fd4u,{0x83,0xef,0x19},0xc7,config->close_diving_catch_add}
        };
        for (i=0;i<sizeof(thresholds)/sizeof(thresholds[0]);++i) {
            const BYTE amount[] = {0x83,thresholds[i].add_reg,(BYTE)thresholds[i].adjustment};
            add(patches,&count,image+RVA(thresholds[i].va),thresholds[i].original,amount,sizeof(amount));
        }
    }
    if (config->disable_outfield_40m_bypass) {
        const BYTE branch[] = {0x74,0xb6};
        const BYTE nops[] = {0x90,0x90};
        add(patches,&count,image+RVA(VA_OUTFIELD_40M_BYPASS),branch,nops,sizeof(branch));
    }
    if (config->invert_high_catch_bonus) {
        /* EAX is the number of 4 m steps and EDI is the threshold so far.
         * Replace the two LEAs for EDI + 5*EAX with IMUL and LEA for EDI - 5*EAX. */
        const BYTE bonus[] = {0x8d,0x0c,0x38,0x8d,0x04,0x81};
        const BYTE penalty[] = {0x6b,0xc0,0xfb,0x8d,0x04,0x38};
        add(patches,&count,image+RVA(VA_OUTFIELD_HIGH_CATCH),bonus,penalty,sizeof(bonus));
    }
    if (config->disable_ordinary_keeper_bypass) {
        const BYTE force_pass[] = {0x8d,0x5f,0xff,0xeb,0x1e};
        const BYTE ordinary_close[] = {0xeb,0x1e,0x90,0x90,0x90};
        const BYTE attach[] = {0x8b,0x7e,0x04,0xe8,0x7a,0x7b,0xe4,0xff};
        BYTE *at = image+RVA(VA_KEEPER_CATCH_ATTACH);
        add(patches,&count,image+RVA(VA_SLIP_KEEPER_BYPASS),force_pass,ordinary_close,sizeof(force_pass));
        put_jump(replacement,at,keeper_attach_bridge,sizeof(attach));
        add(patches,&count,at,attach,replacement,sizeof(attach));
    }
    if (config->exceptional_agility_fix) {
        put_jump(replacement, image + RVA(VA_EXCEPTIONAL_GATE), FF_ExceptionalBridge, sizeof(exceptional));
        add(patches,&count,image+RVA(VA_EXCEPTIONAL_GATE),exceptional,replacement,sizeof(exceptional));
    }
    if (config->automatic_ground_dives_enabled) {
        BYTE nops[6] = {0x90,0x90,0x90,0x90,0x90,0x90};
        add(patches,&count,image+RVA(VA_DIVE_REJECT_4B),dive_reject_4b,nops,sizeof(nops));
        add(patches,&count,image+RVA(VA_DIVE_REJECT_4C),dive_reject_4c,nops,sizeof(nops));
        add(patches,&count,image+RVA(VA_DIVE_REJECT_4D),dive_reject_4d,nops,sizeof(nops));
        add(patches,&count,image+RVA(VA_DIVE_REJECT_4E),dive_reject_4e,nops,sizeof(nops));
        put_call(replacement,image+RVA(VA_ACTION_ELIGIBILITY_CALL),FF_ActionEligibilityHook);
        add(patches,&count,image+RVA(VA_ACTION_ELIGIBILITY_CALL),action_eligibility_call,replacement,sizeof(action_eligibility_call));
        put_call(replacement,image+RVA(VA_ACTION_REACH_CALL),FF_ActionReachHook);
        add(patches,&count,image+RVA(VA_ACTION_REACH_CALL),action_reach_call,replacement,sizeof(action_reach_call));
        put_call(replacement,image+RVA(VA_CANDIDATE_SCAN_CALL),FF_CandidateScanHook);
        add(patches,&count,image+RVA(VA_CANDIDATE_SCAN_CALL),candidate_scan_call,replacement,sizeof(candidate_scan_call));
    }
    if (config->automatic_ground_dives_enabled || config->spectacular_catches_enabled) {
        put_call(replacement,image+RVA(VA_CANDIDATE_APPEND_CALL),FF_CandidateAppendHook);
        add(patches,&count,image+RVA(VA_CANDIDATE_APPEND_CALL),candidate_append_call,replacement,sizeof(candidate_append_call));
    }
    if (config->missed_effort_thresholds_enabled || config->raw_agility_threshold_fix) {
        unsigned slide_min = config->missed_effort_thresholds_enabled ?
                             config->missed_slide_minimum_agility : 86u;
        unsigned dive_min = config->missed_effort_thresholds_enabled ?
                            config->missed_dive_minimum_agility : 82u;
        BYTE fixed_slide[] = {0x83,0xff,0};
        BYTE fixed_dive_gt[] = {0x83,0xff,0};
        BYTE fixed_dive_ge[] = {0x83,0xff,0};
        fixed_slide[2] = (BYTE)FF_RawThresholdForDecodedGreaterThan(slide_min ? slide_min - 1u : 0u);
        fixed_dive_gt[2] = (BYTE)FF_RawThresholdForDecodedGreaterThan(dive_min ? dive_min - 1u : 0u);
        fixed_dive_ge[2] = (BYTE)FF_RawThresholdForDecodedAtLeast(dive_min);
        add(patches,&count,image+RVA(0x005ac946u),raw85,fixed_slide,sizeof(raw85));
        add(patches,&count,image+RVA(0x005aca53u),raw81,fixed_dive_gt,sizeof(raw81));
        add(patches,&count,image+RVA(0x005acaebu),raw82,fixed_dive_ge,sizeof(raw82));
        add(patches,&count,image+RVA(0x005acbb4u),raw81,fixed_dive_gt,sizeof(raw81));
        add(patches,&count,image+RVA(0x005acc4fu),raw82,fixed_dive_ge,sizeof(raw82));
    }
    if (config->accuracy_offset_fix) {
        trampoline = VirtualAlloc(NULL, sizeof(accuracy) + 5, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!trampoline) goto fail;
        memcpy(trampoline, image + RVA(VA_ACCURACY), sizeof(accuracy));
        put_jump(trampoline + sizeof(accuracy), trampoline + sizeof(accuracy), image + RVA(VA_ACCURACY + sizeof(accuracy)), 5);
        if (!VirtualProtect(trampoline, sizeof(accuracy) + 5, PAGE_EXECUTE_READ, &ignored) ||
            !FlushInstructionCache(GetCurrentProcess(), trampoline, sizeof(accuracy) + 5)) goto fail;
        put_jump(replacement, image + RVA(VA_ACCURACY), FF_AccuracyHook, sizeof(accuracy));
        add(patches,&count,image+RVA(VA_ACCURACY),accuracy,replacement,sizeof(accuracy));
    }
    if (config->collision_accuracy_offset_fix) {
        put_jump(replacement,image+RVA(VA_COLLISION_ACCURACY),FF_CollisionAccuracyBridge,sizeof(collision_accuracy));
        add(patches,&count,image+RVA(VA_COLLISION_ACCURACY),collision_accuracy,replacement,sizeof(collision_accuracy));
    }
    if (config->arm_strength_divisor_enabled) {
        put_jump(replacement,image+RVA(VA_ARM_DIVISOR),FF_ArmStrengthBridge,sizeof(arm_divisor));
        add(patches,&count,image+RVA(VA_ARM_DIVISOR),arm_divisor,replacement,sizeof(arm_divisor));
    }
    if (config->uneven_bounce_enabled) {
        put_jump(replacement,image+RVA(VA_UNEVEN_GATE),FF_UnevenBounceGateBridge,sizeof(uneven_gate));
        add(patches,&count,image+RVA(VA_UNEVEN_GATE),uneven_gate,replacement,sizeof(uneven_gate));
        add_chainable_call(patches,&count,image,VA_GROUND_RESPONSE_CALL,VA_GROUND_RESPONSE,
                           FF_GroundResponseHook,&ff_ground_response_through,
                           image+RVA(VA_GROUND_RESPONSE));
    }
    if (config->lbw_decision_fix) {
        const struct { uint32_t site, target; const void *hook; void **through; void *native; } calls[] = {
            {VA_LBW_CALL,0x005d2c90u,FF_LbwHook,&ff_lbw_track_through,image+RVA(0x005d2c90u)},
            {VA_LBW_FIRST_CONTACT,0x0044b520u,FF_LbwFirstContact,&ff_lbw_first_contact_through,
             image+RVA(0x0044b520u)},
            {VA_LBW_SECOND_CONTACT,0x0044b520u,FF_LbwSecondContact,&ff_lbw_second_contact_through,
             image+RVA(0x0044b520u)},
            {VA_LBW_BAD_LINE_ROLL,0x006f8070u,lbw_bad_line_roll,&ff_lbw_bad_line_roll_through,NULL},
            {VA_LBW_CLEAR_ROLL,0x006f8070u,lbw_clear_roll,&ff_lbw_clear_roll_through,NULL}
        };
        ff_lbw_tls = TlsAlloc();
        if (ff_lbw_tls == TLS_OUT_OF_INDEXES) goto fail;
        for (i=0;i<sizeof(calls)/sizeof(calls[0]);++i)
            add_chainable_call(patches,&count,image,calls[i].site,calls[i].target,calls[i].hook,
                               calls[i].through,calls[i].native);
    }
    if (config->early_byes_enabled) {
        const struct { uint32_t site, target; const void *hook; } calls[] = {
            {VA_BYE_RESET_CALL,0x005a7980u,bye_reset},
            {VA_BYE_RELEASE_CALL,0x0056cee0u,bye_release},
            {VA_BYE_POSSESSION_CALL,0x0059eb10u,bye_possession},
            {VA_BYE_PREPARE_CALL,0x005ce620u,bye_prepare_bridge},
            {0x005b7b65u,0x005af450u,bye_native_throw_tick},
            {0x005af12eu,0x005ad6b0u,bye_throw_target},
            {0x005af4abu,0x005ad6b0u,bye_throw_target},
            {0x005af5d6u,0x005ad6b0u,bye_throw_target},
            {0x005ae815u,0x005aa3a0u,bye_throw_fallback},
            {0x005ae87au,0x005aa3a0u,bye_throw_fallback},
            {0x005c2bc2u,0x005d5c00u,bye_keeper_break_wicket},
            {0x005d5bf1u,0x005d55b0u,bye_wicket_impact},
            {0x005d5e2fu,0x005d55b0u,bye_wicket_impact},
            {0x00418c06u,0x005cf740u,bye_check_runout},
            {0x005aee30u,0x005cf740u,bye_check_runout},
            {0x005d570du,0x005cf740u,bye_check_runout},
            {0x005cf8c0u,0x0055dd00u,bye_grounded_striker},
            {0x005cf8d5u,0x0055dd00u,bye_grounded_non_striker},
            {0x005cf9a6u,0x0059eb10u,bye_publish_runout},
            {0x005cf9f1u,0x0059eb10u,bye_publish_safe}
        };
        const BYTE gate[] = {0x80,0xb8,0x68,0x01,0x00,0x00,0x00,0x75,0x06};
        const BYTE take[] = {0x83,0xc4,0x04,0xe8,0x32,0xd9,0xe4,0xff};
        const BYTE ready[] = {0x8b,0x4e,0x04,0xe8,0x35,0x9e,0xfd,0xff};
        const BYTE keeper_finish[] = {0xa2,0x00,0x17,0x9e,0x00};
        const BYTE miss_end[] = {0xe8,0x57,0x01,0xff,0xff,0xc6,0x86,0x60,0x01,0x00,0x00,0x00};
        const BYTE score[] = {0x5b,0x5f,0x5e,0x5d,0x83,0xc4,0x04,0xe9,0xf6,0xfa,0xff,0xff};
        BYTE expected[5];
        for (i=0;i<sizeof(calls)/sizeof(calls[0]);++i) {
            BYTE *at=image+RVA(calls[i].site);
            put_call(expected,at,image+RVA(calls[i].target));
            put_call(replacement,at,calls[i].hook);
            add(patches,&count,at,expected,replacement,sizeof(expected));
        }
        /* The ball-clock tick, shared with Reborn's DRS and free-hit limit. */
        add_chainable_call(patches,&count,image,0x0041885eu,0x00596a10u,bye_scoring_tick,
                           &ff_bye_score_tick_through,image+RVA(0x00596a10u));
        put_jump(replacement,image+RVA(VA_BYE_GATE_TAIL),bye_gate_bridge,sizeof(gate));
        add(patches,&count,image+RVA(VA_BYE_GATE_TAIL),gate,replacement,sizeof(gate));
        put_jump(replacement,image+RVA(VA_BYE_KEEPER_TAKE),bye_keeper_take_bridge,sizeof(take));
        add(patches,&count,image+RVA(VA_BYE_KEEPER_TAKE),take,replacement,sizeof(take));
        put_jump(replacement,image+RVA(VA_BYE_KEEPER_READY),bye_keeper_ready_bridge,sizeof(ready));
        add(patches,&count,image+RVA(VA_BYE_KEEPER_READY),ready,replacement,sizeof(ready));
        put_jump(replacement,image+RVA(0x005be380u),bye_keeper_finish_bridge,sizeof(keeper_finish));
        add(patches,&count,image+RVA(0x005be380u),keeper_finish,replacement,sizeof(keeper_finish));
        put_jump(replacement,image+RVA(0x005bdfd4u),bye_miss_end_bridge,sizeof(miss_end));
        add(patches,&count,image+RVA(0x005bdfd4u),miss_end,replacement,sizeof(miss_end));
        put_jump(replacement,image+RVA(0x005d140eu),bye_score_bridge,sizeof(score));
        add(patches,&count,image+RVA(0x005d140eu),score,replacement,sizeof(score));
    }
    if (config->early_byes_enabled || config->batsman_speed_enabled) {
        BYTE expected[5];
        BYTE *at=image+RVA(VA_FIRST_RUN_CALL);
        put_call(expected,at,image+RVA(0x005cfc80u));
        put_call(replacement,at,config->early_byes_enabled?first_running_phase:running_phase);
        add(patches,&count,at,expected,replacement,sizeof(expected));
    }
    if (config->batsman_speed_enabled) {
        const uint32_t phase_calls[] = {0x5cfe04u,0x5d0043u,0x5d00ddu,0x5d01aeu,
                     0x5d04c6u,0x5d05e7u,0x5d06dau};
        BYTE expected[5];
        for (i=0;i<sizeof(phase_calls)/sizeof(phase_calls[0]);++i) {
            BYTE *at=image+RVA(phase_calls[i]);
            put_call(expected,at,image+RVA(0x005cfc80u));
            put_call(replacement,at,running_phase);
            add(patches,&count,at,expected,replacement,5);
        }
        const uint32_t calls[] = {0x5cec78u,0x5cecc8u,0x5cdda2u,0x5d08f4u};
        const uint32_t targets[] = {0x53d9f0u,0x5ce8a0u,0x53d5e0u,0x53d5e0u};
        const void *hooks[] = {running_animation,running_motion,running_rate,running_rate};
        for (i=0;i<4;++i) {
            BYTE *at=image+RVA(calls[i]);
            put_call(expected,at,image+RVA(targets[i]));
            put_call(replacement,at,hooks[i]);
            add(patches,&count,at,expected,replacement,5);
        }
    }
    if (!count) { InterlockedExchange(&ff_status, 1); say("No fielding patches selected; plugin loaded without code changes."); return TRUE; }
    for (i = 0; i < count; ++i) if (memcmp(patches[i].at, patches[i].expected, patches[i].size)) {
        FF_Patch *p = &patches[i];
        /* A call site only: another plugin's module already redirected this
         * call. Hook over it and call that plugin instead of the native target. */
        if (p->through && p->size == 5 &&
            (p->chained = FF_ForeignCallTarget(p->at,image,pe->OptionalHeader.SizeOfImage,
                                               &p->chained_owner)) != NULL) {
            char name[MAX_PATH];
            memcpy(p->expected,p->at,5);
            ++chained;
            snprintf(line,sizeof(line),"CHAINED: call at RVA 0x%08lx is already hooked by %s (RVA 0x%08lx there); the FieldingFixes hook calls it instead of the native target.",
                     (unsigned long)(p->at - image),
                     module_base_name(p->chained_owner,name,sizeof(name)),
                     (unsigned long)((BYTE *)p->chained - (BYTE *)p->chained_owner));
            say(line);
            continue;
        }
        snprintf(line,sizeof(line),"NOT APPLIED: incompatible or already-hooked code at RVA 0x%08lx.",
                 (unsigned long)(p->at - image)); say(line); goto fail;
    }
    for (i = 0; i < count; ++i) {
        if (!VirtualProtect(patches[i].at, patches[i].size, PAGE_EXECUTE_READWRITE, &patches[i].protection)) goto fail;
        ++writable;
    }
    ff_accuracy_trampoline = trampoline;
    ff_accuracy_original = (FF_Accuracy)trampoline;
    /* Publish each chained target before the call that reaches its hook. */
    for (i = 0; i < count; ++i) if (patches[i].chained) *patches[i].through = patches[i].chained;
    for (i = 0; i < count; ++i) memcpy(patches[i].at, patches[i].replacement, patches[i].size);
    for (i = count; i > 0; --i) {
        FlushInstructionCache(GetCurrentProcess(), patches[i-1].at, patches[i-1].size);
        VirtualProtect(patches[i-1].at, patches[i-1].size, patches[i-1].protection, &ignored);
    }
    snprintf(line,sizeof(line),"APPLIED: reaction=%s/%lums/keeper-and-slips-exempt, exceptional=%s@5AA0EA, auto-ground-dives=%s/p=%.3f/reach=%.2f/minA=%lu, spectacular-catches=%s/weight=%.2f, missed-efforts=%s/diveA=%lu/slideA=%lu, raw-thresholds=%s, accuracy=%s, collision-accuracy=%s, arm-divisor=%s/%lu, uneven-bounce=%s/p=%.3f/min=%.3fmps/max-horizontal=%.3f.",
             config->reaction_enabled?"on":"off",(unsigned long)config->reaction_delay_ms,
             config->exceptional_agility_fix?"on":"off",
             config->automatic_ground_dives_enabled?"on":"off",config->automatic_ground_dive_chance,
             config->automatic_ground_dive_reach,(unsigned long)config->automatic_ground_dive_minimum_agility,
             config->spectacular_catches_enabled?"on":"off",config->spectacular_catch_weight,
             config->missed_effort_thresholds_enabled?"on":"off",
             (unsigned long)config->missed_dive_minimum_agility,
             (unsigned long)config->missed_slide_minimum_agility,
             config->raw_agility_threshold_fix?"on":"off",
             config->accuracy_offset_fix?"on":"off",config->collision_accuracy_offset_fix?"on":"off",
             config->arm_strength_divisor_enabled?"on":"off",(unsigned long)config->arm_strength_divisor,
             config->uneven_bounce_enabled?"on":"off",config->uneven_bounce_probability,
             config->uneven_bounce_minimum_horizontal_speed,
             config->uneven_bounce_horizontal_speed_fraction);
    say(line);
    snprintf(line,sizeof(line),"Batsman running speed: %s; M=%.3f+decoded fielding Speed/%.3f; starts, runs, turns, stops, dives/slides, deadlines and rate resets.",
             config->batsman_speed_enabled?"APPLIED":"disabled",
             config->batsman_speed_base,config->batsman_speed_divisor);
    say(line);
    say("Run-out grounding: native 0.25m checks; removed height patch is not installed.");
    if (config->early_byes_enabled) {
        snprintf(line,sizeof(line),"Early byes: APPLIED; %.0fms window, %.0fms hard limit; keeper run-outs and deferred routine scoring.",
                 config->bye_window_ms,config->bye_hard_limit_ms);
        say(line);
    } else say("Early byes: disabled in INI.");
    snprintf(line,sizeof(line),"Catching thresholds: outfield ordinary=%+d exceptional=%+d; close ordinary=%+d dive=%+d; 40m bypass=%s; ordinary keeper bypass=%s; high catch height term=%s.",
             config->outfield_ordinary_catch_add,config->outfield_exceptional_catch_add,
             config->close_ordinary_catch_add,config->close_diving_catch_add,
             config->disable_outfield_40m_bypass?"off":"on",
             config->disable_ordinary_keeper_bypass?"off":"on",
             config->invert_high_catch_bonus?"-5 per 4m":"+5 per 4m");
    say(line);
    if (config->batter_transparency >= 0 || config->keeper_transparency >= 0) {
        snprintf(line,sizeof(line),"Camera transparency: batter=%.1f%%, keeper=%.1f%%; negative uses stock. Behind Batsman and Flip only.",
                 config->batter_transparency,config->keeper_transparency);
        say(line);
    }
    snprintf(line,sizeof(line),"LBW decision fix: %s; ball radii=0/0.04m; pitching>=-0.11m, played-shot impact=[-0.11,+0.11]m; normal+lines=95%%, wide-only+lines=45%%, either contact+rejected lines=1.5%%, no contact=0%%; log=%s.",
             config->lbw_decision_fix?"APPLIED":"disabled/native",config->log_lbw_decisions?"on":"off");
    say(line);
    if (chained) {
        snprintf(line,sizeof(line),"Plugin compatibility: %lu call site(s) chained through another plugin's hooks.",
                 (unsigned long)chained);
        say(line);
    }
    InterlockedExchange(&ff_status, 1);
    return TRUE;
fail:
    while (writable) { --writable; VirtualProtect(patches[writable].at,patches[writable].size,patches[writable].protection,&ignored); }
    if (trampoline) VirtualFree(trampoline,0,MEM_RELEASE);
    if (ff_lbw_tls != TLS_OUT_OF_INDEXES) { TlsFree(ff_lbw_tls); ff_lbw_tls = TLS_OUT_OF_INDEXES; }
    ff_accuracy_original = NULL; ff_accuracy_trampoline = NULL; InterlockedExchange(&ff_status,-1);
    say("NOT APPLIED: original executable bytes were retained."); return FALSE;
}

LONG FF_Status(void) { return InterlockedCompareExchange(&ff_status,0,0); }
DWORD FF_ReactionDelayMs(void) { return ff_config.reaction_delay_ms; }
DWORD FF_ArmStrengthDivisor(void) { return ff_config.arm_strength_divisor; }
