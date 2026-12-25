// Minimale nabootsing van de libnx-functies die ble_link.c gebruikt, om de verbindingslogica op een pc te testen.
#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int32_t s32; typedef int64_t s64;
typedef u32 Result;
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)
typedef pthread_mutex_t Mutex; // nul-geinitialiseerd is geldig op Linux
#define mutexLock pthread_mutex_lock
#define mutexUnlock pthread_mutex_unlock
typedef struct { int x; } Event;
typedef struct { pthread_t t; void (*f)(void *); void *a; } Thread;
typedef struct { s32 x, y; } HidAnalogStickState;
typedef struct { u8 address[6]; } BtdrvAddress;
typedef struct { u32 size; u8 uuid[16]; } BtdrvGattAttributeUuid;
typedef struct { u16 company_id; u8 pattern_data[6]; } BtdrvBleAdvertisePacketParameter;
typedef struct { u8 unk_x0; BtdrvAddress addr; u8 unk_x7[0x139]; s32 count, unk_x144; } BtdrvBleScanResult;
typedef struct { u32 connection_handle; BtdrvAddress addr; u8 pad[2]; } BtdrvBleConnectionInfo;
typedef struct { u16 min_conn_interval, max_conn_interval, min_ce_length, max_ce_length, slave_latency, supervision_tout; } BtdrvBleConnectionParameter;
typedef struct { u8 unk_x0; u32 unk_x4; u8 unk_x8; BtdrvGattAttributeUuid uuid0, uuid1, uuid2; u64 size; u8 data[0x200]; } BtdrvBleClientGattOperationInfo;
typedef struct { u8 instance_id, pad[3]; BtdrvGattAttributeUuid uuid; } BtdrvGattId;
typedef struct { u8 unk_x0[4]; BtdrvGattAttributeUuid uuid; u16 handle; u8 unk_x1A[2]; u16 instance_id, end_group_handle; u8 primary_service, pad[3]; } BtmGattService;
typedef struct { u8 unk_x0[4]; BtdrvGattAttributeUuid uuid; u16 handle; u8 unk_x1A[2]; u16 instance_id; u8 properties, unk_x1F[5]; } BtmGattCharacteristic;
typedef struct { u8 unk_x0[4]; BtdrvGattAttributeUuid uuid; u16 handle; u8 unk_x1A[6]; } BtmGattDescriptor;
void svcSleepThread(s64 ns);
Result eventWait(Event *, u64 ns); void eventClose(Event *);
Result threadCreate(Thread *, void (*)(void *), void *, void *, size_t, int, int);
Result threadStart(Thread *); Result threadWaitForExit(Thread *); Result threadClose(Thread *);
typedef struct { u8 unk_x0, pad[3]; BtdrvGattAttributeUuid uuid; } BtmBleDataPath;
u64 armGetSystemTick(void); // nagebootste tijd in ns
#define armTicksToNs(t) (t)
#define armNsToTicks(t) (t)
Result btInitialize(void); void btExit(void); Result btdrvInitialize(void); void btdrvExit(void); Result btdrvEnableBle(void);
Result btdrvSetBleConnectionParameter(BtdrvAddress, const BtdrvBleConnectionParameter *, bool);
Result btRegisterBleEvent(Event *); Result btdevGetGattOperationResult(BtdrvBleClientGattOperationInfo *);
#define MOCK_ROUTE(P) \
Result P##Initialize(void); void P##Exit(void); Result P##StartBleScanForGeneral(BtdrvBleAdvertisePacketParameter); Result P##StopBleScanForGeneral(void); \
Result P##GetBleScanResultsForGeneral(BtdrvBleScanResult *, u8, u8 *); Result P##BleConnect(BtdrvAddress); Result P##BleDisconnect(u32); \
Result P##BleGetConnectionState(BtdrvBleConnectionInfo *, u8, u8 *); Result P##GetGattServices(u32, BtmGattService *, u8, u8 *); \
Result P##GetGattCharacteristics(u32, u16, BtmGattCharacteristic *, u8, u8 *); Result P##GetGattDescriptors(u32, u16, BtmGattDescriptor *, u8, u8 *); \
Result P##ConfigureBleMtu(u32, u16); Result P##GetBleMtu(u32, u16 *); Result P##RegisterBleGattDataPath(const BtmBleDataPath *);
MOCK_ROUTE(btm)
MOCK_ROUTE(btmu)
Result btLeClientRegisterNotification(u32, bool, const BtdrvGattId *, const BtdrvGattId *);
Result btLeClientWriteDescriptor(u32, bool, const BtdrvGattId *, const BtdrvGattId *, const BtdrvGattId *, const void *, size_t, u8);
Result btLeClientWriteCharacteristic(u32, bool, const BtdrvGattId *, const BtdrvGattId *, const void *, size_t, u8, bool);
Result pmdmntInitialize(void); void pmdmntExit(void); Result pmdmntGetProcessId(u64 *, u64); Result btmsysInitialize(void); void btmsysExit(void);
Result btmsysIsGamepadPairingStarted(bool *); Result btmsysCancelGamepadPairing(void); Result btmsysStartGamepadPairing(void);
typedef struct { u8 unk_x0[0x74]; } BtmGattClientConditionList; Result btmBleGetGattClientConditionList(BtmGattClientConditionList *);
Result btdrvConnectGattServer(u8, BtdrvAddress, bool, u64); Result btdrvCancelConnectGattServer(u8, BtdrvAddress, bool); Result btdrvDisconnectGattServer(u32); Result btdrvConfigureAttMtu(u32, u16);
