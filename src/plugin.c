#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "fielding.h"

static HMODULE module_self;
static volatile LONG initialized;

static void log_line(const char *line) {
    WCHAR path[32768]; SYSTEMTIME time; HANDLE file; DWORD n,written; char prefix[48];
    n=GetModuleFileNameW(module_self,path,sizeof(path)/sizeof(path[0]));
    if(!n || n>=sizeof(path)/sizeof(path[0])) return;
    while(n && path[n-1]!=L'\\' && path[n-1]!=L'/') --n;
    if(n+sizeof(L"Cricket07FieldingFixes.log")/sizeof(WCHAR)>sizeof(path)/sizeof(path[0])) return;
    memcpy(path+n,L"Cricket07FieldingFixes.log",sizeof(L"Cricket07FieldingFixes.log"));
    file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE) return;
    GetLocalTime(&time); snprintf(prefix,sizeof(prefix),"[%04u-%02u-%02u %02u:%02u:%02u] ",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond);
    WriteFile(file,prefix,(DWORD)strlen(prefix),&written,NULL); WriteFile(file,line,(DWORD)strlen(line),&written,NULL); WriteFile(file,"\r\n",2,&written,NULL); CloseHandle(file);
}

static BOOL section_flag(const WCHAR *path,const WCHAR *section,const WCHAR *key,BOOL fallback) {
    WCHAR value[32]; DWORD n=GetPrivateProfileStringW(section,key,fallback?L"1":L"0",value,32,path);
    if(!n) return fallback; return wcstol(value,NULL,10)!=0;
}
static BOOL flag(const WCHAR *path,const WCHAR *key,BOOL fallback) {
    return section_flag(path,L"FieldingFixes",key,fallback);
}
static float section_real(const WCHAR *path,const WCHAR *section,const WCHAR *key,float fallback,float minimum,float maximum) {
    WCHAR value[64],*end; double parsed;
    DWORD n=GetPrivateProfileStringW(section,key,L"",value,(DWORD)(sizeof(value)/sizeof(value[0])),path);
    if(!n) return fallback;
    parsed=wcstod(value,&end);
    while(*end==L' '||*end==L'\t') ++end;
    if(end==value||*end||!isfinite(parsed)||parsed<minimum||parsed>maximum) {
        char line[192];
        snprintf(line,sizeof(line),"WARNING: floating-point INI value is invalid or outside %.2f..%.2f; using %.2f.",minimum,maximum,fallback);
        log_line(line); return fallback;
    }
    return (float)parsed;
}
static float real_value(const WCHAR *path,const WCHAR *key,float fallback,float minimum,float maximum) {
    return section_real(path,L"FieldingFixes",key,fallback,minimum,maximum);
}
static DWORD integer_value(const WCHAR *path,const WCHAR *key,DWORD fallback,DWORD minimum,DWORD maximum) {
    WCHAR value[64],*end; unsigned long parsed;
    DWORD n=GetPrivateProfileStringW(L"FieldingFixes",key,L"",value,(DWORD)(sizeof(value)/sizeof(value[0])),path);
    if(!n) return fallback;
    parsed=wcstoul(value,&end,10);
    while(*end==L' '||*end==L'\t') ++end;
    if(end==value||*end||parsed<minimum||parsed>maximum) {
        char line[192];
        snprintf(line,sizeof(line),"WARNING: integer INI value is invalid or outside %lu..%lu; using %lu.",
                 (unsigned long)minimum,(unsigned long)maximum,(unsigned long)fallback);
        log_line(line); return fallback;
    }
    return (DWORD)parsed;
}
static int catching_adjustment(const WCHAR *path,const WCHAR *key,int fallback) {
    WCHAR value[32],*end;
    DWORD n=GetPrivateProfileStringW(L"Catching",key,L"",value,32,path);
    if(!n) return fallback;
    long parsed=wcstol(value,&end,10);
    while(*end==L' '||*end==L'\t') ++end;
    if(end==value||*end||parsed < -100||parsed > 100) {
        char line[160];
        snprintf(line,sizeof(line),"WARNING: %ls must be a whole number from -100 to 100. Using %+d.",key,fallback);
        log_line(line);
        return fallback;
    }
    return (int)parsed;
}
static FF_Config read_config(void) {
    WCHAR path[32768];
    FF_Config c={
        .reaction_enabled=TRUE,.reaction_delay_ms=200,
        .exceptional_agility_fix=TRUE,.raw_agility_threshold_fix=TRUE,
        .automatic_ground_dives_enabled=TRUE,.automatic_ground_dive_chance=0.50f,
        .automatic_ground_dive_reach=3.25f,.automatic_ground_dive_minimum_agility=70,
        .spectacular_catches_enabled=TRUE,.spectacular_catch_weight=2.0f,
        .missed_effort_thresholds_enabled=TRUE,.missed_dive_minimum_agility=70,
        .missed_slide_minimum_agility=75,.accuracy_offset_fix=TRUE,
        .collision_accuracy_offset_fix=TRUE,.arm_strength_divisor_enabled=TRUE,
        .arm_strength_divisor=5,.uneven_bounce_enabled=TRUE,
        .uneven_bounce_probability=0.2f,.uneven_bounce_minimum_horizontal_speed=5.0f,
        .uneven_bounce_horizontal_speed_fraction=0.2f,.log_contacts=FALSE,
        .batsman_speed_enabled=TRUE,.batsman_speed_base=0.525f,.batsman_speed_divisor=200.0f,
        .lbw_decision_fix=TRUE,.log_lbw_decisions=TRUE,
        .keeper_positions={{.98f,.42f},{5.98f,.52f},{9.48f,.52f}},
        .batter_transparency=-1.0f,.keeper_transparency=-1.0f,
        .outfield_ordinary_catch_add=-5,.outfield_exceptional_catch_add=-30,
        .close_ordinary_catch_add=5,.close_diving_catch_add=-25,
        .disable_outfield_40m_bypass=TRUE,.disable_ordinary_keeper_bypass=TRUE
    };
    DWORD n; unsigned long delay,divisor;
    n=GetModuleFileNameW(module_self,path,sizeof(path)/sizeof(path[0]));
    if(!n || n>=sizeof(path)/sizeof(path[0])) { log_line("WARNING: config path unavailable; using defaults."); return c; }
    while(n && path[n-1]!=L'\\' && path[n-1]!=L'/') --n;
    memcpy(path+n,L"Cricket07FieldingFixes.ini",sizeof(L"Cricket07FieldingFixes.ini"));
    c.reaction_enabled=flag(path,L"ReactionDelayEnabled",TRUE);
    delay=GetPrivateProfileIntW(L"FieldingFixes",L"ReactionDelayMs",200,path); if(delay>2000) delay=2000; c.reaction_delay_ms=(DWORD)delay;
    c.exceptional_agility_fix=flag(path,L"ExceptionalEffortAgilityFix",TRUE);
    c.raw_agility_threshold_fix=flag(path,L"RawAgilityThresholdFix",TRUE);
    c.automatic_ground_dives_enabled=flag(path,L"AutomaticGroundDivesEnabled",TRUE);
    c.automatic_ground_dive_chance=real_value(path,L"AutomaticGroundDiveChance",0.50f,0.0f,1.0f);
    c.automatic_ground_dive_reach=real_value(path,L"AutomaticGroundDiveReach",3.25f,1.0f,6.0f);
    c.automatic_ground_dive_minimum_agility=integer_value(path,L"AutomaticGroundDiveMinimumAgility",70,1,100);
    c.spectacular_catches_enabled=flag(path,L"SpectacularCatchesEnabled",TRUE);
    c.spectacular_catch_weight=real_value(path,L"SpectacularCatchWeight",2.0f,1.0f,4.0f);
    c.missed_effort_thresholds_enabled=flag(path,L"MissedEffortThresholdsEnabled",TRUE);
    c.missed_dive_minimum_agility=integer_value(path,L"MissedDiveMinimumAgility",70,1,100);
    c.missed_slide_minimum_agility=integer_value(path,L"MissedSlideMinimumAgility",75,1,100);
    c.accuracy_offset_fix=flag(path,L"AccuracyOffsetFix",TRUE);
    c.collision_accuracy_offset_fix=flag(path,L"CollisionAccuracyOffsetFix",TRUE);
    c.arm_strength_divisor_enabled=flag(path,L"ArmStrengthDivisorEnabled",TRUE);
    divisor=GetPrivateProfileIntW(L"FieldingFixes",L"ArmStrengthDivisor",5,path);
    if(divisor<1 || divisor>100) { log_line("WARNING: ArmStrengthDivisor must be 1..100; using 5."); divisor=5; }
    c.arm_strength_divisor=(DWORD)divisor;
    c.uneven_bounce_enabled=flag(path,L"UnevenBounceEnabled",TRUE);
    c.uneven_bounce_probability=real_value(path,L"UnevenBounceProbability",0.2f,0.0f,1.0f);
    c.uneven_bounce_minimum_horizontal_speed=real_value(path,L"UnevenBounceMinimumHorizontalSpeed",5.0f,0.0f,100.0f);
    c.uneven_bounce_horizontal_speed_fraction=real_value(path,L"UnevenBounceHorizontalSpeedPercent",0.2f,0.0f,1.0f);
    c.log_contacts=flag(path,L"LogContacts",FALSE);
    c.batsman_speed_enabled=flag(path,L"BatsmanRunningSpeedEnabled",TRUE);
    c.batsman_speed_base=real_value(path,L"BatsmanRunningBaseMultiplier",0.525f,0.1f,2.0f);
    c.batsman_speed_divisor=real_value(path,L"BatsmanRunningSpeedDivisor",200.0f,100.0f,1000.0f);
    c.lbw_decision_fix=flag(path,L"LBWDecisionFix",TRUE);
    c.log_lbw_decisions=flag(path,L"LogLBWDecisions",TRUE);
    const WCHAR *const depth_keys[] = {L"SlowDepthBehindStumps",L"MediumDepthBehindStumps",L"FastDepthBehindStumps"};
    const WCHAR *const offset_keys[] = {L"SlowOffSideOffset",L"MediumOffSideOffset",L"FastOffSideOffset"};
    for (unsigned i=0; i<3; ++i) {
        FF_KeeperPosition *position = &c.keeper_positions[i];
        position->depth_behind_stumps=section_real(path,L"KeeperPosition",depth_keys[i],
                                                    position->depth_behind_stumps,0.0f,50.0f);
        position->off_side_offset=section_real(path,L"KeeperPosition",offset_keys[i],
                                                position->off_side_offset,-10.0f,10.0f);
    }
    c.batter_transparency=section_real(path,L"CameraTransparency",L"BatterTransparency",-1.0f,-1.0f,100.0f);
    c.keeper_transparency=section_real(path,L"CameraTransparency",L"KeeperTransparency",-1.0f,-1.0f,100.0f);
    c.outfield_ordinary_catch_add=catching_adjustment(path,L"OutfieldOrdinaryThresholdAdd",-5);
    c.outfield_exceptional_catch_add=catching_adjustment(path,L"OutfieldExceptionalThresholdAdd",-30);
    c.close_ordinary_catch_add=catching_adjustment(path,L"CloseOrdinaryThresholdAdd",5);
    c.close_diving_catch_add=catching_adjustment(path,L"CloseDivingThresholdAdd",-25);
    c.disable_outfield_40m_bypass=section_flag(path,L"Catching",L"DisableOutfield40mBypass",TRUE);
    c.disable_ordinary_keeper_bypass=section_flag(path,L"Catching",L"DisableOrdinaryKeeperBypass",TRUE);
    c.invert_high_catch_bonus=section_flag(path,L"Catching",L"InvertHighCatchBonus",TRUE);
    c.early_byes_enabled=section_flag(path,L"Running",L"EarlyByesEnabled",TRUE);
    c.bye_window_ms=section_real(path,L"Running",L"ByeWindowMs",750.0f,0.0f,60000.0f);
    c.bye_hard_limit_ms=section_real(path,L"Running",L"ByeHardLimitMs",1500.0f,0.0f,60000.0f);
    return c;
}

void InitializeASI(void) {
    FF_Config c; char line[640];
    if(InterlockedCompareExchange(&initialized,1,0)) return;
    log_line("Cricket07FieldingFixes 1.24 initializing for the stock x86 Cricket07.exe layout.");
    c=read_config();
    snprintf(line,sizeof(line),"Config: reaction=%d/%lums, exceptional=%d, raw-agility=%d, auto-ground-dives=%d/p=%.3f/reach=%.2f/minA=%lu, spectacular-catches=%d/weight=%.2f, missed-efforts=%d/diveA=%lu/slideA=%lu, accuracy=%d, collision-accuracy=%d, arm-divisor=%s/%lu, uneven-bounce=%s/p=%.3f/min=%.3fmps/max-horizontal=%.3f.",
             c.reaction_enabled,(unsigned long)c.reaction_delay_ms,c.exceptional_agility_fix,c.raw_agility_threshold_fix,
             c.automatic_ground_dives_enabled,c.automatic_ground_dive_chance,c.automatic_ground_dive_reach,
             (unsigned long)c.automatic_ground_dive_minimum_agility,
             c.spectacular_catches_enabled,c.spectacular_catch_weight,c.missed_effort_thresholds_enabled,
             (unsigned long)c.missed_dive_minimum_agility,(unsigned long)c.missed_slide_minimum_agility,
             c.accuracy_offset_fix,c.collision_accuracy_offset_fix,c.arm_strength_divisor_enabled?"on":"off",
             (unsigned long)c.arm_strength_divisor,c.uneven_bounce_enabled?"on":"off",
             c.uneven_bounce_probability,c.uneven_bounce_minimum_horizontal_speed,
             c.uneven_bounce_horizontal_speed_fraction);
    log_line(line);
    FF_Install((BYTE *)GetModuleHandleW(NULL),&c,log_line);
}
LONG GetFieldingFixesStatus(void) { return FF_Status(); }
DWORD GetFieldingFixesReactionDelayMs(void) { return FF_ReactionDelayMs(); }
DWORD GetFieldingFixesArmStrengthDivisor(void) { return FF_ArmStrengthDivisor(); }
DWORD GetFieldingFixesApiVersion(void) { return FF_API_VERSION; }
BOOL GetFieldingFixesLbwFixEnabled(void) { return FF_LbwFixEnabled(); }
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved) { (void)reserved; if(reason==DLL_PROCESS_ATTACH){module_self=module;DisableThreadLibraryCalls(module);} return TRUE; }
