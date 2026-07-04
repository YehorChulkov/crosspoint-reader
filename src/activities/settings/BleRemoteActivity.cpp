#include "BleRemoteActivity.h"

#include <BleKeyboardHost.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <cstring>
#include <string>

#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "fontIds.h"

using MB = MappedInputManager::Button;

void BleRemoteActivity::onEnter() {
  Activity::onEnter();
  refreshInitialState();
  requestUpdate();
}

void BleRemoteActivity::onExit() {
  // Close the pairing window on the way out so nothing can be bonded once the
  // user has left this screen (the whole point of "press to pair").
  if (BleHid.isRunning() && BleHid.isScanning()) {
    BleHid.stopScan();
  }
  Activity::onExit();
}

void BleRemoteActivity::refreshInitialState() {
  state = BleHid.isRunning() ? State::IDLE : State::UNAVAILABLE;
}

std::string BleRemoteActivity::pairedRemoteLabel() const {
  if (BleHid.pairedCount() == 0) return "";
  const auto& p = BleHid.paired(0);
  return (p.name[0] != '\0') ? std::string(p.name) : std::string(p.addr);
}

void BleRemoteActivity::startPairing() {
  BleHid.startScan(SCAN_WINDOW_MS);
  scanStartMs = millis();
  lastConnectAttemptMs = 0;
  state = State::SCANNING;
  LOG_INF("BLE", "Pairing window opened (%lu ms)", (unsigned long)SCAN_WINDOW_MS);
  requestUpdate();
}

void BleRemoteActivity::serviceScan() {
  // A connection completed (encrypted + HID subscribed) => paired.
  if (BleHid.isConnected()) {
    BleHid.stopScan();
    state = State::SUCCESS;
    LOG_INF("BLE", "Pairing succeeded: %s", BleHid.connectedName());
    requestUpdate();
    return;
  }

  // Window elapsed with no connection.
  if (millis() - scanStartMs > SCAN_WINDOW_MS) {
    BleHid.stopScan();
    state = State::TIMEOUT;
    LOG_INF("BLE", "Pairing window timed out");
    requestUpdate();
    return;
  }

  // Not connecting right now: try the first connectable HID advertiser we see.
  // Rate-limited so a failing target doesn't get hammered; connect() validates
  // the HID service and fails cleanly on a wrong guess (rescans continue).
  if (!BleHid.isConnecting() && (lastConnectAttemptMs == 0 || millis() - lastConnectAttemptMs > CONNECT_RETRY_MS)) {
    for (uint8_t i = 0; i < BleHid.deviceCount(); ++i) {
      const auto& d = BleHid.device(i);
      if (d.connectable && d.hid) {
        LOG_INF("BLE", "Pairing: connecting HID device '%s' [%s] (rssi=%d)", d.name, d.addr, d.rssi);
        lastConnectAttemptMs = millis();
        BleHid.connect(d.addr);
        // Repaint to swap "searching" for "connecting".
        requestUpdate();
        break;
      }
    }
  }
}

void BleRemoteActivity::forgetPairedRemote() {
  if (BleHid.pairedCount() == 0) return;
  // Copy the address before forget() mutates the bond list.
  char addr[18];
  strncpy(addr, BleHid.paired(0).addr, sizeof(addr) - 1);
  addr[sizeof(addr) - 1] = '\0';
  LOG_INF("BLE", "Forgetting remote: %s", addr);
  BleHid.disconnect();
  BleHid.forget(addr);
  state = State::FORGOTTEN;
  requestUpdate();
}

void BleRemoteActivity::loop() {
  switch (state) {
    case State::UNAVAILABLE:
      if (mappedInput.wasPressed(MB::Back)) finish();
      return;

    case State::IDLE:
      if (mappedInput.wasPressed(MB::Confirm)) {
        startPairing();
        return;
      }
      if (BleHid.pairedCount() > 0 && mappedInput.wasPressed(MB::Up)) {
        state = State::FORGET_CONFIRM;
        requestUpdate();
        return;
      }
      if (mappedInput.wasPressed(MB::Back)) finish();
      return;

    case State::SCANNING:
      if (mappedInput.wasPressed(MB::Back)) {
        BleHid.stopScan();
        refreshInitialState();
        requestUpdate();
        return;
      }
      serviceScan();
      return;

    case State::SUCCESS:
    case State::FORGOTTEN:
      if (mappedInput.wasPressed(MB::Back) || mappedInput.wasPressed(MB::Confirm)) {
        refreshInitialState();
        requestUpdate();
      }
      return;

    case State::TIMEOUT:
      if (mappedInput.wasPressed(MB::Confirm)) {
        startPairing();
        return;
      }
      if (mappedInput.wasPressed(MB::Back)) {
        refreshInitialState();
        requestUpdate();
      }
      return;

    case State::FORGET_CONFIRM:
      if (mappedInput.wasPressed(MB::Confirm)) {
        forgetPairedRemote();
        return;
      }
      if (mappedInput.wasPressed(MB::Back)) {
        refreshInitialState();
        requestUpdate();
      }
      return;
  }
}

void BleRemoteActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const int midY = pageHeight / 2;

  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_BLE_REMOTE));

  MappedInputManager::Labels labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");

  switch (state) {
    case State::UNAVAILABLE:
      renderer.drawCenteredText(UI_10_FONT_ID, midY - 15, tr(STR_BLE_REMOTE_UNAVAILABLE), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, midY + 15, tr(STR_BLE_REMOTE_SAFE_MODE), true);
      labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
      break;

    case State::IDLE: {
      if (BleHid.pairedCount() > 0) {
        renderer.drawCenteredText(UI_10_FONT_ID, midY - 25, tr(STR_BLE_PAIRED_AS), true);
        renderer.drawCenteredText(UI_10_FONT_ID, midY, pairedRemoteLabel().c_str(), true, EpdFontFamily::BOLD);
        labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_BLE_PAIR_NEW), tr(STR_BLE_FORGET), "");
      } else {
        renderer.drawCenteredText(UI_10_FONT_ID, midY, tr(STR_BLE_NO_REMOTE_PAIRED), true, EpdFontFamily::BOLD);
        labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_BLE_PAIR), "", "");
      }
      break;
    }

    case State::SCANNING:
      renderer.drawCenteredText(UI_10_FONT_ID, midY - 15,
                                BleHid.isConnecting() ? tr(STR_BLE_CONNECTING) : tr(STR_BLE_SEARCHING), true,
                                EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, midY + 15, tr(STR_BLE_SEARCHING_HINT), true);
      labels = mappedInput.mapLabels(tr(STR_CANCEL), "", "", "");
      break;

    case State::SUCCESS:
      renderer.drawCenteredText(UI_10_FONT_ID, midY - 15, tr(STR_BLE_PAIR_SUCCESS), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, midY + 15, pairedRemoteLabel().c_str(), true);
      labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
      break;

    case State::TIMEOUT:
      renderer.drawCenteredText(UI_10_FONT_ID, midY - 15, tr(STR_BLE_PAIR_TIMEOUT), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, midY + 15, tr(STR_BLE_PAIR_TIMEOUT_HINT), true);
      labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_BLE_PAIR), "", "");
      break;

    case State::FORGET_CONFIRM:
      renderer.drawCenteredText(UI_10_FONT_ID, midY - 15, tr(STR_BLE_FORGET_CONFIRM), true, EpdFontFamily::BOLD);
      renderer.drawCenteredText(UI_10_FONT_ID, midY + 15, pairedRemoteLabel().c_str(), true);
      labels = mappedInput.mapLabels(tr(STR_CANCEL), tr(STR_BLE_FORGET), "", "");
      break;

    case State::FORGOTTEN:
      renderer.drawCenteredText(UI_10_FONT_ID, midY, tr(STR_BLE_FORGOTTEN), true, EpdFontFamily::BOLD);
      labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
      break;
  }

  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
