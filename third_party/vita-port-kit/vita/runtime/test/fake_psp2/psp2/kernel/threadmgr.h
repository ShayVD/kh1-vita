#ifndef FAKE_PSP2_THREADMGR_H
#define FAKE_PSP2_THREADMGR_H
#include "../types.h"
typedef int (*SceKernelThreadEntry)(SceSize args, void *argp);
enum { SCE_THREAD_RUNNING = 1, SCE_THREAD_READY = 2, SCE_THREAD_WAITING = 8, SCE_THREAD_DORMANT = 16 };
typedef struct {
    SceSize size;
    char name[32];
    unsigned int status;
    void *stack;
    int stackSize;
    int currentPriority;
    int currentCpuAffinityMask;
    int currentCpuId;
    int lastExecutedCpuId;
    unsigned int waitType;
    SceUID waitId;
    SceUInt64 runClocks;
    unsigned int intrPreemptCount, threadPreemptCount;
} SceKernelThreadInfo;
typedef struct {
    SceSize size;
    SceUID semaId;
    char name[32];
    SceUInt attr;
    int initCount, currentCount, maxCount, numWaitThreads;
} SceKernelSemaInfo;
typedef struct {
    SceSize size;
    SceUID evfId;
    char name[32];
    SceUInt attr, initPattern, currentPattern;
    int numWaitThreads;
} SceKernelEventFlagInfo;
typedef struct {
    SceSize size;
    SceUID mutexId;
    char name[32];
    SceUInt attr;
    int initCount, currentCount;
    SceUID currentOwnerId;
    int numWaitThreads;
} SceKernelMutexInfo;
#define SCE_KERNEL_CPU_MASK_USER_2 0x40000
SceUID sceKernelCreateThread(const char *name, SceKernelThreadEntry entry, int prio, SceSize stack, unsigned int attr,
                             int cpu_mask, const void *option);
int sceKernelStartThread(SceUID id, SceSize args, void *argp);
int sceKernelDelayThread(unsigned int us);
SceUID sceKernelGetThreadId(void);
int sceKernelGetThreadInfo(SceUID id, SceKernelThreadInfo *info);
SceInt64 sceKernelGetSystemTimeWide(void);
SceUID sceKernelCreateMutex(const char *name, SceUInt attr, int init, void *option);
int sceKernelLockMutex(SceUID id, int count, unsigned int *timeout);
int sceKernelUnlockMutex(SceUID id, int count);
int sceKernelGetMutexInfo(SceUID id, SceKernelMutexInfo *info);
SceUID sceKernelCreateSema(const char *name, SceUInt attr, int init, int max, void *option);
int sceKernelSignalSema(SceUID id, int n);
int sceKernelWaitSema(SceUID id, int n, SceUInt *timeout);
int sceKernelGetSemaInfo(SceUID id, SceKernelSemaInfo *info);
int sceKernelGetEventFlagInfo(SceUID id, SceKernelEventFlagInfo *info);
#endif
