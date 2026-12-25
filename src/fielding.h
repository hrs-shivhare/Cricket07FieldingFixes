#ifndef C07_FIELDING_FIXES_H
#define C07_FIELDING_FIXES_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

typedef void (*FF_Log)(const char *line);

typedef struct FF_KeeperPosition {
    float depth_behind_stumps;
    float off_side_offset;
} FF_KeeperPosition;

typedef struct FF_Config {
    BOOL reaction_enabled;
    DWORD reaction_delay_ms;
    BOOL exceptional_agility_fix;
    BOOL raw_agility_threshold_fix;
    BOOL automatic_ground_dives_enabled;
    float automatic_ground_dive_chance;
    float automatic_ground_dive_reach;
    DWORD automatic_ground_dive_minimum_agility;
    BOOL spectacular_catches_enabled;
    float spectacular_catch_weight;
    BOOL missed_effort_thresholds_enabled;
    DWORD missed_dive_minimum_agility;
    DWORD missed_slide_minimum_agility;
    BOOL accuracy_offset_fix;
    BOOL collision_accuracy_offset_fix;
    BOOL arm_strength_divisor_enabled;
    DWORD arm_strength_divisor;
    BOOL uneven_bounce_enabled;
    float uneven_bounce_probability;
    float uneven_bounce_minimum_horizontal_speed;
    float uneven_bounce_horizontal_speed_fraction;
    BOOL log_contacts;
    BOOL batsman_speed_enabled;
    float batsman_speed_base;
    float batsman_speed_divisor;
    BOOL lbw_decision_fix;
    BOOL log_lbw_decisions;
    FF_KeeperPosition keeper_positions[3]; /* Slow/spin, medium, fast. */
    float batter_transparency;
    float keeper_transparency;
    int outfield_ordinary_catch_add;
    int outfield_exceptional_catch_add;
    int close_ordinary_catch_add;
    int close_diving_catch_add;
    BOOL disable_outfield_40m_bypass;
    BOOL disable_ordinary_keeper_bypass;
    BOOL invert_high_catch_bonus;
    BOOL early_byes_enabled;
    float bye_window_ms;
    float bye_hard_limit_ms;
} FF_Config;

/* Public API for other plugins (exported by name from the ASI, see README).
 * Bump FF_API_VERSION when an export or FF_LbwEvaluation changes. New fields
 * are only ever appended; the caller sets size to the size it knows. */
#define FF_API_VERSION 1

typedef struct FF_LbwEvaluation {
    uint32_t size;          /* In: sizeof(FF_LbwEvaluation) as the caller knows it. */
    uint32_t api_version;   /* Out: FF_API_VERSION. */
    int32_t contact_pass;   /* 0 none, 1 centre line (0 m ball), 2 only the 0.04 m ball. */
    int32_t pitching_ok;    /* Pitched at or beyond -0.11 m, signed toward off. */
    int32_t impact_ok;      /* Impact within +/-0.11 m (not waived by a leave). */
    int32_t leaving;        /* No shot offered: the impact line is waived. */
    int32_t lines_ok;       /* pitching_ok && (impact_ok || leaving). */
    int32_t bowling_end;    /* +1 or -1, as the game stores it. */
    int32_t left_handed;    /* 1 for a left-handed striker. */
    float pitch_x;          /* World x of the pitching point. */
    float impact_x;         /* World x of the pad impact. */
    float chance;           /* Out probability FieldingFixes' umpire would use. */
} FF_LbwEvaluation;

/* Runs the same tracker call and stump-contact passes as the LBW hook, but
 * draws no random number and changes no match state. Returns 1 when *out was
 * filled, 0 when the LBW fix is off, out->size is too small or the call fails. */
int __attribute__((cdecl)) FF_EvaluateLbw(void *path, const float *impact, FF_LbwEvaluation *out);
BOOL FF_LbwFixEnabled(void);

/* Current target of an E8 rel32 call at site when it lies in executable
 * image memory of another loaded module: not the game image and not this
 * plugin. NULL otherwise. owner receives that module. */
void *FF_ForeignCallTarget(const BYTE *site, const BYTE *image, size_t image_size, HMODULE *owner);

BOOL FF_Install(BYTE *image, const FF_Config *config, FF_Log log);
LONG FF_Status(void);
DWORD FF_ReactionDelayMs(void);
DWORD FF_ArmStrengthDivisor(void);

/* Exposed for the native fixture and for documenting the exact corrections. */
int FF_ShouldRejectExceptional(float random01, unsigned decoded_agility);
float FF_CorrectAccuracyOffset(float random01, unsigned decoded_accuracy);
float FF_CorrectCollisionAccuracyOffset(float random01, unsigned decoded_accuracy);
unsigned FF_RawThresholdForDecodedGreaterThan(unsigned decoded_threshold);
unsigned FF_RawThresholdForDecodedAtLeast(unsigned decoded_threshold);
unsigned FF_ArmStrengthContribution(unsigned decoded_arm_strength, unsigned divisor);
int FF_UnevenBounceSucceeds(float random01, float probability);
int FF_UnevenBounceHorizontalEligible(float horizontal_x, float horizontal_z,
                                      float minimum_horizontal_speed);
float FF_UnevenBounceFraction(float random01, float maximum_fraction);
float FF_UnevenBounceVelocity(float native_vertical_velocity, float horizontal_x,
                              float horizontal_z, float horizontal_speed_fraction);
int FF_IsAutomaticGroundDiveAction(unsigned action);
int FF_IsOrdinaryGroundAction(unsigned action);
int FF_IsSpectacularCatchAction(unsigned action);
unsigned FF_WeightedCopies(float random01, float weight);
int FF_LbwLineEligible(float pitch_x, float impact_x, int bowling_end,
                       unsigned left_handed, int leaving);
float FF_LbwChance(unsigned contact_pass, int line_eligible);
int __attribute__((cdecl)) FF_LbwHook(void *incoming, float native_first_radius,
                                     float native_second_radius, const float *impact);
int __attribute__((cdecl)) FF_LbwFirstContact(const float *stump, const float *ball);
int __attribute__((cdecl)) FF_LbwSecondContact(const float *stump, const float *ball);
int __attribute__((cdecl)) FF_LbwDecisionComplete(float native_probability);
void FF_StartReaction(void);
int FF_ReactionPending(void);
int FF_ShouldRejectExceptionalBridge(void *manager);
float *__attribute__((thiscall)) FF_AccuracyHook(void *manager, float *target);
void __attribute__((thiscall)) FF_ContactHook(void *contact_system, uint32_t first, uint32_t second);
void FF_FieldingUpdateBridge(void);
void FF_SelectorBridge(void);
void FF_ExceptionalBridge(void);
void FF_CollisionAccuracyBridge(void);
void FF_ArmStrengthBridge(void);
int FF_ShouldStartUnevenBounce(void *ball);
void __attribute__((cdecl)) FF_GroundResponseHook(void *ball, void *surface, float impact_time);
void FF_UnevenBounceGateBridge(void);
int __attribute__((thiscall)) FF_ActionEligibilityHook(void *manager, unsigned action, float angle);
float __attribute__((thiscall)) FF_ActionReachHook(void *manager, unsigned action);
void __attribute__((thiscall)) FF_CandidateAppendHook(void *list, const int *candidate);
void __attribute__((thiscall)) FF_CandidateScanHook(void *manager, void *list);

#endif
