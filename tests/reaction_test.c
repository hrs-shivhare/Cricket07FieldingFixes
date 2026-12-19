/* Offline hook/ABI fixture: the EXE is mapped as data, and each invoked
 * native entry is replaced by a typed C stub. No stock game code is run. */
#include "../src/fielding.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failures, updates[12];
__attribute__((used)) static volatile unsigned full_updates;
static float step_seen;

static void check(int yes,const char *name) {
    ++checks;
    if(!yes) { ++failures; fprintf(stderr,"FAIL: %s\n",name); }
}
static void quiet(const char *s) { (void)s; }
typedef void (__attribute__((thiscall)) *Update)(void *,float);
static BYTE *map_image(const char *path,size_t *size) {
    FILE *f=fopen(path,"rb"); BYTE *disk=NULL,*mapped=NULL; long n;
    IMAGE_DOS_HEADER *dos; IMAGE_NT_HEADERS32 *pe; IMAGE_SECTION_HEADER *s;
    if(!f) return NULL;
    if(fseek(f,0,SEEK_END)||(n=ftell(f))<64||fseek(f,0,SEEK_SET)) goto done;
    disk=malloc((size_t)n);
    if(!disk||fread(disk,1,(size_t)n,f)!=(size_t)n) goto done;
    dos=(IMAGE_DOS_HEADER *)disk; pe=(IMAGE_NT_HEADERS32 *)(disk+dos->e_lfanew);
    *size=pe->OptionalHeader.SizeOfImage;
    mapped=VirtualAlloc(NULL,*size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if(!mapped) goto done;
    memcpy(mapped,disk,pe->OptionalHeader.SizeOfHeaders); s=IMAGE_FIRST_SECTION(pe);
    for(unsigned i=0;i<pe->FileHeader.NumberOfSections;++i)
        memcpy(mapped+s[i].VirtualAddress,disk+s[i].PointerToRawData,s[i].SizeOfRawData);
done:
    free(disk);fclose(f);return mapped;
}
static void stub(BYTE *image,uint32_t va,const void *target) {
    BYTE *at=image+va-0x400000u; DWORD old;
    uint32_t delta=(uint32_t)(uintptr_t)target-(uint32_t)(uintptr_t)(at+5);
    VirtualProtect(at,5,PAGE_EXECUTE_READWRITE,&old);
    at[0]=0xe9;memcpy(at+1,&delta,4);
    FlushInstructionCache(GetCurrentProcess(),at,5);
    /* These pages are private fixture memory; retain execute permission. */
}
static void __attribute__((thiscall)) fielder_update_stub(void *actor,float step) {
    ++updates[*(unsigned *)((BYTE *)actor+0x280)];
    step_seen=step;
}
__attribute__((naked)) static void full_update_stub(void) {
    __asm__ volatile("incl _full_updates\n\taddl $16,%esp\n\tret $4\n\t");
}
static void test_reaction(BYTE *image) {
    const void *vtable[12]={0};
    BYTE team[0xdc]={0};
    BYTE players[6][0x2d4]={{0}};
    const uint32_t roles[]={1,2,3,4,10,11};
    const uint32_t sequences[]={3,2,0,3,0,3};
    Update update=(Update)(image+0x1b8a00);
    vtable[0x2c/4]=fielder_update_stub;
    for (unsigned i=0; i<6; ++i) {
        *(const void ***)players[i]=vtable;
        *(uint32_t *)(players[i]+0x280)=roles[i];
        *(uint32_t *)(players[i]+0x288)=roles[i];
        *(uint32_t *)(players[i]+0x2b8)=sequences[i];
        ((BYTE **)(team+0xc))[i]=players[i];
    }
    *(uint32_t *)(team+0x3c)=6;
    team[0xdb]=4;
    stub(image,0x5b8a0a,full_update_stub);
    update(team,.02f);
    check(full_updates==1&&updates[1]==0&&updates[10]==0,
          "unarmed delay runs full manager update");
    FF_StartReaction();
    update(team,.02f);
    check(full_updates==1&&updates[1]==1&&updates[10]==1&&step_seen==.02f,
          "pending delay dispatches slip and keeper updates at the original timestep");
    check(updates[2]==0&&updates[3]==0&&updates[4]==0&&updates[11]==0,
          "pending delay pauses ordinary, non-slip close, and bowling actors");
    Sleep(250);
    update(team,.02f);
    check(full_updates==2&&updates[1]==1&&updates[10]==1,
          "after deadline full native update resumes with no duplicate actor dispatch");
}

int main(int argc,char **argv) {
    BYTE *image;
    size_t image_size=0;
    FF_Config config={0};
    if(argc!=2) return 2;
    image=map_image(argv[1],&image_size);
    check(image!=NULL,"map stock image as private fixture data");
    if(!image)return 1;
    config.reaction_enabled=TRUE;
    config.reaction_delay_ms=200;
    config.batter_transparency=-1;
    config.keeper_transparency=-1;
    if (!FF_Install(image,&config,quiet)) {
        fprintf(stderr,"FAIL: install reaction patch in private fixture image\n");
        VirtualFree(image,0,MEM_RELEASE);
        return 1;
    }
    test_reaction(image);
    printf("Fielding reaction fixture: %u checks, %u failures. No game executed.\n",checks,failures);
    VirtualFree(image,0,MEM_RELEASE);
    return failures?1:0;
}
