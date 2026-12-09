#include "D:/datn/SmartIR_ESP32S3_Firmware-main/iot_ir_ac_hybrid/ac_onboard_phase.h"

static_assert(!acPairingPhaseActive(AcOnboardPhase::kIdle), "Idle must allow control");
static_assert(!acPairingPhaseActive(AcOnboardPhase::kDone), "Completed pair must unlock");
static_assert(!acPairingPhaseActive(AcOnboardPhase::kFailed), "Failed pair must not stay busy");
static_assert(acPairingPhaseActive(AcOnboardPhase::kPairWarmup), "Warmup owns RX");
static_assert(acPairingPhaseActive(AcOnboardPhase::kWaitPowerOn), "ON capture owns RX");
static_assert(acPairingPhaseActive(AcOnboardPhase::kWaitTempUp), "UP capture owns RX");
static_assert(acPairingPhaseActive(AcOnboardPhase::kWaitTempDown), "DOWN capture owns RX");
static_assert(acPairingPhaseActive(AcOnboardPhase::kWaitPowerOff), "OFF capture owns RX");
static_assert(acPairingPhaseActive(AcOnboardPhase::kProbing), "Probe/finalization stays busy");
static_assert(!acPassiveRemoteSyncAllowed(AcOnboardPhase::kWaitPowerOn, false), "Passive sync must not steal pair frames");
static_assert(!acPassiveRemoteSyncAllowed(AcOnboardPhase::kDone, true), "Passive sync must not steal learn frames");
static_assert(acPassiveRemoteSyncAllowed(AcOnboardPhase::kDone, false), "Passive sync resumes after pair");
static_assert(acPassiveRemoteSyncAllowed(AcOnboardPhase::kFailed, false), "Failure releases RX ownership");
static_assert(!acSerialLearnExpired(60999, 1000, 60000), "Do not expire early");
static_assert(acSerialLearnExpired(61000, 1000, 60000), "Expire at the deadline");
static_assert(!acSerialLearnExpired(0x10, 0xfffffff0, 60000), "Handle millis wrap without early expiry");
static_assert(acSerialLearnExpired(0x30, 0xfffffff0, 64), "Handle expiry across millis wrap");
