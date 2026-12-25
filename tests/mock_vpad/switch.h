// Net genoeg van libnx om vpad.c op een pc te draaien.
#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
typedef uint8_t u8; typedef uint32_t u32; typedef int32_t s32; typedef uint64_t u64; typedef int64_t s64; typedef u32 Result;
#define alignas(x) _Alignas(x)
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)
#define RGBA8_MAXALPHA(r, g, b) ((r) | (g) << 8 | (b) << 16 | 255u << 24)
typedef pthread_mutex_t Mutex;
#define mutexLock pthread_mutex_lock
#define mutexUnlock pthread_mutex_unlock
typedef struct { pthread_t id; } Thread;
#define threadCreate(th, f, a, st, n, p, c) (pthread_create(&(th)->id, NULL, (void *(*)(void *))(f), a))
#define threadStart(t) 0
#define threadWaitForExit(th) pthread_join((th)->id, NULL)
#define threadClose(t) ((void)0)
static inline void svcSleepThread(s64 ns) { usleep(ns / 1000); }
static inline u64 armGetSystemTick(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
#define armTicksToNs(t) (t)
enum { HidNpadButton_A = 1, HidNpadButton_Down = 1 << 15, HidNpadButton_Minus = 1 << 11, HidNpadButton_LeftSL = 1 << 24, HidNpadButton_RightSR = 1 << 27, HiddbgNpadButton_Home = 1 << 18, HiddbgNpadButton_Capture = 1 << 19 };
enum { HidDeviceType_JoyRight1 = 1, HidDeviceType_JoyLeft2, HidDeviceType_FullKey3, HidNpadInterfaceType_Bluetooth = 1 };
enum { HiddbgHdlsAttribute_HasVirtualSixAxisSensorAcceleration = 1, HiddbgHdlsAttribute_HasVirtualSixAxisSensorAngle = 2 };
typedef struct { s32 x, y; } HidAnalogStickState; typedef struct { float x, y, z; } HidVector;
typedef struct { u64 id; } HiddbgHdlsSessionId; typedef struct { u64 handle; } HiddbgHdlsHandle;
typedef struct { u8 deviceType, npadInterfaceType; u32 singleColorBody, singleColorButtons, colorLeftGrip, colorRightGrip; } HiddbgHdlsDeviceInfo;
typedef struct { u32 battery_level, flags; u64 buttons; HidAnalogStickState analog_stick_l, analog_stick_r; HidVector six_axis_sensor_acceleration, six_axis_sensor_angle; u32 attribute; } HiddbgHdlsState;
typedef struct { s32 total_entries; struct { HiddbgHdlsDeviceInfo device; HiddbgHdlsHandle handle; HiddbgHdlsState state; } entries[16]; } HiddbgHdlsStateList;
Result hiddbgInitialize(void); void hiddbgExit(void); Result hiddbgAttachHdlsWorkBuffer(HiddbgHdlsSessionId *, void *, size_t); Result hiddbgReleaseHdlsWorkBuffer(HiddbgHdlsSessionId);
Result hiddbgAttachHdlsVirtualDevice(HiddbgHdlsHandle *, const HiddbgHdlsDeviceInfo *); Result hiddbgDetachHdlsVirtualDevice(HiddbgHdlsHandle);
Result hiddbgSetHdlsState(HiddbgHdlsHandle, const HiddbgHdlsState *); Result hiddbgDumpHdlsStates(HiddbgHdlsSessionId, HiddbgHdlsStateList *);
