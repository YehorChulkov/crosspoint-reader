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
  // NEUTRALISED 2026-07-04: on real hardware, tearing the stack down with
  // BleHid.end() from the book-open call-stack crashes (an active R500 link is
  // auto-reconnected by poll(), so end() runs against a live connection). Two
  // such crashes tripped the crash-guard into BLE-safe-mode. Until the NimBLE
  // teardown is root-caused (needs the SD /crash_report.txt backtrace), the
  // relief is a no-op: BLE stays resident for the whole session, exactly like
  // the working PoC (b0a6488). Trade-off returns — a very heavy EPUB may drop
  // CSS/images under heap pressure — but that degrades gracefully, no crash.
  released_ = false;
}

BleRadioRelief::~BleRadioRelief() {
  // Don't call begin() here: it must run in the main-loop context at full
  // frequency. Flag it instead; main.cpp brings the stack back next iteration.
  if (released_) s_reinitPending = true;
}

bool BleRadioRelief::reinitPending() { return s_reinitPending; }
void BleRadioRelief::clearReinitPending() { s_reinitPending = false; }
