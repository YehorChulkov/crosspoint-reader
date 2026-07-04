#pragma once

#include <cstdint>

#include "activities/Activity.h"

// Bluetooth-remote pairing screen (M-version item 3). Replaces the PoC's
// auto-bond-first-HID-advertiser behavior with explicit, user-initiated
// pairing inside a bounded window, plus a "Forget remote" action.
//
// The BLE stack itself is owned by main.cpp (begin/end/poll); this activity
// only drives the singleton BleHid: it opens a bounded scan window, connects
// the first connectable HID advertiser it sees while that window is open, and
// can forget an existing bond. Outside this activity's scan window nothing is
// ever bonded — main.cpp's per-frame service no longer auto-bonds. Auto-
// *reconnect* to an already-bonded remote is unaffected (it lives in the lib's
// poll()). If BLE isn't resident (safe mode / off) the screen shows that and
// does nothing.
class BleRemoteActivity final : public Activity {
 public:
  explicit BleRemoteActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("BleRemote", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  // Keep the device awake while the (bounded) pairing scan is running.
  bool preventAutoSleep() override { return state == State::SCANNING; }

 private:
  enum class State : uint8_t { UNAVAILABLE, IDLE, SCANNING, SUCCESS, TIMEOUT, FORGET_CONFIRM, FORGOTTEN };

  // Bounded pairing window. Only within this window is a remote ever bonded.
  static constexpr uint32_t SCAN_WINDOW_MS = 30000;
  static constexpr uint32_t CONNECT_RETRY_MS = 2500;

  State state = State::IDLE;
  uint32_t scanStartMs = 0;
  uint32_t lastConnectAttemptMs = 0;

  void refreshInitialState();
  void startPairing();
  void serviceScan();
  void forgetPairedRemote();

  // Name of the currently bonded remote (or a fallback), for display.
  std::string pairedRemoteLabel() const;
};
