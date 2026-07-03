#include "util/BleRadioRelief.h"

#include <BleKeyboardHost.h>
#include <HalPowerManager.h>
#include <Logging.h>

namespace {
// Set by the guard's destructor, consumed by main.cpp's loop(). Not volatile-
// atomic-critical: only ever written/read from the main task (the reader build
// and the main loop run on the same task), so a plain bool is sufficient.
bool s_reinitPending = false;
}  // namespace

BleRadioRelief::BleRadioRelief() {
  // Only act when the stack is actually resident. isRunning() is false in safe
  // mode, when BLE is off, before the deferred init, and in non-BLE builds
  // (the capability-off stub returns false), so those all no-op cleanly.
  if (!BleHid.isRunning()) return;

  // end() tears down the controller and MUST run at full CPU/APB frequency, for
  // the same reason begin() does (a frequency change with the radio live wedges
  // the controller — the connect-time crash root cause).
  powerManager.setPowerSaving(false);
  LOG_INF("BLE", "Releasing BLE stack (~30-40KB) for heap-heavy build");
  BleHid.end();
  released_ = true;
}

BleRadioRelief::~BleRadioRelief() {
  // Don't call begin() here: it must run in the main-loop context at full
  // frequency. Flag it instead; main.cpp brings the stack back next iteration.
  if (released_) s_reinitPending = true;
}

bool BleRadioRelief::reinitPending() { return s_reinitPending; }
void BleRadioRelief::clearReinitPending() { s_reinitPending = false; }
