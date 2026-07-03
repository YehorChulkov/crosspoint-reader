#pragma once

// RAII heap-relief guard for heap-heavy operations while a BLE remote is active.
//
// Problem (audit finding, M-version item 2): the NimBLE host + BT controller
// hold ~30-40 KB of heap for the whole reading session (the PoC never calls
// end() so the remote stays usable between pages). But EPUB book-open CSS
// parsing needs ~64 KB contiguous and per-chapter inflate needs a ~32 KB
// window, so with BLE resident heavier books silently drop CSS/images and heap
// min-free fell to ~4 KB (one allocation from OOM) — see crash log 2026-07-03.
//
// Fix: wrap each heap-heavy build in a BleRadioRelief. On construction it frees
// the BLE stack's RAM (BleHid.end()) so the build has the full heap; on
// destruction it flags the main loop to bring BLE back up (begin() must run in
// the main-loop context at full CPU frequency — the connect-crash root cause —
// so we never call begin() from here). Bonds persist in NVS across end()/begin()
// and poll() auto-reconnects, so the remote re-links within a couple of seconds.
//
// This only fires at book-open and uncached-chapter crossings (both already run
// behind a loading popup for seconds), NOT on every page turn, so the brief
// re-link is not disruptive to normal reading. If BLE is not currently resident
// (safe mode, turned off, or not yet initialised) the guard is a no-op.
class BleRadioRelief {
 public:
  BleRadioRelief();
  ~BleRadioRelief();

  BleRadioRelief(const BleRadioRelief&) = delete;
  BleRadioRelief& operator=(const BleRadioRelief&) = delete;

  // True when a relief released the stack and the main loop still owes a
  // re-init. main.cpp polls this once per iteration and re-begins BLE.
  static bool reinitPending();
  static void clearReinitPending();

 private:
  bool released_ = false;
};
