/* Optional instrumentation only. PMU ownership is local to each measured
 * thread; these counters include native calls. GPU records are sampled work
 * observations, not per-draw times or exclusive utilization. */
#if defined(KH1_VITA) && defined(KH1_DEEP_PROFILE)
#include "common.h"
#include "platform/deep_profile.h"
#include "vita.h"
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <libperf.h>
#include <psp2_gpuprof_work.h>
#include <stdio.h>
#include <string.h>
#include "profile_gate.h"

extern volatile unsigned kh1_vita_game_frame;
typedef struct {
    unsigned sequence, calls, last_poll;
    int started, error;
    SceUID thread;
    unsigned values[7];
} Cpu;
static Cpu cpus[3];
static int cpu_enabled;
static const unsigned events[6] = {3,5,6,7,0x10,0x68};
static const char *roles[3] = {"game","gs-worker","gpu-submit"};
#define GPU_SAMPLES 2048
typedef struct {
    unsigned long long before,after;
    unsigned frame,clock_before,clock_after;
    int result;
    Psp2GpuProfWork work;
} Gpu;
static Gpu gpu_samples[GPU_SAMPLES];
static unsigned gpu_first_frame;
static int gpu_manual,scope_enabled,flow_enabled;
static unsigned long long gpu_nonce;
static unsigned scope_us[8],scope_calls[8];
static const char *scope_names[8]={"ab0e0","ae010","afac0","b1ab8","b3870","b6910","b8198","ppp-total"};

/* The PS2 renderer is translated in two distinct CPU stages before vitaGL
 * reaches the GPU.  Sample both stages without reading seven PMU counters for
 * every vertex or draw.  Divisors are powers of two so the per-role LCG can
 * select from independent high bits rather than a fixed low-bit phase. Spans overlap by design and
 * therefore are diagnostic attribution, not an additive frame breakdown. */
#define FLOW_COUNT 9
static const char *flow_names[FLOW_COUNT]={
    "record-prim","record-strip","record-native","submit-frame","submit-expand",
    "submit-scene","submit-transfer","submit-state","submit-draw"
};
static const unsigned flow_divisor[FLOW_COUNT]={512,256,64,8,8,128,128,1024,512};
static unsigned flow_rng[FLOW_COUNT]={1,2,3,4,5,6,7,8,9};
static unsigned flow_calls[FLOW_COUNT],flow_samples[FLOW_COUNT],flow_us[FLOW_COUNT],flow_probe_us[FLOW_COUNT];
static unsigned flow_events[FLOW_COUNT][7];

Kh1ProfileScope kh1_profile_scope_begin(void) {
    Kh1ProfileScope s={0,0};
    if(scope_enabled) {s.stamp=(unsigned)sceKernelGetSystemTimeWide();s.on=1;}
    return s;
}
void kh1_profile_scope_end(unsigned role,Kh1ProfileScope s) {
    if(s.on && role<8) {
        unsigned dt=(unsigned)sceKernelGetSystemTimeWide()-s.stamp;
        __atomic_fetch_add(&scope_us[role],dt,__ATOMIC_RELAXED);
        __atomic_fetch_add(&scope_calls[role],1,__ATOMIC_RELAXED);
    }
}

static int read_pmu(unsigned values[7]) {
    int i,rc=scePerfArmPmonGetCounterValue(0,31,&values[0]);
    for(i=0;i<6 && rc>=0;i++)rc=scePerfArmPmonGetCounterValue(0,i,&values[i+1]);
    return rc;
}

Kh1ProfileFlow kh1_profile_flow_begin(unsigned role) {
    Kh1ProfileFlow s={0};
    unsigned pick,t0;
    if(!flow_enabled || role>=FLOW_COUNT || !cpus[2].started || cpus[2].error)return s;
    __atomic_fetch_add(&flow_calls[role],1,__ATOMIC_RELAXED);
    pick=flow_rng[role]=flow_rng[role]*1664525u+1013904223u;
    if(!kh1_profile_flow_selected(pick,flow_divisor[role]))return s;
    if(cpus[2].thread!=sceKernelGetThreadId())return s;
    t0=(unsigned)sceKernelGetSystemTimeWide();
    if(read_pmu(s.values)<0)return s;
    s.stamp=(unsigned)sceKernelGetSystemTimeWide();
    __atomic_fetch_add(&flow_probe_us[role],s.stamp-t0,__ATOMIC_RELAXED);
    s.on=1;
    return s;
}

void kh1_profile_flow_end(unsigned role,Kh1ProfileFlow s) {
    unsigned end,after,values[7];
    int i;
    if(!s.on || role>=FLOW_COUNT)return;
    end=(unsigned)sceKernelGetSystemTimeWide();
    if(read_pmu(values)<0)return;
    after=(unsigned)sceKernelGetSystemTimeWide();
    __atomic_fetch_add(&flow_probe_us[role],after-end,__ATOMIC_RELAXED);
    __atomic_fetch_add(&flow_us[role],end-s.stamp,__ATOMIC_RELAXED);
    for(i=0;i<7;i++)__atomic_fetch_add(&flow_events[role][i],values[i]-s.values[i],__ATOMIC_RELAXED);
    __atomic_fetch_add(&flow_samples[role],1,__ATOMIC_RELAXED);
}

void kh1_profile_cpu_tick(int role) {
    Cpu *p;
    unsigned now, values[7];
    int i,rc=0;
    if (!__atomic_load_n(&cpu_enabled,__ATOMIC_ACQUIRE) || role<0 || role>=3) return;
    p=&cpus[role];
    if (p->error) return;
    if (role && (++p->calls&15)) return;
    now=(unsigned)sceKernelGetSystemTimeWide();
    if (p->started && now-p->last_poll<100000) return;
    if (!p->started) {
        rc=scePerfArmPmonStop(0);
        for(i=0;i<6 && rc>=0;i++) rc=scePerfArmPmonSelectEvent(0,i,events[i]);
        if(rc>=0) rc=scePerfArmPmonReset(0);
        if(rc>=0) rc=scePerfArmPmonStart(0);
        if(rc<0) {p->error=rc;kh1_vita_log("kh1-profile: %s init failed %08x\n",roles[role],rc);return;}
        p->thread=sceKernelGetThreadId();
        p->started=1;
    }
    rc=scePerfArmPmonGetCounterValue(0,31,&values[0]);
    for(i=0;i<6 && rc>=0;i++) rc=scePerfArmPmonGetCounterValue(0,i,&values[i+1]);
    if(rc<0) {p->error=rc;return;}
    /* One writer per role; the watchdog copies only an unchanged even epoch.
       Atomic fields avoid a C data race while the reader retries. */
    __atomic_add_fetch(&p->sequence,1,__ATOMIC_SEQ_CST);
    for(i=0;i<7;i++) __atomic_store_n(&p->values[i],values[i],__ATOMIC_RELAXED);
    /* 32-bit elapsed microseconds are sufficient for the bounded deltas. */
    __atomic_store_n(&p->last_poll,now,__ATOMIC_RELAXED);
    __atomic_add_fetch(&p->sequence,1,__ATOMIC_SEQ_CST);
}

void kh1_profile_report(void) {
    static unsigned previous[3][7], stamps[3];
    unsigned value[7],stamp,s0,s1,delta[7];
    int role,i,retry;
    if(__atomic_load_n(&cpu_enabled,__ATOMIC_ACQUIRE)) for(role=0;role<3;role++) {
        Cpu *p=&cpus[role];
        for(retry=0;retry<4;retry++) {
            s0=__atomic_load_n(&p->sequence,__ATOMIC_SEQ_CST);
            if(!s0 || (s0&1)) continue;
            for(i=0;i<7;i++) value[i]=__atomic_load_n(&p->values[i],__ATOMIC_RELAXED);
            stamp=__atomic_load_n(&p->last_poll,__ATOMIC_RELAXED);
            s1=__atomic_load_n(&p->sequence,__ATOMIC_SEQ_CST);
            if(s0==s1) break;
        }
        if(retry==4 || stamp==stamps[role]) continue;
        for(i=0;i<7;i++) delta[i]=value[i]-previous[role][i];
        /* Reject intervals long enough to risk undetected cycle wrap at
           supported Vita clocks; first snapshot establishes the baseline. */
        if(stamps[role] && stamp-stamps[role]<4000000u)
            kh1_vita_log("kh1-profile: cpu %s dt_us=%u cycles=%u dcache=%u dtlb=%u reads=%u writes=%u branch_miss=%u instruction_rename=%u\n",
                roles[role],stamp-stamps[role],delta[0],delta[1],delta[2],delta[3],delta[4],delta[5],delta[6]);
        for(i=0;i<7;i++) previous[role][i]=value[i];
        stamps[role]=stamp;
    }
    if(scope_enabled) {
        static unsigned us0[8],n0[8];
        for(i=0;i<8;i++) {
            unsigned us=__atomic_load_n(&scope_us[i],__ATOMIC_RELAXED);
            unsigned n=__atomic_load_n(&scope_calls[i],__ATOMIC_RELAXED);
            if(n!=n0[i]) kh1_vita_log("kh1-profile: scope %s dt_us=%u calls=%u inclusive_elapsed=1\n",scope_names[i],us-us0[i],n-n0[i]);
            us0[i]=us;n0[i]=n;
        }
    }
    if(flow_enabled) {
        static unsigned calls0[FLOW_COUNT],samples0[FLOW_COUNT],us0[FLOW_COUNT],probe0[FLOW_COUNT];
        static unsigned events0[FLOW_COUNT][7];
        for(role=0;role<FLOW_COUNT;role++) {
            unsigned calls=__atomic_load_n(&flow_calls[role],__ATOMIC_RELAXED);
            unsigned samples=__atomic_load_n(&flow_samples[role],__ATOMIC_RELAXED);
            if(calls!=calls0[role] || samples!=samples0[role]) {
                unsigned us=__atomic_load_n(&flow_us[role],__ATOMIC_RELAXED);
                unsigned probe=__atomic_load_n(&flow_probe_us[role],__ATOMIC_RELAXED);
                for(i=0;i<7;i++)value[i]=__atomic_load_n(&flow_events[role][i],__ATOMIC_RELAXED);
                kh1_vita_log("kh1-profile: flow %s calls=%u samples=%u divisor=%u sample_us=%u probe_us=%u cycles=%u dcache=%u dtlb=%u reads=%u writes=%u branch_miss=%u instruction_rename=%u overlapping=1\n",
                    flow_names[role],calls-calls0[role],samples-samples0[role],flow_divisor[role],
                    us-us0[role],probe-probe0[role],value[0]-events0[role][0],value[1]-events0[role][1],
                    value[2]-events0[role][2],value[3]-events0[role][3],value[4]-events0[role][4],
                    value[5]-events0[role][5],value[6]-events0[role][6]);
                calls0[role]=calls;samples0[role]=samples;us0[role]=us;probe0[role]=probe;
                for(i=0;i<7;i++)events0[role][i]=value[i];
            }
        }
    }
}

static void state(FILE *f,const Psp2GpuProfWorkState *s) {
    fprintf(f,",%08x,%u,%u,%08x,%u,%u",s->ta_pid,s->ta_frame,s->ta_scene,s->render_pid,s->render_frame,s->render_scene);
}
static int gpu_sampler(SceSize args,void *argp) {
    Psp2GpuProfInfo info;
    unsigned used=0,i,c;
    int rc;
    char path[192];
    FILE *f;
    (void)args;(void)argp;
    memset(&info,0,sizeof(info));
    rc=psp2GpuProfGetInfo(&info);
    if(rc || info.status || !(info.capabilities&PSP2_GPUPROF_CAP_WORK_OBSERVATIONS)) {
        kh1_vita_log("kh1-profile: GPU unavailable rc=%08x status=%08x\n",rc,info.status);return 0;
    }
    while(kh1_vita_game_frame<gpu_first_frame) sceKernelDelayThread(100000);
    if(gpu_manual) {
        char request[192],line[96];
        unsigned pid=(unsigned)sceKernelGetProcessId();
        snprintf(request,sizeof request,"%s/gpu-profile.request",kh1_vita_dir);
        kh1_vita_log("kh1-profile: GPU manual armed pid=%08x nonce=%llu request=%s\n",pid,gpu_nonce,request);
        for(;;) {
            int accepted=0;
            FILE *in=fopen(request,"r");
            if(in) {
                if(fgets(line,sizeof line,in))accepted=kh1_profile_request_matches(line,pid,gpu_nonce);
                fclose(in);
            }
            if(accepted) {remove(request);break;}
            sceKernelDelayThread(500000);
        }
        kh1_vita_log("kh1-profile: GPU manual request accepted frame=%u\n",kh1_vita_game_frame);
    }
    kh1_vita_log("kh1-profile: GPU capture starts frame=%u, %u samples requested, delay=5000 us\n",kh1_vita_game_frame,GPU_SAMPLES);
    for(used=0;used<GPU_SAMPLES;used++) {
        Gpu *s=&gpu_samples[used];
        s->frame=kh1_vita_game_frame;
        s->clock_before=scePowerGetGpuClockFrequency();
        s->before=sceKernelGetSystemTimeWide();
        s->result=psp2GpuProfReadWork(&s->work);
        s->after=sceKernelGetSystemTimeWide();
        s->clock_after=scePowerGetGpuClockFrequency();
        sceKernelDelayThread(5000);
    }
    /* Export only after the capture: storage writes do not contaminate the
       measured interval. A missing footer is an incomplete capture. */
    snprintf(path,sizeof(path),"%s/gpu-profile.csv",kh1_vita_dir);
    f=fopen(path,"w");
    if(!f) {kh1_vita_log("kh1-profile: GPU export open failed\n");return 0;}
    fprintf(f,"kh-gpu-work,1\npid,%08x\nbackend,%08x,%u\n",(unsigned)sceKernelGetProcessId(),info.driver_fingerprint,info.abi);
    for(i=0;i<used;i++) {
        Gpu *s=&gpu_samples[i];
        fprintf(f,"call,%u,%u,%llu,%llu,%d,%u,%u\n",i,s->frame,s->before,s->after,s->result,s->clock_before,s->clock_after);
        if(s->result) continue;
        for(c=0;c<4;c++) {
            Psp2GpuProfWorkCore *w=&s->work.cores[c];
            fprintf(f,"work,%u,%u,%u,%u,%08x,%08x",i,c,w->timer_before,w->timer_after,w->fragment_signal,w->flags);
            state(f,&w->before);state(f,&w->after);fputc('\n',f);
        }
    }
    fprintf(f,"end,%u\n",used);
    rc=ferror(f);if(fclose(f))rc=1;
    kh1_vita_log("kh1-profile: GPU export %s, %u samples in %s\n",rc?"FAILED":"complete",used,path);
    return 0;
}

void kh1_profile_init(int cpu,int gpu,unsigned first_frame,int manual_gpu,int scopes,int flows) {
    scope_enabled=scopes;
    kh1_vita_log("kh1-profile: scopes=%d (inclusive elapsed; nested scopes are not additive)\n",scopes);
    if(cpu) {
        int status=-1;
        SceUID id=sceKernelLoadStartModule("app0:libperf.suprx",0,NULL,0,NULL,&status);
        __atomic_store_n(&cpu_enabled,id>=0 && status==0,__ATOMIC_RELEASE);
        kh1_vita_log("kh1-profile: CPU SELF-only module=%08x start=%08x enabled=%d; events=03,05,06,07,10,68\n",id,status,cpu_enabled);
    }
    flow_enabled=flows && __atomic_load_n(&cpu_enabled,__ATOMIC_ACQUIRE);
    kh1_vita_log("kh1-profile: flows=%d enabled=%d (sampled overlapping recorder/submit spans; divisors 512,256,64,8,8,128,128,1024,512)\n",
        flows,flow_enabled);
    if(gpu) {
        SceUID thread;
        gpu_first_frame=first_frame;
        gpu_manual=manual_gpu;
        gpu_nonce=sceKernelGetSystemTimeWide();
        thread=sceKernelCreateThread("kh1_gpuprof",gpu_sampler,0x10000108,0x10000,0,SCE_KERNEL_CPU_MASK_SYSTEM,0);
        if(thread<0)thread=sceKernelCreateThread("kh1_gpuprof",gpu_sampler,0x10000108,0x10000,0,SCE_KERNEL_CPU_MASK_USER_ALL,0);
        if(thread>=0) {
            int rc=sceKernelStartThread(thread,0,0);
            kh1_vita_log("kh1-profile: GPU sampler thread=%08x start=%08x\n",thread,rc);
        } else kh1_vita_log("kh1-profile: GPU sampler creation failed %08x\n",thread);
    }
}
#endif
