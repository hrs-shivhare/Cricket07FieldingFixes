#include "../src/fielding.h"
#include "foreign_hook.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static unsigned checks, failures;
static void check(int ok,const char *what) { ++checks; if(!ok){++failures;fprintf(stderr,"FAIL: %s\n",what);} }
static BYTE *map_file(const char *path,size_t *size) {
    FILE *f=fopen(path,"rb"); BYTE *disk=NULL,*mapped=NULL; IMAGE_DOS_HEADER *dos; IMAGE_NT_HEADERS32 *pe; IMAGE_SECTION_HEADER *s; long n;
    if(!f) return NULL; if(fseek(f,0,SEEK_END)||(n=ftell(f))<64||fseek(f,0,SEEK_SET)) goto done;
    disk=malloc((size_t)n); if(!disk||fread(disk,1,(size_t)n,f)!=(size_t)n) goto done;
    dos=(IMAGE_DOS_HEADER *)disk; if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<64||(size_t)dos->e_lfanew+sizeof(*pe)>(size_t)n) goto done;
    pe=(IMAGE_NT_HEADERS32 *)(disk+dos->e_lfanew); if(pe->Signature!=IMAGE_NT_SIGNATURE||pe->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC) goto done;
    *size=pe->OptionalHeader.SizeOfImage;
    mapped=VirtualAlloc(NULL,*size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if(!mapped) goto done;
    memcpy(mapped,disk,pe->OptionalHeader.SizeOfHeaders); s=IMAGE_FIRST_SECTION(pe);
    for(unsigned i=0;i<pe->FileHeader.NumberOfSections;++i) { if((uint64_t)s[i].PointerToRawData+s[i].SizeOfRawData>(uint64_t)n) goto bad; memcpy(mapped+s[i].VirtualAddress,disk+s[i].PointerToRawData,s[i].SizeOfRawData); }
    goto done;
bad: VirtualFree(mapped,0,MEM_RELEASE);mapped=NULL;
done: free(disk);fclose(f);return mapped;
}
static char bye_wicket_log[440], bye_scoring_log[160];
static unsigned bye_wicket_log_count;
static char lbw_log[320], chained_log[4096], refused_log[200];
static unsigned chained_log_count;
static void quiet(const char *s) {
    if (!strncmp(s,"LBW: ",5)) snprintf(lbw_log,sizeof(lbw_log),"%s",s);
    if (!strncmp(s,"CHAINED: ",9)) {
        const size_t used=strlen(chained_log);
        ++chained_log_count;
        if (strstr(s,"already hooked by foreign_hook.dll")) snprintf(chained_log+used,sizeof(chained_log)-used,"%s\n",s);
    }
    if (strstr(s,"NOT APPLIED: incompatible")) snprintf(refused_log,sizeof(refused_log),"%s",s);
    if (strstr(s,"Early byes wicket:")) {
        ++bye_wicket_log_count;
        snprintf(bye_wicket_log,sizeof(bye_wicket_log),"%s",s);
    }
    if (strstr(s,"Early byes scoring:")) snprintf(bye_scoring_log,sizeof(bye_scoring_log),"%s",s);
}
typedef void (__attribute__((thiscall)) *Placement)(void *,float *);
static void *placed_actor;
static float placed_position[3];

static void __attribute__((thiscall)) capture_placement(void *actor,float *position) {
    placed_actor=actor;
    memcpy(placed_position,position,sizeof(placed_position));
}

static void test_keeper_position(BYTE *image,const BYTE *before,const FF_Config *config) {
    const float native_depths[]={11.0f,16.0f,19.5f};
    const float native_offsets[]={.42f,.52f,.52f};
    BYTE *site=image+0x1b255d,*setter=image+0x1a34f0;
    int32_t jump;
    DWORD old;
    unsigned actor=0;
    check(site[0]==0xe8&&memcmp(site,before+0x1b255d,5),
          "keeper position is redirected at the verified keeper-only call");
    check(!memcmp(image+0x1b2956,before+0x1b2956,5),
          "positional setter call for ordinary fielders stays native");
    if (!VirtualProtect(setter,5,PAGE_EXECUTE_READWRITE,&old)) {
        check(0,"make the private placement stub executable");
        return;
    }
    memcpy(&jump,site+1,4);
    Placement hook=(Placement)((uintptr_t)(site+5)+(uint32_t)jump);
    jump=(int32_t)((uintptr_t)capture_placement-(uintptr_t)(setter+5));
    setter[0]=0xe9;
    memcpy(setter+1,&jump,4);
    FlushInstructionCache(GetCurrentProcess(),setter,5);
    for (unsigned i=0; i<3; ++i) {
        const FF_KeeperPosition *position=&config->keeper_positions[i];
        for (int end=-1; end<=1; end+=2) {
            for (int hand=-1; hand<=1; hand+=2) {
                float xyz[3]={end*hand*native_offsets[i],0,end*native_depths[i]};
                placed_actor=NULL;
                hook(&actor,xyz);
                check(placed_actor==&actor && placed_position[0]==end*hand*position->off_side_offset &&
                      placed_position[1]==0 &&
                      fabsf(placed_position[2]-end*(10.02f+position->depth_behind_stumps))<.00001f,
                      "keeper position follows the selected depth and mirrors the batting hand and end");
                if (config->lbw_decision_fix)
                    check(placed_position[2]==end*native_depths[i] &&
                          placed_position[0]==end*hand*native_offsets[i],
                          "stock INI values reproduce the stock coordinates exactly");
            }
        }
    }
    float xyz[3]={.9f,0,12.0f};
    hook(&actor,xyz);
    check(placed_position[0]==.9f&&placed_position[2]==12.0f,
          "an unrecognised input position passes through unchanged");
    memcpy(setter,before+0x1a34f0,5);
    FlushInstructionCache(GetCurrentProcess(),setter,5);
    VirtualProtect(setter,5,old,&old);
}

typedef void (__attribute__((thiscall)) *PlayerDraw)(void *,void *,const BYTE *,void *,
                                      float,const void *,void *,unsigned,unsigned);
static BYTE test_world[0xc4];
static const char *test_camera;
static unsigned draw_calls, phase_seen, skip_seen;
static BYTE *get_test_world(void) { return test_world; }
static const char *__attribute__((thiscall)) camera_name_stub(void *camera) {
    (void)camera;
    return test_camera;
}
static void __attribute__((thiscall)) draw_stub(void *renderer,void *view,const BYTE *model,
                void *transform,float step,const void *pose,void *position,unsigned phase,unsigned skip) {
    (void)renderer;(void)view;(void)model;(void)transform;(void)step;(void)pose;(void)position;
    ++draw_calls;
    phase_seen=phase;
    skip_seen=skip;
}
__attribute__((naked)) static void resume_draw_stub(void) { __asm__ volatile("ret"); }

static void stub_native(BYTE *at,const void *target) {
    DWORD old;
    const uint32_t jump=(uint32_t)((uintptr_t)target-(uintptr_t)(at+5));
    if (!VirtualProtect(at,5,PAGE_EXECUTE_READWRITE,&old)) {
        fputs("Could not make private render stub executable.\n",stderr);
        exit(1);
    }
    at[0]=0xe9;
    memcpy(at+1,&jump,4);
    FlushInstructionCache(GetCurrentProcess(),at,5);
}

__attribute__((naked)) static float collision_accuracy_entry(
    const void *hook __attribute__((unused)),unsigned accuracy __attribute__((unused)),
    float centred_roll __attribute__((unused))) {
    __asm__ volatile("movl 4(%esp),%eax\n\tmovl 8(%esp),%edx\n\tmovl 12(%esp),%ecx\n\t"
                     "subl $0x34,%esp\n\tmovl %ecx,8(%esp)\n\tjmp *%eax\n\t");
}

__attribute__((naked)) static void collision_accuracy_return(void) {
    __asm__ volatile("addl $0x34,%esp\n\tret\n\t");
}

/* The renderer uses EBP for its native arguments and ESI for its model
 * state at the alpha hook. The private continuation returns to this frame. */
__attribute__((naked)) static void alpha_bridge_test(BYTE *entry __attribute__((unused)),
             BYTE *state __attribute__((unused)), const BYTE *model __attribute__((unused)),
             const void *pose __attribute__((unused))) {
    __asm__ volatile(
        "pushl %ebp\n\tmovl %esp,%ebp\n\tpushl %esi\n\t"
        "movl 8(%ebp),%eax\n\tmovl 12(%ebp),%esi\n\tmovl 16(%ebp),%edx\n\tmovl 20(%ebp),%ecx\n\t"
        "subl $28,%esp\n\tmovl %ebp,(%esp)\n\tmovl %edx,12(%esp)\n\tmovl %ecx,24(%esp)\n\t"
        "movl %esp,%ebp\n\tcall *%eax\n\t"
        "movl (%ebp),%ebp\n\taddl $28,%esp\n\tpopl %esi\n\tpopl %ebp\n\tret\n\t");
}

static void test_camera_transparency(BYTE *image,const BYTE *before,int endpoints) {
    BYTE *call=image+0x27af,*alpha=image+0x18741d;
    BYTE render_state[0x1080]={0};
    uint32_t actor_role_and_model[]={0x0c,0};
    const BYTE *model=(const BYTE *)&actor_role_and_model[1];
    const void *live=image+0x3856b4,*replay=image+0x3856cc;
    uint32_t target;
    const float *first=(const float *)(render_state+0x106c),*second=(const float *)(render_state+0x107c);
    check(call[0]==0xe8&&memcmp(call,before+0x27af,5)&&alpha[0]==0xe9,
          "player draw and the scoped alpha writes are redirected");
    stub_native(image+0x1870c0,draw_stub);
    stub_native(image+0x187435,resume_draw_stub);
    stub_native(image+0x3ce0,get_test_world);
    stub_native(image+0x94b0,camera_name_stub);
    *(void **)(test_world+0xc0)=test_world;
    memcpy(&target,call+1,4);
    PlayerDraw draw=(PlayerDraw)((uintptr_t)(call+5)+target);

    test_camera="Reverse Blimp";
    if (endpoints) {
        draw(NULL,NULL,model,NULL,.02f,&live,NULL,0,1);
        check(draw_calls==1&&phase_seen==0&&skip_seen==0,"zero transparency draws the batter in the opaque pass");
        draw(NULL,NULL,model,NULL,.02f,&live,NULL,1,0);
        check(draw_calls==1,"opaque batter has no second blended draw");
        actor_role_and_model[0]=0x0a;
        draw(NULL,NULL,model,NULL,.02f,&live,NULL,0,1);
        draw(NULL,NULL,model,NULL,.02f,&live,NULL,1,0);
        check(draw_calls==2&&phase_seen==0&&skip_seen==1,"fully transparent keeper omits the blended and depth draws");
    } else {
        const char *names[]={"Reverse Blimp","Flip Left Handed","Flip Right Handed"};
        for (unsigned i=0;i<3;++i) {
            test_camera=names[i];
            actor_role_and_model[0]=0x0c;
            alpha_bridge_test(alpha,render_state,model,&live);
            check(fabsf(*first-.60f)<.00001f&&*first==*second,"each requested camera uses the batter's opacity");
            actor_role_and_model[0]=0x0a;
            alpha_bridge_test(alpha,render_state,model,&live);
            check(fabsf(*first-.35f)<.00001f&&*first==*second,"each requested camera uses the keeper's independent opacity");
        }
    }
    test_camera="batsman";
    alpha_bridge_test(alpha,render_state,model,&live);
    check(*first==.82f&&*second==.75f,"behind-bowler view retains native blending");
    test_camera="Flip Right Handed";
    alpha_bridge_test(alpha,render_state,model,&replay);
    check(*first==.82f&&*second==.75f,"replay blend values stay native");
    actor_role_and_model[0]=0x0d;
    alpha_bridge_test(alpha,render_state,model,&live);
    check(*first==.82f&&*second==.75f,"non-striker and other fielders stay native");
}

static BYTE keeper_test_record[0x88], keeper_test_row[0x44];
static int keeper_test_roll, keeper_roll_calls, keeper_roll_range;
static const BYTE *__attribute__((thiscall)) keeper_row_stub(const void *behaviour) {
    (void)behaviour;
    return keeper_test_row;
}
static const BYTE *__attribute__((thiscall)) keeper_record_stub(void *actor) { return actor; }
static int __attribute__((thiscall)) keeper_roll_stub(void *rng,int low,int high) {
    (void)rng;
    ++keeper_roll_calls;
    keeper_roll_range=(low==1&&high==100);
    return keeper_test_roll;
}
__attribute__((naked)) static void keeper_pass_stub(void) { __asm__ volatile("movl $1,%eax\n\tret"); }
__attribute__((naked)) static void keeper_fail_stub(void) { __asm__ volatile("xorl %eax,%eax\n\tret"); }

__attribute__((naked)) static int test_keeper_attach(BYTE *entry __attribute__((unused)),
                                               const BYTE *behaviour __attribute__((unused))) {
    __asm__ volatile("pushl %esi\n\tpushl %edi\n\tmovl 12(%esp),%eax\n\tmovl 16(%esp),%esi\n\t"
                     "call *%eax\n\tpopl %edi\n\tpopl %esi\n\tret");
}

static void test_catching(BYTE *image,const BYTE *before,const FF_Config *config) {
    const struct { uint32_t rva; BYTE reg; int value; } offsets[] = {
        {0x1a6062,0xc0,config->outfield_ordinary_catch_add},
        {0x1a5fcf,0xc7,config->outfield_ordinary_catch_add},
        {0x1a604a,0xc0,config->outfield_exceptional_catch_add},
        {0x1a5fca,0xc7,config->outfield_exceptional_catch_add},
        {0x1c1fd9,0xc7,config->close_ordinary_catch_add},
        {0x1c1fd4,0xc7,config->close_diving_catch_add}
    };
    for (unsigned i=0; i<sizeof(offsets)/sizeof(offsets[0]); ++i) {
        const BYTE *at=image+offsets[i].rva;
        check(at[0]==0x83&&at[1]==offsets[i].reg&&(int8_t)at[2]==offsets[i].value,
              "native catch-threshold instruction adds the signed configured value");
    }
    const BYTE *height_term=image+0x1a6023;
    /* Set EAX to the number of height steps, EDI to the incoming threshold,
       then run the six native/patched bytes and return the result in EAX. */
    BYTE height_code[]={0x57,0x8b,0x44,0x24,0x08,0x8b,0x7c,0x24,0x0c,
                        0,0,0,0,0,0,0x5f,0xc3};
    void *height_fixture=VirtualAlloc(NULL,sizeof(height_code),MEM_COMMIT|MEM_RESERVE,
                                      PAGE_EXECUTE_READWRITE);
    check(height_fixture!=NULL,"height-threshold fixture has executable storage");
    if (height_fixture) {
        const int step=config->invert_high_catch_bonus?-5:5;
        memcpy(height_code+9,height_term,6);
        memcpy(height_fixture,height_code,sizeof(height_code));
        FlushInstructionCache(GetCurrentProcess(),height_fixture,sizeof(height_code));
        int (*apply_height)(int,int)=height_fixture;
        check(apply_height(1,85)==85+step,"high catch threshold applies one signed height step");
        check(apply_height(2,60)==60+2*step,"high catch threshold applies two signed height steps");
        check(apply_height(3,85)==85+3*step,"high catch threshold applies three signed height steps");
        VirtualFree(height_fixture,0,MEM_RELEASE);
    }
    const BYTE *distance=image+0x1a5f30;
    check(config->disable_outfield_40m_bypass ? (distance[0]==0x90&&distance[1]==0x90)
          : !memcmp(distance,before+0x1a5f30,2), "40 m switch only removes the distance-based early return");
    const BYTE *slip=image+0x1c1fb9;
    BYTE *attach=image+0x1bc15e;
    check(config->disable_ordinary_keeper_bypass ? (slip[0]==0xeb&&slip[1]==0x1e)
          : !memcmp(slip,before+0x1c1fb9,5), "ordinary keeper in slip path uses the ordinary close threshold when enabled");
    check(config->disable_ordinary_keeper_bypass ? attach[0]==0xe9
          : !memcmp(attach,before+0x1bc15e,8), "dedicated keeper gate is only installed when the bypass is disabled");
    if (!config->disable_ordinary_keeper_bypass) return;
    BYTE behaviour[8]={0};
    const unsigned raw=39;
    const int catching=image[0x3985f9+2*raw];
    const int threshold=catching+config->close_ordinary_catch_add;
    *(uint32_t *)(keeper_test_record+0x84)=raw<<25;
    *(void **)behaviour=image+0x3a3f38;
    *(void **)(behaviour+4)=keeper_test_record;
    stub_native(image+0x1bb070,keeper_row_stub);
    stub_native(image+0x197d50,keeper_record_stub);
    stub_native(image+0x2f7780,get_test_world);
    stub_native(image+0x2f7b40,keeper_roll_stub);
    stub_native(image+0x1bc166,keeper_pass_stub);
    stub_native(image+0x1bc1f5,keeper_fail_stub);
    keeper_test_roll=threshold;
    check(test_keeper_attach(attach,behaviour)==1&&keeper_roll_calls==1&&keeper_roll_range,
          "ordinary dedicated keeper passes at Catching plus adjustment using the native 1..100 range");
    keeper_test_roll=threshold+1;
    check(test_keeper_attach(attach,behaviour)==0&&keeper_roll_calls==2,
          "ordinary dedicated keeper above threshold takes the native miss branch");
    keeper_test_row[0x40]=1;
    check(test_keeper_attach(attach,behaviour)==1&&keeper_roll_calls==2,
          "dedicated keeper dive does not get the new ordinary roll");
    keeper_test_row[0x40]=0;
    *(void **)behaviour=image+0x3a40f8;
    check(test_keeper_attach(attach,behaviour)==1&&keeper_roll_calls==2,
          "slip behaviour never rolls twice");
}

/* Private PE fixture. Run the installed detours and original gate return
 * blocks. Model only the native services that need live match objects. */
static BYTE bye_world[0x2e00], bye_backend[0x1c4], bye_match_state[0x21220];
static BYTE bye_team[0xc0], bye_controller[0xe8], bye_ball[0x2cc];
static BYTE bye_striker[0x2c0], bye_keeper[0x170], bye_wicket[0x94], bye_runner[0x4c];
static BYTE bye_non_striker[0x2c8];
static BYTE bye_actor[0x2d4], bye_manager[0x13c8], bye_record[0x8c];
static BYTE bye_task[0x40], bye_actor_vtable[0x2c], bye_ball_state[24];
static BYTE bye_throw_marker[8], bye_throw_clip, bye_wrong_holder;
static unsigned bye_animations, bye_events, bye_throw_tasks, bye_timeouts;
static BOOL bye_keeper_busy;
static float bye_throw_frame, bye_throw_velocity[3];
BYTE *fixture_bye_gate;
static BYTE *bye_near_wicket_override;
static void (*fixture_runout_check)(void);
static int fixture_grounded_end;
static BOOL fixture_wicket_collision;
static BOOL fixture_keeper_in_reach;
static unsigned fixture_break_starts, fixture_stock_fallbacks;
static float fixture_aim[3], fixture_retry_speed;
static void (__attribute__((thiscall)) *fixture_throw_fallback)(void *,const float *,const float *,float);
static void (__attribute__((thiscall)) *fixture_held_impact)(BYTE *,int,const void *,const void *,const void *);

static BYTE *bye_world_stub(void) { return bye_world; }
static BYTE *bye_backend_stub(void) { return bye_backend; }
static BYTE *bye_match_stub(void) { return bye_match_state; }
static BYTE *bye_team_stub(void) { return bye_team; }
static BYTE *bye_keeper_stub(void) { return bye_keeper; }
static void __attribute__((thiscall)) bye_void_stub(void *receiver) { (void)receiver; }
static int __attribute__((thiscall)) bye_release_stub(void *receiver) { (void)receiver; return 17; }
static BYTE *__attribute__((thiscall)) bye_wicket_stub(void *world) {
    (void)world;
    return bye_near_wicket_override?bye_near_wicket_override:bye_wicket;
}
static int __attribute__((thiscall)) bye_busy_stub(void *actor) { (void)actor; return bye_keeper_busy; }
static int __attribute__((thiscall)) bye_safe_stub(const void *team) { (void)team; return 1; }
static int __attribute__((thiscall)) bye_false_stub(const void *receiver) { (void)receiver; return 0; }
static int __attribute__((thiscall)) bye_true_with_arg(void *receiver,int arg) {
    (void)receiver; (void)arg; return 1;
}
static BYTE *bye_state_stub(void) { return bye_ball_state; }
static BYTE *__attribute__((thiscall)) bye_record_stub(void *actor) {
    return actor==bye_actor?bye_record:NULL;
}
static const BYTE *__attribute__((thiscall)) bye_marker_stub(void *sequence,int marker) {
    return sequence==&bye_throw_clip && marker==0x52?bye_throw_marker:NULL;
}
static float __attribute__((thiscall)) bye_frame_stub(void *actor) { (void)actor; return bye_throw_frame; }
static float *__attribute__((thiscall)) bye_angle_stub(void *actor,float *out) {
    (void)actor; *out=0.0f; return out;
}
static float *__attribute__((thiscall)) bye_copy_angle_stub(const float *angle,float *out) {
    *out=*angle; return out;
}
static void __attribute__((thiscall)) bye_phase_stub(BYTE *state,int phase) { *(int *)(state+12)=phase; }
static void __attribute__((thiscall)) bye_holder_stub(BYTE *controller,void *holder) {
    *(void **)(controller+0xe4)=holder;
}
static void __attribute__((thiscall)) bye_velocity_stub(void *ball,const float *velocity) {
    (void)ball; memcpy(bye_throw_velocity,velocity,sizeof(bye_throw_velocity));
}
static void bye_timeout_stub(float seconds) { if (seconds==3.0f) ++bye_timeouts; }
static float *__attribute__((thiscall)) bye_position_stub(const void *actor,float *out) {
    (void)actor;
    out[0]=out[1]=0;
    out[2]=(int8_t)bye_backend[0x1c2]*9.0f;
    return out;
}
static void bye_event_stub(void *event) { (void)event; ++bye_events; }
static BYTE __attribute__((thiscall)) bye_grounded_stub(const void *actor,int end) {
    return actor==bye_striker && end==fixture_grounded_end;
}
static void __attribute__((thiscall)) bye_wicket_impact_stub(BYTE *wicket,int stump,
                           const void *first,const void *second,const void *third) {
    check(stump==2 && first==bye_actor && second==bye_ball && third==bye_runner,
          "impact detour forwards the original wicket arguments");
    *(int *)(wicket+0x8c)=1;
    *(int *)(wicket+0x94)=fixture_wicket_collision;
    fixture_runout_check();
}
static void * __attribute__((thiscall)) bye_runout_batter_stub(void *manager,int end) {
    (void)manager; (void)end;
    return bye_non_striker;
}
static void bye_replay_stub(int end,int out,float margin) { (void)end; (void)out; (void)margin; }
static void bye_victim_end_stub(int end) { (void)end; }
static BYTE __attribute__((thiscall)) bye_native_reach_stub(const void *keeper) {
    return keeper==bye_keeper && fixture_keeper_in_reach;
}
static void __attribute__((thiscall)) bye_start_break_stub(BYTE *keeper) {
    ++fixture_break_starts;
    *(int *)(keeper+0xd4)=13;
}
static void __attribute__((thiscall)) bye_manual_break_stub(BYTE *wicket) {
    fixture_wicket_collision=(bye_ball_state[4]&4)!=0;
    *(int *)(bye_ball_state+0xc)=14;
    fixture_held_impact(wicket,2,bye_actor,bye_ball,bye_runner);
}
static int bye_throw_solve_stub(const float *target,const float *origin,float speed,float *velocity) {
    (void)target; (void)origin;
    fixture_retry_speed=speed;
    velocity[0]=12.0f;
    return 0;
}
static void __attribute__((thiscall)) bye_stock_fallback_stub(void *manager,const float *target,
                                                             const float *origin,float speed) {
    (void)manager; (void)target; (void)origin; (void)speed;
    ++fixture_stock_fallbacks;
}
static void bye_score_stub(void) {
    *(int *)(bye_ball_state+0xc)=16;
    *(uint16_t *)(bye_match_state+0x21216)=1;
}
static void __attribute__((thiscall)) bye_flag_stub(void *receiver,int value) {
    (void)receiver; (void)value;
}
static void __attribute__((thiscall)) bye_actor_speed_stub(void *receiver,float value) {
    (void)receiver; (void)value;
}
static float *__attribute__((thiscall)) bye_target_stub(void *receiver,float *out) {
    (void)receiver;
    memcpy(out,bye_wicket+4,3*sizeof(*out));
    return out;
}
static void *bye_alloc_stub(unsigned bytes,const char *origin,int flag) {
    (void)origin; (void)flag;
    return bytes==sizeof(bye_task)?bye_task:NULL;
}
static void __attribute__((thiscall)) bye_task_base_stub(BYTE *task,void *actor,int flags,
                                                        void *clip,float angle) {
    *(void **)(task+4)=actor;
    (void)flags; (void)clip; (void)angle;
}
static void __attribute__((thiscall)) bye_task_plan_stub(BYTE *task) {
    ++bye_throw_tasks;
    *(void **)(task+0x18)=&bye_throw_clip;
}
static void __attribute__((thiscall)) bye_attach_stub(BYTE *actor,void *task) {
    *(void **)(actor+0x2a8)=task;
}
static void *__attribute__((thiscall)) bye_current_sequence_stub(void *actor) {
    (void)actor; return &bye_throw_clip;
}
static void *bye_rtti_stub(void *task,int unused,void *source,void *target,int reference) {
    (void)unused; (void)source; (void)target; (void)reference; return task;
}
static int __attribute__((thiscall)) bye_throw_physics_stub(BYTE *manager,const float *from,
                                                           const float *target) {
    memcpy(fixture_aim,target,sizeof(fixture_aim));
    fixture_throw_fallback(manager,target,from,1.0f);
    return 1;
}
static void __attribute__((thiscall)) bye_animation_stub(void *runner,const char *name,
                                       int mirror,int mode,float rate,float reach) {
    (void)runner; (void)name; (void)mirror; (void)mode; (void)rate; (void)reach;
    ++bye_animations;
}
__attribute__((naked,fastcall)) static int bye_gate_entry(
    const void *runner __attribute__((unused)),const void *keeper __attribute__((unused))) {
    __asm__ volatile("pushl %ebp\n\tmovl %ecx,%ebp\n\tpushl %esi\n\tpushl %edi\n\t"
                     "movl %edx,%eax\n\tjmp *_fixture_bye_gate\n\t");
}
__attribute__((naked)) static int bye_prepare_entry(BYTE *at __attribute__((unused)),
                                                      BYTE *runner __attribute__((unused))) {
    __asm__ volatile("pushl %ebp\n\tmovl 8(%esp),%eax\n\tmovl 12(%esp),%ebp\n\t"
                     "movl %ebp,%ecx\n\tcall *%eax\n\tpopl %ebp\n\tret\n\t");
}
__attribute__((naked)) static int bye_take_entry(BYTE *at __attribute__((unused)),
                                                   BYTE *keeper __attribute__((unused))) {
    __asm__ volatile("pushl %esi\n\tmovl 8(%esp),%eax\n\tmovl 12(%esp),%esi\n\t"
                     "pushl $1f\n\tpushl $0\n\tjmp *%eax\n\t1: popl %esi\n\tret\n\t");
}
__attribute__((naked)) static int bye_ready_entry(BYTE *at __attribute__((unused)),
                                                    BYTE *keeper __attribute__((unused))) {
    __asm__ volatile("pushl %esi\n\tmovl 8(%esp),%eax\n\tmovl 12(%esp),%esi\n\t"
                     "call *%eax\n\tpopl %esi\n\tret\n\t");
}

static void fixture_gate_caller(BYTE *site) {
    const uint32_t jump=(uint32_t)((uintptr_t)bye_gate_entry-(uintptr_t)(site+5));
    DWORD old;
    if (!VirtualProtect(site,6,PAGE_EXECUTE_READWRITE,&old)) exit(1);
    site[0]=0xe8;
    memcpy(site+1,&jump,4);
    site[5]=0xc3;
    FlushInstructionCache(GetCurrentProcess(),site,6);
}

static void *call_target(BYTE *site) {
    uint32_t offset;
    memcpy(&offset,site+1,4);
    return (void *)((uintptr_t)(site+5)+offset);
}

/* Rebase absolute operands in the exercised routines. Relative instructions
 * in the copied stock image already reach their targets. */
static void rebase_bye_operand(BYTE *image,uint32_t start,uint32_t end,uint32_t original,
                               unsigned expected) {
    unsigned count=0;
    for (uint32_t at=start;at+4<=end;++at) {
        uint32_t value;
        memcpy(&value,image+at,4);
        if (value!=original) continue;
        value=(uint32_t)(uintptr_t)image+original-0x400000;
        memcpy(image+at,&value,4);
        ++count;
        at+=3;
    }
    check(count==expected,"native throw fixture absolute operand matches stock layout");
}

static void test_early_byes(BYTE *image,const BYTE *before,BOOL enabled) {
    extern int FF_RunoutNeedsWicket(void);
    const struct { uint32_t rva; unsigned length; } hooks[] = {
        {0x19641b,5},{0x171ad2,5},{0x14a473,5},{0x1cd492,9},
        {0x1d0338,5},{0x1be196,8},{0x1be283,8},{0x1b7b65,5},{0x1d140e,12},{0x1cf9a6,5},
        {0x1d5bf1,5},{0x1d5e2f,5},{0x18c06,5},{0x1aee30,5},{0x1d570d,5},
        {0x1cf8c0,5},{0x1cf8d5,5},{0x1cf9f1,5},
        {0x1af12e,5},{0x1af4ab,5},{0x1af5d6,5},{0x1ae815,5},{0x1ae87a,5},{0x1c2bc2,5},{0x1be380,5}
    };
    for (size_t i=0;i<sizeof(hooks)/sizeof(hooks[0]);++i)
        check((memcmp(image+hooks[i].rva,before+hooks[i].rva,hooks[i].length)!=0)==enabled,
              "early-bye switch controls its native detours");
    check(!memcmp(image+0x1cd380,before+0x1cd380,0x112),
          "stock animation, timeout, dismissal, wickets and striker-ready branches precede the bye patch");
    check(!memcmp(image+0x1be342,before+0x1be342,5),
          "the stock stumping entry keeps its own call");
    if (!enabled) return;

    void (__attribute__((thiscall)) *reset)(void *)=call_target(image+0x19641b);
    int (__attribute__((thiscall)) *release)(void *)=call_target(image+0x171ad2);
    void (*possession)(void *)=call_target(image+0x14a473);
    void (__attribute__((thiscall)) *throw_tick)(void *,void *)=call_target(image+0x1b7b65);
    void (__attribute__((thiscall)) *animate)(void *,const char *,int,int,float,float)=
        call_target(image+0x1d0390);
    int (__attribute__((fastcall)) *human_gate)(void *,void *)=(void *)(image+0x1cfe7e);
    int (__attribute__((fastcall)) *auto_gate)(void *,void *)=(void *)(image+0x1ced2a);
    fixture_bye_gate=image+0x1cd492;
    DWORD old_protection;
    if (!VirtualProtect(fixture_bye_gate,0x20,PAGE_EXECUTE_READWRITE,&old_protection)) exit(1);
    if (!VirtualProtect(image+0x1a0000,0x40000,PAGE_EXECUTE_READWRITE,&old_protection)) exit(1);
    fixture_gate_caller((BYTE *)human_gate);
    fixture_gate_caller((BYTE *)auto_gate);

    *(BYTE **)(bye_world+0x28f4)=bye_controller;
    *(BYTE **)(bye_controller+0xdc)=bye_ball;
    *(BYTE **)(bye_team+0xb8)=bye_striker;
    *(int *)(bye_striker+0x2bc)=0x0f;
    *(BYTE **)(bye_runner+4)=bye_striker;
    *(BYTE **)(bye_keeper+4)=bye_actor;
    *(BYTE **)(bye_actor+0)=bye_actor_vtable;
    *(void **)(bye_actor_vtable+0x28)=bye_actor_speed_stub;
    *(int *)(bye_actor+0x280)=0x0a;
    *(BYTE **)(bye_world+0x2738)=bye_manager;
    *(BYTE **)(bye_world+0x273c)=bye_ball_state;
    *(BYTE **)(bye_manager+8)=bye_world;
    *(BYTE **)(bye_manager+0x70)=bye_world;
    *(BYTE **)(bye_manager+0x74)=bye_actor;
    *(BYTE **)(bye_manager+0x198)=bye_runner;
    bye_manager[5]=0xff;
    *(void **)(bye_manager+0x458+0x14*0x0f)=&bye_throw_clip;
    *(void **)(bye_manager+0xafc+0x14*0x0f)=&bye_throw_clip;
    *(int16_t *)(bye_throw_marker+4)=20;
    stub_native(image+0x003ce0,bye_world_stub);
    stub_native(image+0x00bad0,bye_backend_stub);
    stub_native(image+0x0ec220,bye_match_stub);
    stub_native(image+0x15e290,bye_team_stub);
    stub_native(image+0x15e220,bye_safe_stub);
    stub_native(image+0x1bd5c0,bye_keeper_stub);
    stub_native(image+0x02c500,bye_position_stub);
    stub_native(image+0x16cee0,bye_release_stub);
    stub_native(image+0x1a7980,bye_void_stub);
    stub_native(image+0x19eb10,bye_event_stub);
    stub_native(image+0x1ce620,bye_void_stub);
    stub_native(image+0x1cfc80,bye_animation_stub);
    stub_native(image+0x003360,bye_wicket_stub);
    stub_native(image+0x1980c0,bye_busy_stub);
    stub_native(image+0x1d033d,keeper_fail_stub);
    stub_native(image+0x1d037d,keeper_pass_stub);
    stub_native(image+0x1be19e,keeper_fail_stub);
    stub_native(image+0x1be1fc,keeper_pass_stub);
    stub_native(image+0x1be28b,keeper_fail_stub);
    stub_native(image+0x1be347,keeper_pass_stub);
    stub_native(image+0x1be263,keeper_fail_stub);
    stub_native(image+0x1be531,keeper_fail_stub);
    stub_native(image+0x1be270,keeper_pass_stub);
    stub_native(image+0x195360,bye_state_stub);
    stub_native(image+0x1954c0,bye_phase_stub);
    stub_native(image+0x14f790,bye_timeout_stub);
    stub_native(image+0x197d50,bye_record_stub);
    stub_native(image+0x1a39f0,bye_flag_stub);
    stub_native(image+0x1b8fd0,bye_void_stub);
    stub_native(image+0x13e1c0,bye_position_stub);
    stub_native(image+0x1ad9c0,bye_flag_stub);
    stub_native(image+0x1ac1e0,bye_void_stub);
    stub_native(image+0x1a6cb0,bye_void_stub);
    stub_native(image+0x1ad6b0,bye_target_stub);
    stub_native(image+0x13d880,bye_copy_angle_stub);
    stub_native(image+0x13dd00,bye_angle_stub);
    stub_native(image+0x2e4930,bye_alloc_stub);
    stub_native(image+0x1d1710,bye_task_base_stub);
    stub_native(image+0x1d1a50,bye_task_plan_stub);
    stub_native(image+0x198030,bye_attach_stub);
    stub_native(image+0x1ccef0,bye_false_stub);
    stub_native(image+0x349001,bye_rtti_stub);
    stub_native(image+0x1eeed0,bye_current_sequence_stub);
    stub_native(image+0x1e16f0,bye_marker_stub);
    stub_native(image+0x1edcd0,bye_frame_stub);
    stub_native(image+0x1ad540,bye_safe_stub);
    stub_native(image+0x1cced0,bye_safe_stub);
    stub_native(image+0x020010,bye_position_stub);
    stub_native(image+0x1ae6b0,bye_throw_physics_stub);
    stub_native(image+0x1c37a0,bye_native_reach_stub);
    stub_native(image+0x1c4490,bye_safe_stub);
    stub_native(image+0x1c5150,bye_start_break_stub);
    stub_native(image+0x142060,bye_throw_solve_stub);
    stub_native(image+0x1aa3a0,bye_stock_fallback_stub);
    stub_native(image+0x1955d0,bye_void_stub);
    stub_native(image+0x14a3f0,bye_holder_stub);
    stub_native(image+0x1429c0,bye_velocity_stub);
    stub_native(image+0x1a8910,bye_true_with_arg);
    stub_native(image+0x1a7950,bye_false_stub);
    const uint32_t setup_operands[]={0x77b7c4,0x78be84,0x7a1bb4,0x9e1700,0x7870ac,0x786734};
    for (unsigned i=0;i<sizeof(setup_operands)/sizeof(setup_operands[0]);++i)
        rebase_bye_operand(image,0x1af0c0,0x1af2d0,setup_operands[i],1);
    rebase_bye_operand(image,0x1af0c0,0x1af2d0,0x787bd8,2);
    rebase_bye_operand(image,0x1d2070,0x1d2120,0x77c348,1);
    rebase_bye_operand(image,0x1d2070,0x1d2120,0x7a55d0,1);
    rebase_bye_operand(image,0x1af450,0x1af780,0x7a1bd8,1);
    rebase_bye_operand(image,0x1af450,0x1af780,0x9e1700,1);
    FlushInstructionCache(GetCurrentProcess(),image+0x1a0000,0x40000);
    fixture_throw_fallback=call_target(image+0x1ae815);
    const float fallback_sample[3]={0,1,10};
    fixture_throw_fallback(bye_manager,fallback_sample,fallback_sample,1.0f);
    check(fixture_stock_fallbacks==1,"an ordinary throw still uses the stock fallback");
    for (unsigned flags=0; flags<=2; ++flags) {
        const int end=flags==2?-1:1;
        const float rolls[]={.75f,.25f,.5f};
        const float expected_offsets[]={.35f,-.25f,0.0f};
        const float expected_offset=expected_offsets[flags];
        reset(NULL);
        bye_match_state[0x21218]=(BYTE)flags;
        bye_backend[0x1c2]=(BYTE)end;
        *(float *)(bye_ball+0x2c8)=end*8.99f;
        *(float *)(bye_wicket+0xc)=end*10.0f;
        *(void **)(bye_controller+0xe4)=NULL;
        *(int *)(bye_wicket+0x8c)=0;
        bye_runner[0x3c]=4;
        *(int *)(bye_runner+0x48)=1;
        *(void **)(bye_actor+0x2a8)=NULL;
        *(void **)(bye_manager+0x7c)=NULL;
        *(int *)(bye_manager+0x6c)=0;
        bye_manager[0x14a]=0;
        bye_manager[0x14b]=0;
        bye_ball_state[4]=0;
        bye_record[0x85]=flags&1?2:0;
        *(uint32_t *)(bye_record+0x7c)=(flags==0?51u:62u)<<18;
        *(float *)(bye_actor+0x2d0)=rolls[flags];
        check(!human_gate(bye_runner,bye_keeper),"next delivery reset clears early-bye state");
        check(release(NULL)==17&&!human_gate(bye_runner,bye_keeper),
              "release keeps the native result and does not open early running ahead of the striker");
        *(float *)(bye_ball+0x2c8)=end*9.01f;
        check(human_gate(bye_runner,bye_keeper)==1 && !auto_gate(bye_runner,bye_keeper),
              "human gate opens after passage on legal, no-ball and wide deliveries; AI remains native");
        bye_match_state[0x21218]=(BYTE)(flags|4);
        check(!human_gate(bye_runner,bye_keeper),"extra bye branch ignores a contacted delivery");
        bye_match_state[0x21218]=(BYTE)(flags|8);
        check(!human_gate(bye_runner,bye_keeper),"extra bye branch ignores a pad or body contact");
        bye_match_state[0x21218]=(BYTE)flags;
        bye_runner[0x3c]=12;
        check(!human_gate(bye_runner,bye_keeper),"early-bye window does not accept an additional run");
        bye_runner[0x3c]=4;
        *(int *)(bye_runner+0x48)=0;
        check(!bye_prepare_entry(image+0x1d0338,bye_runner),"first start does not run without a queued press");
        *(int *)(bye_runner+0x48)=1;
        check(bye_prepare_entry(image+0x1d0338,bye_runner)==1,
              "a queued first run takes the native start branch from phase zero");
        animate(bye_runner,"BATSMAN_START_RUN_FROM_STAND",0,1,1.0f,100.0f);
        check(bye_animations==flags+1,"early bye starts through the existing animation path");
        *(BYTE **)(bye_controller+0xe4)=bye_actor;
        possession(NULL);
        check(!human_gate(bye_runner,bye_keeper)&&!bye_prepare_entry(image+0x1d0338,bye_runner),
              "possession closes the extra Run window for new starts");
        check(bye_take_entry(image+0x1be196,bye_keeper)==1,
              "a keeper take with a committed run enters the native animation wait on all three delivery types");
        bye_keeper_busy=1;
        check(!bye_ready_entry(image+0x1be283,bye_keeper)&&bye_throw_tasks==flags,
              "the keeper does not start a throw mid-collection");
        bye_keeper_busy=0;
        check(bye_ready_entry(image+0x1be283,bye_keeper)==1 && bye_throw_tasks==flags+1 &&
              *(void **)(bye_manager+0x7c)==bye_actor && *(void **)(bye_task+4)==bye_actor &&
              *(void **)(bye_manager+0x1364)==bye_record && *(int *)(bye_manager+0x6c)==9 &&
              *(const BYTE **)(bye_manager+0x11a0)==bye_manager+((flags&1)?0xafc:0x458) &&
              !bye_match_state[0x2121c],
              "native registration and ThrowTask accept the keeper for legal, no-ball and wide");
        check(*(int *)(bye_manager+0x150)==10 && *(float *)(bye_task+0x24)==0.45f &&
              fabsf(*(float *)(bye_task+0x20)-expected_offset)<.00001f &&
              fabsf(*(float *)(bye_task+0x28)-(end*10.0f+expected_offset))<.00001f &&
              (bye_ball_state[4]&4),
              "keeper throw setup applies the direct Accuracy offset and marks the wicket eligible");
        check(!bye_ready_entry(image+0x1be283,bye_keeper)&&bye_throw_tasks==flags+1,
              "keeper handoff is consumed once");
        *(float *)(bye_actor+0x2d0)=0.1f;
        bye_throw_frame=19.0f;
        throw_tick(bye_manager,bye_actor);
        check(*(void **)(bye_controller+0xe4)==bye_actor && *(int *)(bye_manager+0x6c)==9,
              "native throw tick retains possession before its release marker");
        bye_throw_frame=21.0f;
        *(void **)(bye_controller+0xe4)=&bye_wrong_holder;
        throw_tick(bye_manager,bye_actor);
        check(*(void **)(bye_controller+0xe4)==&bye_wrong_holder &&
              *(int *)(bye_manager+0x6c)==9,"native release verifies the actual holder");
        *(void **)(bye_controller+0xe4)=bye_actor;
        throw_tick(bye_manager,bye_actor);
        check(!*(void **)(bye_controller+0xe4) && *(int *)(bye_manager+0x6c)==10 &&
              *(int *)(bye_ball_state+12)==12 && bye_throw_velocity[0]==12.0f &&
              !*(int *)(bye_wicket+0x8c) && bye_match_state[0x21218]==flags &&
              !bye_match_state[0x2121c],
              "native release starts physical ball flight and preserves delivery and dismissal flags");
        check(fabsf(fixture_aim[0]-expected_offset)<.00001f && fixture_aim[1]==0.45f &&
              fabsf(fixture_aim[2]-(end*10.0f+expected_offset))<.00001f &&
              fixture_retry_speed>1.0f && fixture_stock_fallbacks==1,
              "release and ballistic retry retain the signed offset from setup");
        check(FF_RunoutNeedsWicket(),"routine scoring cannot award a run-out without a broken wicket");
        *(int *)(bye_world+0x2a6c)=1;
        check(!FF_RunoutNeedsWicket(),"a real wicket break leaves scoring to the native rules");
        *(int *)(bye_world+0x2a6c)=0;
    }
    check(bye_events==6 && bye_timeouts==3,"possession, native keeper-selection events and timeout retained");
    *(void **)(bye_controller+0xe4)=NULL;
    check(!human_gate(bye_runner,bye_keeper),"a return throw cannot reopen the early-bye window");
    *(float *)(bye_ball+0x2c8)=-8.9f;
    *(int *)(bye_wicket+0x8c)=0;
    release(NULL);
    *(float *)(bye_ball+0x2c8)=-9.1f;
    check(human_gate(bye_runner,bye_keeper)==1,"next release clears the previous possession latch");
    *(BYTE **)(bye_controller+0xe4)=bye_actor;
    bye_runner[0x3c]=4;
    check(bye_take_entry(image+0x1be196,bye_keeper)==1,
          "a clean keeper take holds the routine timeout while the first-run window is open");
    check(human_gate(bye_runner,bye_keeper)==1&&!bye_ready_entry(image+0x1be283,bye_keeper),
          "post-take grace accepts Run and the keeper waits before a batter commits");
    *(float *)(image+0x5cfc7c)=1.5f;
    check(!human_gate(bye_runner,bye_keeper)&&!bye_ready_entry(image+0x1be283,bye_keeper),
          "an expired grace closes Run and lets the native keeper continue");
    bye_keeper[0x168]=1;
    check(auto_gate(bye_runner,bye_keeper)==1,
          "the stock automatic keeper-miss success branch is still available");

    reset(NULL);
    bye_keeper[0x168]=0;
    bye_match_state[0x21218]=0;
    *(void **)(bye_controller+0xe4)=NULL;
    bye_backend[0x1c2]=1;
    *(float *)(bye_ball+0x2c8)=8.9f;
    release(NULL);
    *(float *)(bye_ball+0x2c8)=9.1f;
    *(void **)(bye_controller+0xe4)=bye_actor;
    possession(NULL);
    check(bye_take_entry(image+0x1be196,bye_keeper)==1 && human_gate(bye_runner,bye_keeper),
          "the first run can start after a clean take");
    animate(bye_runner,"BATSMAN_START_RUN_FROM_STAND",0,1,1.0f,100.0f);
    *(void **)(bye_manager+0xafc+0x14*0x0f)=NULL;
    bye_record[0x85]=2;
    check(!bye_ready_entry(image+0x1be283,bye_keeper) && bye_throw_tasks==3 &&
          *(void **)(bye_controller+0xe4)==bye_actor,
          "missing throw setup returns to the native timeout with the ball still held");

    void (__attribute__((thiscall)) *wicket_impact)(BYTE *,int,const void *,const void *,const void *)=
        call_target(image+0x1d5bf1);
    void (*score_tick)(void)=call_target(image+0x1885e);
    fixture_runout_check=call_target(image+0x1d570d);
    stub_native(image+0x1d55b0,bye_wicket_impact_stub);
    stub_native(image+0x15dd00,bye_grounded_stub);
    stub_native(image+0x15e250,bye_false_stub);
    stub_native(image+0x1cf600,bye_runout_batter_stub);
    stub_native(image+0x1cd690,bye_replay_stub);
    stub_native(image+0x1d2a30,bye_victim_end_stub);
    stub_native(image+0x196a10,bye_score_stub);
    rebase_bye_operand(image,0x1cf740,0x1cfa30,0x9e1700,2);
    rebase_bye_operand(image,0x1cf740,0x1cfa30,0x9e1701,2);
    rebase_bye_operand(image,0x1cf740,0x1cfa30,0x7f1834,1);
    rebase_bye_operand(image,0x1cf740,0x1cfa30,0x78612c,1);
    FlushInstructionCache(GetCurrentProcess(),image+0x1cf740,0x2f0);
    *(void **)(bye_team+0xbc)=bye_non_striker;
    *(float *)(image+0x3f1834)=1.0f;
    for (int scenario=0;scenario<4;++scenario) {
        const BOOL bowler_end=scenario==1;
        BYTE *wicket=bye_world+(bowler_end?0x2d30:0x29e0);
        bye_near_wicket_override=bye_world+0x29e0;
        *(int *)(bye_world+0x2a6c)=0;
        *(int *)(bye_world+0x2dbc)=0;
        *(void **)(bye_controller+0xe4)=NULL;
        *(float *)(bye_ball+0x2c8)=8.9f;
        release(NULL);
        *(float *)(bye_ball+0x2c8)=9.1f;
        animate(bye_runner,"BATSMAN_START_RUN_FROM_STAND",0,1,1.0f,100.0f);
        *(int *)(bye_ball_state+0xc)=12;
        *(int *)(bye_manager+0x6c)=0;
        image[0x5e1700]=(BYTE)(scenario!=2);
        image[0x5e1701]=0;
        fixture_wicket_collision=scenario!=3;
        fixture_grounded_end=scenario==0?1:0;
        const unsigned old_logs=bye_wicket_log_count;
        const unsigned old_events=bye_events;
        wicket_impact(wicket,2,bye_actor,bye_ball,bye_runner);
        const char *verdicts[]={"native verdict=not out (event=0x55","native verdict=out (event=0x78",
                               "native verdict=skipped: not armed","native verdict=skipped: no eligible wicket"};
        check(bye_wicket_log_count==old_logs+1 && strstr(bye_wicket_log,verdicts[scenario]) &&
              strstr(bye_wicket_log,bowler_end?"struck=bowler's end (end 2":"struck=striker's end (end 1") &&
              strstr(bye_wicket_log,scenario==0?"striker=in non-striker=short":"striker=short non-striker=short") &&
              bye_events==old_events+(scenario<=1),
              "wicket trace reports physical end, grounding and the original native verdict");
        wicket_impact(wicket,2,bye_actor,bye_ball,bye_runner);
        check(bye_wicket_log_count==old_logs+1,"a wicket that is already down adds no duplicate trace");
        score_tick();
        check(strstr(bye_scoring_log,"dismissal=0, recorded runs=1")!=NULL,
              "delivery scoring log reports the native final code and runs");
        bye_scoring_log[0]=0;
    }

    void (__attribute__((thiscall)) *break_wicket)(BYTE *)=call_target(image+0x1c2bc2);
    fixture_held_impact=wicket_impact;
    stub_native(image+0x1d5c00,bye_manual_break_stub);
    fixture_keeper_in_reach=TRUE;
    fixture_grounded_end=0;
    for (unsigned flags=0;flags<=2;++flags) {
        BYTE *wicket=bye_world+0x29e0;
        bye_near_wicket_override=wicket;
        *(int *)(wicket+0x8c)=0;
        *(int *)(bye_world+0x2dbc)=0;
        *(void **)(bye_controller+0xe4)=NULL;
        bye_match_state[0x21218]=(BYTE)flags;
        *(float *)(bye_ball+0x2c8)=8.9f;
        release(NULL);
        *(float *)(bye_ball+0x2c8)=9.1f;
        animate(bye_runner,"BATSMAN_START_RUN_FROM_STAND",0,1,1.0f,100.0f);
        *(void **)(bye_controller+0xe4)=bye_actor;
        bye_ball_state[4]=1;
        image[0x5e1700]=image[0x5e1701]=0;
        bye_keeper[0x169]=1;
        check(bye_take_entry(image+0x1be196,bye_keeper) &&
              bye_ready_entry(image+0x1be283,bye_keeper) &&
              fixture_break_starts==flags+1 && bye_throw_tasks==3 &&
              !bye_keeper[0x169] && !image[0x5e1700] && !*(int *)(wicket+0x8c),
              "near keeper takes the native held-ball branch without a throw or an early wicket break");
        break_wicket(wicket);
        check((bye_ball_state[4]&4) && *(int *)(wicket+0x94) &&
              strstr(bye_wicket_log,"native verdict=out (event=0x78") &&
              *(void **)(bye_controller+0xe4)==bye_actor && bye_match_state[0x21218]==flags,
              "held-ball marker enables native adjudication on legal, no-ball and wide deliveries");
        check(bye_ready_entry(image+0x1be380,bye_keeper)==1,
              "completed held-ball attempt exits through the keeper's idle state");
    }
}

/* LBW fixture: the tracker 5D2C90 is modelled by a stub that calls the two
 * installed stump-contact sites, whose capsule test 44B520 hits when the
 * scoped ball radius reaches lbw_need. The singletons supply line data. */
typedef int (__attribute__((cdecl)) *LbwCall)(void *,float,float,const float *);
typedef int (__attribute__((cdecl)) *CapsuleCall)(const float *,const float *);
static BYTE lbw_manager[0x80], lbw_bowler[0x300], lbw_delivery[0x48];
static BYTE lbw_batting[0xc0], lbw_actor[0xc78], lbw_settings[0x1c8];
static uint32_t lbw_descriptor[8];
static float lbw_need=1.0f, lbw_track_first, lbw_track_second;
static unsigned lbw_track_calls;
static CapsuleCall lbw_first_site, lbw_second_site;
static BYTE *lbw_manager_stub(void) { return lbw_manager; }
static BYTE *lbw_batting_stub(void) { return lbw_batting; }
static BYTE *lbw_settings_stub(void) { return lbw_settings; }
static int lbw_capsule_stub(const float *stump,const float *ball) {
    (void)stump;
    return ball[0]>=lbw_need;
}
static int lbw_track_stub(void *path,float first,float second,const float *impact) {
    const float stump[8]={.02f}, ball[8]={.03f,0,0,.5f,10.0f,0,0,-1.0f};
    (void)path; (void)impact;
    ++lbw_track_calls;
    lbw_track_first=first;
    lbw_track_second=second;
    if (lbw_first_site(stump,ball)) return 2;
    return lbw_second_site(stump,ball)?1:0;
}

static void setup_lbw_world(BYTE *image) {
    stub_native(image+0x1a4ac0,lbw_manager_stub);
    stub_native(image+0x15e290,lbw_batting_stub);
    stub_native(image+0x00bad0,lbw_settings_stub);
    stub_native(image+0x1d2c90,lbw_track_stub);
    stub_native(image+0x04b520,lbw_capsule_stub);
    lbw_first_site=(CapsuleCall)call_target(image+0x1d2f1d);
    lbw_second_site=(CapsuleCall)call_target(image+0x1d306d);
    *(BYTE **)(lbw_manager+0x78)=lbw_bowler;
    *(BYTE **)(lbw_bowler+0x2f8)=lbw_delivery;
    *(BYTE **)(lbw_batting+0xb8)=lbw_actor;
}

static void set_lbw_delivery(float pitch_x,int end,int left,int leaving) {
    *(float *)(lbw_delivery+0x40)=pitch_x;
    lbw_settings[0x1c2]=(BYTE)(int8_t)end;
    lbw_actor[0x2cc]=(BYTE)left;
    lbw_descriptor[7]=leaving?0x1000u:0x20u;
    *(uint32_t *)(lbw_actor+0xc70)=(uint32_t)(uintptr_t)lbw_descriptor;
}

/* FF_EvaluateLbw must report exactly the contact pass and line results that
 * the umpire hook acts on, for every combination the hook distinguishes. */
static void test_lbw_evaluation(BYTE *image) {
    const float needs[]={0.0f,.04f,1.0f}, pitches[]={0.0f,-.12f,.3f}, impacts[]={.05f,-.2f};
    LbwCall hook=(LbwCall)call_target(image+0x152a7d);
    unsigned cases=0, agree=0;
    int path=0;
    setup_lbw_world(image);
    check(FF_LbwFixEnabled(),"LBW fix reports enabled after install");
    for (unsigned n=0;n<3;++n) for (unsigned p=0;p<3;++p) for (unsigned m=0;m<2;++m)
    for (int end=-1;end<=1;end+=2) for (int left=0;left<=1;++left) for (int leave=0;leave<=1;++leave) {
        const unsigned pass=n==0?1:n==1?2:0;
        const float sign=(float)end*(left?-1.0f:1.0f);
        const int pitching=pitches[p]*sign>=-.11f, impact_ok=fabsf(impacts[m])<=.11f;
        const int lines=pitching&&(leave||impact_ok);
        const float impact[3]={impacts[m],.4f,9.0f};
        FF_LbwEvaluation e={.size=sizeof(e)};
        char expect[96];
        lbw_need=needs[n];
        set_lbw_delivery(pitches[p],end,left,leave);
        const unsigned tracks=lbw_track_calls;
        const int ok=FF_EvaluateLbw(&path,impact,&e);
        const int evaluated=ok && e.size==sizeof(e) && e.api_version==FF_API_VERSION &&
            e.contact_pass==(int32_t)pass && e.pitching_ok==pitching && e.impact_ok==impact_ok &&
            e.leaving==leave && e.lines_ok==lines && e.bowling_end==end && e.left_handed==left &&
            e.pitch_x==pitches[p] && e.impact_x==impacts[m] &&
            e.chance==FF_LbwChance(pass,lines) && lines==FF_LbwLineEligible(pitches[p],impacts[m],end,(unsigned)left,leave) &&
            lbw_track_calls==tracks+1 && lbw_track_first==.11f && lbw_track_second==.11f;
        lbw_log[0]=0;
        const int result=hook(&path,.03f,.08f,impact);
        int hooked;
        if (!pass) hooked=result==0 && strstr(lbw_log,"neither radius contacts a stump");
        else {
            snprintf(expect,sizeof(expect),"pass=%s, pitch-x=%.4f, impact-x=%.4f, end=%d, left=%d, leave=%d, lines=%s, p=%.3f,",
                     pass==1?"normal/r0":"wide/r0.04",e.pitch_x,e.impact_x,end,left,leave,
                     e.lines_ok?"accepted":"rejected",e.chance);
            hooked=(result==1||result==2) && strstr(lbw_log,expect);
        }
        ++cases;
        if (evaluated && hooked && lbw_track_calls==tracks+2) ++agree;
        else if (agree+1==cases)
            fprintf(stderr,"LBW case need=%.2f pitch=%.2f impact=%.2f end=%d left=%d leave=%d: "
                    "ok=%d pass=%d pitch=%d impact=%d lines=%d chance=%.3f tracks=%u; hook=%d log=%s\n",
                    needs[n],pitches[p],impacts[m],end,left,leave,ok,(int)e.contact_pass,
                    (int)e.pitching_ok,(int)e.impact_ok,(int)e.lines_ok,e.chance,
                    lbw_track_calls-tracks,result,lbw_log);
    }
    check(cases==144 && agree==cases,"FF_EvaluateLbw agrees with the hook's contact pass, lines and chance");
    FF_LbwEvaluation small={.size=sizeof(small)-4};
    const float impact[3]={0};
    check(!FF_EvaluateLbw(&path,impact,&small) && small.size==sizeof(small)-4,
          "FF_EvaluateLbw refuses a caller structure that is too small");
    check(!FF_EvaluateLbw(&path,impact,NULL),"FF_EvaluateLbw refuses a null result");
    FF_LbwEvaluation larger[2]={{.size=2*sizeof(FF_LbwEvaluation)}};
    larger[1].size=0xa5a5a5a5u;
    lbw_need=0.0f;
    check(FF_EvaluateLbw(&path,impact,larger) && larger[0].size==2*sizeof(FF_LbwEvaluation) &&
          larger[1].size==0xa5a5a5a5u,"a newer caller's larger structure keeps its size and tail");
}

static void *foreign_state_placeholder;

static void put_test_call(BYTE *at,const void *target) {
    const uint32_t delta=(uint32_t)((uintptr_t)target-(uintptr_t)(at+5));
    at[0]=0xe8;
    memcpy(at+1,&delta,4);
}

static void test_foreign_classifier(BYTE *image,size_t size,HMODULE foreign,void *foreign_target) {
    BYTE site[5];
    HMODULE owner=NULL;
    put_test_call(site,foreign_target);
    check(FF_ForeignCallTarget(site,image,size,&owner)==foreign_target && owner==foreign,
          "a call into another module's code is recognised as chainable");
    site[0]=0xe9;
    check(!FF_ForeignCallTarget(site,image,size,&owner) && !owner,"a jump is never chainable");
    BYTE *anonymous=VirtualAlloc(NULL,16,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    check(anonymous!=NULL,"anonymous executable memory for the classifier");
    if (anonymous) {
        put_test_call(site,anonymous);
        check(!FF_ForeignCallTarget(site,image,size,&owner),
              "a call into executable memory outside any module is not chainable");
        VirtualFree(anonymous,0,MEM_RELEASE);
    }
    put_test_call(site,image+0x196a10);
    check(!FF_ForeignCallTarget(site,image,size,&owner),"a call inside the game image is not chainable");
    put_test_call(site,(const void *)test_foreign_classifier);
    check(!FF_ForeignCallTarget(site,image,size,&owner),"a call into this plugin itself is not chainable");
    put_test_call(site,(const void *)foreign_state_placeholder);
    check(!FF_ForeignCallTarget(site,image,size,&owner),"a call into another module's data is not chainable");
}

static void make_config(FF_Config *c,int full);

/* Another plugin hooked the shared calls first: FieldingFixes must install
 * over them and reach the other plugin instead of the native target. */
static int run_chained(const char *exe,const char *dll_path) {
    size_t size=0;
    BYTE *image=map_file(exe,&size), *before;
    FF_Config c;
    check(image!=NULL,"mapped stock executable");
    if (!image) return 1;
    before=malloc(size);
    HMODULE dll=LoadLibraryA(dll_path);
    ForeignStateFn get_state=dll?(ForeignStateFn)(void *)GetProcAddress(dll,"foreign_state"):NULL;
    ForeignHookFn get_hook=dll?(ForeignHookFn)(void *)GetProcAddress(dll,"foreign_hook"):NULL;
    check(before&&get_state&&get_hook,"load the foreign plugin fixture");
    if (!before||!get_state||!get_hook) return 1;
    ForeignState *state=get_state();
    foreign_state_placeholder=(void *)state;
    const struct { uint32_t rva; int which; } sites[]={
        {0x01885e,FOREIGN_SCORE_TICK},{0x147727,FOREIGN_GROUND_RESPONSE},{0x0027af,FOREIGN_PLAYER_DRAW},
        {0x152a7d,FOREIGN_TRACK},{0x152a98,FOREIGN_ROLL},{0x152b06,FOREIGN_ROLL},{0x1d2f1d,FOREIGN_CONTACT}
    };
    const unsigned site_count=sizeof(sites)/sizeof(sites[0]);
    for (unsigned i=0;i<site_count;++i) put_test_call(image+sites[i].rva,get_hook(sites[i].which));
    memcpy(before,image,size);
    test_foreign_classifier(image,size,dll,get_hook(FOREIGN_SCORE_TICK));
    make_config(&c,1);
    c.log_lbw_decisions=TRUE;
    check(FF_Install(image,&c,quiet),"install over another plugin's call hooks");
    unsigned named=0;
    for (unsigned i=0;i<site_count;++i) {
        char rva[32];
        snprintf(rva,sizeof(rva),"RVA 0x%08lx is",(unsigned long)sites[i].rva);
        named+=strstr(chained_log,rva)!=NULL;
    }
    check(chained_log_count==site_count && named==site_count,
          "one CHAINED line per chained site names the other module");
    unsigned hooked=0;
    for (unsigned i=0;i<site_count;++i)
        hooked+=image[sites[i].rva]==0xe8 && call_target(image+sites[i].rva)!=get_hook(sites[i].which) &&
                memcmp(image+sites[i].rva,before+sites[i].rva,5)!=0;
    check(hooked==site_count,"every chained site now enters FieldingFixes first");
    check(memcmp(image+0x1d306d,before+0x1d306d,5)!=0,"the unhooked second stump-contact call is still patched");

    ((void (*)(void))call_target(image+0x01885e))();
    check(state->calls[FOREIGN_SCORE_TICK]==1,"the ball-clock tick reaches the other plugin");
    BYTE ball[0x2e4]={0};
    ((void (*)(void *,void *,float))call_target(image+0x147727))(ball,NULL,.25f);
    check(state->calls[FOREIGN_GROUND_RESPONSE]==1 && state->pointer[FOREIGN_GROUND_RESPONSE]==ball &&
          state->value[FOREIGN_GROUND_RESPONSE]==.25f,"the bounce response reaches the other plugin with its arguments");
    int renderer=0, pose=0;
    ((PlayerDraw)call_target(image+0x0027af))(&renderer,NULL,NULL,NULL,.5f,&pose,NULL,0,0);
    check(state->calls[FOREIGN_PLAYER_DRAW]==1 && state->pointer[FOREIGN_PLAYER_DRAW]==&renderer &&
          state->value[FOREIGN_PLAYER_DRAW]==.5f,"the player draw reaches the other plugin with its arguments");

    int path=0;
    const float impact[3]={0,.4f,9.0f}, stump[8]={.02f}, capsule[8]={.03f};
    setup_lbw_world(image);
    set_lbw_delivery(0,1,0,0);
    lbw_need=1.0f;
    check(((LbwCall)call_target(image+0x152a7d))(&path,.03f,.08f,impact)==0 &&
          state->calls[FOREIGN_TRACK]==1 && state->pointer[FOREIGN_TRACK]==&path &&
          state->value[FOREIGN_TRACK]==.11f && state->second_radius==.11f,
          "the LBW hook calls the other plugin's tracker with the 0.11 radii and ignores its result");
    check(((int (*)(float))call_target(image+0x152a98))(.015f)==1 && state->value[FOREIGN_ROLL]==.015f &&
          ((int (*)(float))call_target(image+0x152b06))(.05f)==1 && state->value[FOREIGN_ROLL]==.05f &&
          state->calls[FOREIGN_ROLL]==2,"both umpire rolls reach the other plugin and return its answer");
    check(((CapsuleCall)call_target(image+0x1d2f1d))(stump,capsule)==0 &&
          state->calls[FOREIGN_CONTACT]==1 && state->pointer[FOREIGN_CONTACT]==capsule,
          "outside an LBW evaluation the stump contact passes the caller's capsule through");

    FF_LbwEvaluation e={.size=sizeof(e)};
    lbw_need=.04f;
    check(FF_EvaluateLbw(&path,impact,&e) && e.contact_pass==2 && e.lines_ok &&
          state->calls[FOREIGN_TRACK]==1 && lbw_track_calls==1 &&
          state->calls[FOREIGN_CONTACT]==2 && state->pointer[FOREIGN_CONTACT]!=capsule,
          "FF_EvaluateLbw uses the native tracker, never the other plugin's LBW hook, and chains the scoped contacts");
    printf("FieldingFixes chained fixture: %u checks, %u failures. No live game executed.\n",checks,failures);
    free(before); VirtualFree(image,0,MEM_RELEASE);
    return failures?1:0;
}

/* A shared call site with bytes or a target no plugin module owns still
 * refuses the whole installation and leaves every byte as it was. */
static int run_refuse(const char *exe,const char *variant) {
    size_t size=0;
    BYTE *image=map_file(exe,&size), *before, *anonymous=NULL;
    FF_Config c;
    check(image!=NULL,"mapped stock executable");
    if (!image) return 1;
    if (!strcmp(variant,"anon")) {
        anonymous=VirtualAlloc(NULL,16,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
        check(anonymous!=NULL,"anonymous executable memory");
        if (!anonymous) return 1;
        anonymous[0]=0xc3;
        put_test_call(image+0x01885e,anonymous);
    } else memcpy(image+0x01885e,"\x0f\x0b\x90\x90\x90",5);
    before=malloc(size);
    if (!before) return 1;
    memcpy(before,image,size);
    make_config(&c,1);
    check(!FF_Install(image,&c,quiet) && FF_Status()==-1,"an unknown site refuses the installation");
    check(strstr(refused_log,"RVA 0x0001885e")!=NULL && !chained_log_count,"the refusal names the site and chains nothing");
    check(!memcmp(image,before,size),"a refused installation changes no byte");
    FF_LbwEvaluation e={.size=sizeof(e)};
    const float impact[3]={0};
    check(!FF_EvaluateLbw(image,impact,&e) && !FF_LbwFixEnabled(),"no LBW evaluation after a refusal");
    printf("FieldingFixes refusal fixture (%s): %u checks, %u failures. No live game executed.\n",
           variant,checks,failures);
    free(before); VirtualFree(image,0,MEM_RELEASE);
    if (anonymous) VirtualFree(anonymous,0,MEM_RELEASE);
    return failures?1:0;
}

static void make_config(FF_Config *c,int full) {
    memset(c,0,sizeof(*c));
    c->reaction_enabled=TRUE;c->reaction_delay_ms=200;c->exceptional_agility_fix=TRUE;
    c->raw_agility_threshold_fix=TRUE;c->accuracy_offset_fix=TRUE;c->collision_accuracy_offset_fix=TRUE;
    c->automatic_ground_dives_enabled=TRUE;c->automatic_ground_dive_chance=.5f;
    c->automatic_ground_dive_reach=3.25f;c->automatic_ground_dive_minimum_agility=70;
    c->spectacular_catches_enabled=TRUE;c->spectacular_catch_weight=2.0f;
    c->missed_effort_thresholds_enabled=TRUE;c->missed_dive_minimum_agility=70;
    c->missed_slide_minimum_agility=75;
    c->arm_strength_divisor_enabled=TRUE;c->arm_strength_divisor=5;
    c->uneven_bounce_enabled=TRUE;c->uneven_bounce_probability=.2f;c->uneven_bounce_minimum_horizontal_speed=5.0f;
    c->uneven_bounce_horizontal_speed_fraction=.2f;
    c->batsman_speed_enabled=TRUE;c->batsman_speed_base=.525f;c->batsman_speed_divisor=200;
    c->lbw_decision_fix=full;
    c->outfield_ordinary_catch_add=full?-5:17;
    c->outfield_exceptional_catch_add=full?-30:-12;
    c->close_ordinary_catch_add=full?5:-6;
    c->close_diving_catch_add=full?-25:4;
    c->disable_outfield_40m_bypass=full;
    c->disable_ordinary_keeper_bypass=full;
    c->invert_high_catch_bonus=full;
    c->early_byes_enabled=full;
    c->bye_window_ms=750.0f;
    c->bye_hard_limit_ms=1500.0f;
    if (full) {
        c->keeper_positions[0]=(FF_KeeperPosition){.98f,.42f};
        c->keeper_positions[1]=(FF_KeeperPosition){5.98f,.52f};
        c->keeper_positions[2]=(FF_KeeperPosition){9.48f,.52f};
        c->batter_transparency=40;
        c->keeper_transparency=65;
    } else {
        c->keeper_positions[0]=(FF_KeeperPosition){1.4f,-.35f};
        c->keeper_positions[1]=(FF_KeeperPosition){4.0f,0};
        c->keeper_positions[2]=(FF_KeeperPosition){8.2f,.8f};
        c->batter_transparency=0;
        c->keeper_transparency=100;
    }
}

int main(int argc,char **argv) {
    BYTE *image,*before; size_t size=0; FF_Config c={0};
    HMODULE plugin; void (*initialize)(void); LONG (*status)(void);
    if(argc<3 || argc>5) return 2;
    if(argc>=4 && !strcmp(argv[3],"chained")) return argc==5?run_chained(argv[2],argv[4]):2;
    if(argc>=4 && !strcmp(argv[3],"refuse")) return run_refuse(argv[2],argc==5?argv[4]:"bytes");
    if(argc==5) return 2;
    check(FF_LbwLineEligible(-.11f,-.11f,1,0,0),"LBW pitching and legside impact limits inclusive");
    check(FF_LbwLineEligible(.25f,.11f,1,0,0),"LBW may pitch outside off and hit on the offside limit");
    check(!FF_LbwLineEligible(-.11001f,0,1,0,0),"LBW rejects pitching beyond legside limit");
    check(!FF_LbwLineEligible(0,.11001f,1,0,0)&&
          !FF_LbwLineEligible(0,-.11001f,1,0,0),"played-shot impact rejects both sides beyond 11cm");
    check(FF_LbwLineEligible(0,.50f,1,0,1)&&FF_LbwLineEligible(0,-.50f,1,0,1),
          "leave waives impact limits on either side");
    check(!FF_LbwLineEligible(-.12f,.50f,1,0,1),"leave never waives pitching limit");
    check(FF_LbwLineEligible(.11f,0,1,1,0)&&!FF_LbwLineEligible(.12f,0,1,1,0),
          "left-handed pitching limit reverses world x");
    check(FF_LbwLineEligible(.11f,0,-1,0,0)&&!FF_LbwLineEligible(.12f,0,-1,0,0),
          "opposite bowling end reverses world x");
    check(FF_LbwLineEligible(-.11f,0,-1,1,0)&&!FF_LbwLineEligible(-.12f,0,-1,1,0),
          "opposite end and left hand reverse twice");
    check(!FF_LbwLineEligible(NAN,0,1,0,0)&&!FF_LbwLineEligible(0,INFINITY,1,0,1),
          "invalid line coordinates fail eligibility");
    check(FF_LbwChance(1,1)==.95f&&FF_LbwChance(2,1)==.45f,
          "accepted normal and wide-only contact receive 95 and 45 percent");
    check(FF_LbwChance(1,0)==.015f&&FF_LbwChance(2,0)==.015f&&
          FF_LbwChance(0,1)==0&&FF_LbwChance(0,0)==0,
          "rejected lines get 1.5 percent only with contact; no contact gets zero");
    check(!FF_LbwDecisionComplete(.015f)&&!FF_LbwDecisionComplete(.05f),
          "both native random branches retain the already-selected decision");
    check(FF_ShouldRejectExceptional(.81f,80)==1,"exceptional rejects above 80 percent");
    check(FF_ShouldRejectExceptional(.80f,80)==0,"exceptional allows exactly 80 percent");
    check(FF_ShouldRejectExceptional(.01f,0)==1,"zero agility rejects nonzero random");
    check(FF_IsAutomaticGroundDiveAction(0x4b)&&FF_IsAutomaticGroundDiveAction(0x4e)&&
          !FF_IsAutomaticGroundDiveAction(0x4a),"automatic ground-dive action range is exact");
    check(FF_IsOrdinaryGroundAction(0x0c)&&!FF_IsOrdinaryGroundAction(0x06)&&
          !FF_IsOrdinaryGroundAction(0x2b),"ordinary clean-ground classification excludes boundary and catch actions");
    check(FF_IsSpectacularCatchAction(0x2b)&&FF_IsSpectacularCatchAction(0x35)&&
          FF_IsSpectacularCatchAction(0x40)&&!FF_IsSpectacularCatchAction(0x3b),
          "spectacular catch set contains only requested reachable families");
    check(FF_WeightedCopies(.4f,2.5f)==3&&FF_WeightedCopies(.6f,2.5f)==2,
          "fractional spectacular weight uses stochastic extra copy");
    check(fabsf(FF_CorrectAccuracyOffset(.75f,80)-.0875f)<.00001f,"accuracy corrected formula A80");
    check(fabsf(FF_CorrectAccuracyOffset(.75f,100)-.0625f)<.00001f,"accuracy corrected formula A100");
    check(fabsf(FF_CorrectAccuracyOffset(.75f,0)-.1875f)<.00001f,"accuracy corrected formula A0");
    check(fabsf(FF_CorrectCollisionAccuracyOffset(.75f,80)-.0875f)<.00001f,"collision accuracy corrected formula A80");
    check(FF_ArmStrengthContribution(100,5)==20,"arm strength divisor 5 doubles native contribution");
    check(FF_ArmStrengthContribution(100,10)==10,"arm strength divisor 10 restores native contribution");
    check(FF_UnevenBounceSucceeds(.199f,.2f)==1,"uneven bounce succeeds below probability");
    check(FF_UnevenBounceSucceeds(.2f,.2f)==0,"uneven bounce uses a strict probability boundary");
    check(FF_UnevenBounceSucceeds(.5f,0.0f)==0,"zero uneven-bounce probability never succeeds");
    check(FF_UnevenBounceHorizontalEligible(3.0f,3.999f,5.0f)==0,"horizontal speed below 5 m/s is ineligible");
    check(FF_UnevenBounceHorizontalEligible(3.0f,4.0f,5.0f)==1,"horizontal speed exactly 5 m/s is eligible");
    check(fabsf(FF_UnevenBounceFraction(.5f,.2f)-.1f)<.00001f,"bounce fraction varies uniformly within configured maximum");
    check(FF_UnevenBounceFraction(0.0f,.2f)==0.0f,"bounce fraction range includes zero");
    check(fabsf(FF_UnevenBounceVelocity(.05f,3.0f,4.0f,.2f)-1.05f)<.00001f,"uneven bounce adds 20 percent of horizontal speed");
    image=map_file(argv[2],&size);check(image!=NULL,"mapped stock executable");if(!image)return 1;
    before=malloc(size);check(before!=NULL,"snapshot allocation");if(!before)return 1;memcpy(before,image,size);
    make_config(&c,argc==3);
    c.log_lbw_decisions=TRUE;
    check(FF_Install(image,&c,quiet),"install all selected fixes in a private mapped image");
    const uint32_t lbw_calls[]={0x152a7du,0x1d2f1du,0x1d306du,0x152a98u,0x152b06u};
    for(unsigned i=0;i<5;++i)
        check(image[lbw_calls[i]]==0xe8&&
              (!!memcmp(before+lbw_calls[i],image+lbw_calls[i],5)==!!c.lbw_decision_fix),
              "LBW enabled/disabled switch controls all five call sites together");
    check(!memcmp(before+0x15d5f7,image+0x15d5f7,6)&&
          !memcmp(before+0x15ddd8,image+0x15ddd8,6)&&
          !memcmp(before+0x15de2a,image+0x15de2a,6),"all removed run-out height operands remain native");
    {
        const struct { uint32_t rva; size_t length; } retired[] = {
            {0x1bad78,5},{0x1bc315,5},{0x1bb587,5},{0x1bc0dd,10},
            {0x3a1684,4},{0x13d5e0,7},{0x1bb4ba,5},{0x1bb977,5},{0x1bb9ed,5}
        };
        for(unsigned i=0;i<sizeof(retired)/sizeof(retired[0]);++i)
            check(!memcmp(before+retired[i].rva,image+retired[i].rva,retired[i].length),
                  "former keeper patch site matches the stock executable");
        check(!memcmp(before+0x386944,image+0x386944,4)&&
              !memcmp(before+0x39b390,image+0x39b390,8),"native catch tolerance constants are untouched");
    }
    check(image[0x1ac948]==FF_RawThresholdForDecodedGreaterThan(74)&&
          image[0x1aca55]==FF_RawThresholdForDecodedGreaterThan(69)&&
          image[0x1acaed]==FF_RawThresholdForDecodedAtLeast(70)&&
          image[0x1acbb6]==FF_RawThresholdForDecodedGreaterThan(69)&&
          image[0x1acc51]==FF_RawThresholdForDecodedAtLeast(70),
          "all five missed-effort gates use configured decoded Agility minima");
    check(!memcmp(image+0x1a9ca4,"\x90\x90\x90\x90\x90\x90",6)&&
          !memcmp(image+0x1a9cad,"\x90\x90\x90\x90\x90\x90",6)&&
          !memcmp(image+0x1a9cb6,"\x90\x90\x90\x90\x90\x90",6)&&
          !memcmp(image+0x1a9cbf,"\x90\x90\x90\x90\x90\x90",6),
          "four dormant automatic ground-dive actions continue through native validation");
    check(image[0x1b2d83]==0xe8&&memcmp(before+0x1b2d83,image+0x1b2d83,5),
          "action eligibility call is redirected through fallback/chance/Agility policy");
    check(image[0x1b32a5]==0xe8&&memcmp(before+0x1b32a5,image+0x1b32a5,5),
          "ground-dive reach call is configurable");
    check(image[0x1b359d]==0xe8&&memcmp(before+0x1b359d,image+0x1b359d,5),
          "candidate append call applies ordinary-fallback and spectacular weighting state");
    check(image[0x1b371c]==0xe8&&memcmp(before+0x1b371c,image+0x1b371c,5),
          "candidate scan call scopes fallback state to one automatic planning pass");
    check(image[0x1aa0ea]==0xe9,"actual exceptional gate is a bounded jump patch");
    check(memcmp(before+0x1a9e30,image+0x1a9e30,16)==0,"unrelated fixed 0.5/0.75 gate is unchanged");
    check(image[0x1aa3f8]==0xe9,"collision accuracy formula is a bounded jump patch");
    stub_native(image+0x1aa416,collision_accuracy_return);
    check(fabsf(collision_accuracy_entry(image+0x1aa3f8,80,.25f)-.0875f)<.00001f &&
          fabsf(collision_accuracy_entry(image+0x1aa3f8,100,-.25f)+.0625f)<.00001f,
          "the installed collision bridge applies the formula to positive and negative rolls");
    check(image[0x1ae711]==0xe9,"arm strength divisor is a bounded jump patch");
    check(image[0x1476f4]==0xe9,"rolling transition is redirected through the uneven-bounce gate");
    check(image[0x147727]==0xe8&&memcmp(before+0x147727,image+0x147727,5),"ground response call is redirected for the vertical impulse");
    check(image[0x15bb3c]==0xe8&&memcmp(before+0x15bb3c,image+0x15bb3c,5),"bat-contact call is redirected");
    check(image[0x1b8a00]==0xe9,"complete fielding-manager update has a bounded reaction gate");
    check(image[0x1b80e3]==0xe8&&memcmp(before+0x1b80e3,image+0x1b80e3,5),"trajectory-initialization selector remains reaction-gated");
    check(memcmp(before+0x1b7418,image+0x1b7418,5)==0&&memcmp(before+0x1b7424,image+0x1b7424,5)==0&&
          memcmp(before+0x1b7479,image+0x1b7479,5)==0&&memcmp(before+0x1b78b3,image+0x1b78b3,5)==0,
          "inner selector and animation calls are no longer patched individually");
    check(memcmp(before+0x1ac540,image+0x1ac540,3)==0,"fielder routine entry bytes unchanged");
    test_keeper_position(image,before,&c);
    test_camera_transparency(image,before,argc!=3);
    test_catching(image,before,&c);
    test_early_byes(image,before,c.early_byes_enabled);
    if (c.lbw_decision_fix) test_lbw_evaluation(image);
    else {
        FF_LbwEvaluation e={.size=sizeof(e)};
        const float impact[3]={0};
        check(!FF_LbwFixEnabled() && !FF_EvaluateLbw(image,impact,&e) && e.size==sizeof(e) &&
              e.api_version==FF_API_VERSION && !e.contact_pass,
              "FF_EvaluateLbw returns 0 when the LBW fix is off");
    }
    plugin=LoadLibraryA(argv[1]);check(plugin!=NULL,"load compiled ASI");
    if(plugin) {
        initialize=(void (*)(void))GetProcAddress(plugin,"InitializeASI");
        status=(LONG (*)(void))GetProcAddress(plugin,"GetFieldingFixesStatus");
        check(initialize&&status,"ASI exports loader entry and status");
        DWORD (*api_version)(void)=(DWORD (*)(void))(void *)GetProcAddress(plugin,"GetFieldingFixesApiVersion");
        BOOL (*lbw_enabled)(void)=(BOOL (*)(void))(void *)GetProcAddress(plugin,"GetFieldingFixesLbwFixEnabled");
        int (*evaluate)(void *,const float *,FF_LbwEvaluation *)=
            (int (*)(void *,const float *,FF_LbwEvaluation *))(void *)GetProcAddress(plugin,"FF_EvaluateLbw");
        check(api_version&&lbw_enabled&&evaluate&&api_version()==FF_API_VERSION,
              "ASI exports the versioned LBW API by its documented names");
        if(initialize&&status) { initialize(); initialize(); check(status()==-1,"incompatible non-game host rejects safely and idempotently"); }
        if(lbw_enabled&&evaluate) {
            FF_LbwEvaluation e={.size=sizeof(e)};
            const float impact[3]={0};
            check(!lbw_enabled()&&!evaluate(image,impact,&e),"a rejected host reports no LBW evaluation");
        }
        FreeLibrary(plugin);
    }
    printf("FieldingFixes native fixture: %u checks, %u failures. No live game executed.\n",checks,failures);
    free(before);VirtualFree(image,0,MEM_RELEASE);return failures?1:0;
}
