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

  // --- WiFi / BLE single-radio relief (network activities) ------------------
  // The ESP32-C3 has ONE radio shared by WiFi and BLE, and the resident NimBLE
  // stack holds ~30-40 KB of heap all session (min-free ~4 KB). Bringing WiFi up
  // while BLE is resident faults the controller (heap + radio coexistence) — the
  // device abort()s on the WiFi-selection menu and on softAP hotspot alike. So
  // every activity that turns the WiFi radio on must free BLE first.
  //
  // releaseForNetwork(): idempotent FULL teardown (BleHid.end(), which frees the
  // NimBLE heap and the radio) at full CPU frequency. Safe to call again while
  // already released, so nested network sub-activities (e.g. WifiSelection under
  // the web server) just no-op. ActivityManager calls this automatically right
  // before entering any activity whose isNetworkActivity() is true — before that
  // activity's first WiFi.mode()/begin()/softAP() — so the whole flow runs
  // BLE-free.
  //
  // networkReleaseActive(): true from releaseForNetwork() until the matching
  // restore. The main loop gates serviceBleRemote() (poll / auto-reconnect /
  // scan) on this so NimBLE is never touched while the WiFi radio owns the chip.
  // This is the load-bearing companion to the teardown: poll()'s auto-reconnect
  // notifying the connect task and racing the teardown/WiFi is what the earlier
  // reader-side relief crashed on, so it must be silenced for the whole session,
  // not just at the moment of teardown.
  //
  // restoreAfterNetwork(): flags a re-init; the main loop brings BLE back up (in
  // its own full-frequency context) once no network activity remains and the
  // WiFi radio is off. Most network activities silentRestart() on exit, so BLE
  // comes back via a fresh boot; this path covers the "backed out before WiFi
  // came up" and the Settings > Network cases where there is no reboot.
  static void releaseForNetwork();
  static void restoreAfterNetwork();
  static bool networkReleaseActive();

 private:
  bool released_ = false;
};
