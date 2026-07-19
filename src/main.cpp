#include <Arduino.h>
#include <BleKeyboardHost.h>
#include <Epub.h>
#include <FontCacheManager.h>
#include <FontDecompressor.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <Logging.h>
#include <SPI.h>
#include <WiFi.h>
#include <builtinFonts/all.h>

#include <cstring>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "KOReaderCredentialStore.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "activities/Activity.h"
#include "activities/ActivityManager.h"
#include "activities/settings/SdFirmwareUpdateActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "images/LoadingIcon.h"
#include "util/BleRadioRelief.h"
#include "util/ButtonNavigator.h"
#include "util/ScreenshotUtil.h"

// M-version item 1 (SCAFFOLD): BLE-alive light sleep. Off by default; the
// [env:lightsleep] build sets it to 1. When on, the loop lets the ESP-IDF power
// manager run automatic light sleep (BLE radio stays alive, a remote keypress
// wakes the CPU) instead of pinning full CPU frequency. REQUIRES a from-source
// framework with CONFIG_PM_ENABLE + tickless idle — see README-R500-POC.md.
#ifndef FREEINK_BLE_LIGHT_SLEEP
#define FREEINK_BLE_LIGHT_SLEEP 0
#endif
#if FREEINK_BLE_LIGHT_SLEEP
#include <esp_pm.h>
#endif

GfxRenderer renderer(display);
MappedInputManager mappedInputManager(gpio, renderer);
ActivityManager activityManager(renderer, mappedInputManager);
FontDecompressor fontDecompressor;
SdCardFontSystem sdFontSystem;
FontCacheManager fontCacheManager(renderer.getFontMap(), renderer.getSdCardFonts());
static unsigned long allowSleepAt = 0;

// Fonts
EpdFont notoserif14RegularFont(&notoserif_14_regular);
EpdFont notoserif14BoldFont(&notoserif_14_bold);
EpdFont notoserif14ItalicFont(&notoserif_14_italic);
EpdFont notoserif14BoldItalicFont(&notoserif_14_bolditalic);
EpdFontFamily notoserif14FontFamily(&notoserif14RegularFont, &notoserif14BoldFont, &notoserif14ItalicFont,
                                    &notoserif14BoldItalicFont);
#ifndef OMIT_FONTS
EpdFont notoserif12RegularFont(&notoserif_12_regular);
EpdFont notoserif12BoldFont(&notoserif_12_bold);
EpdFont notoserif12ItalicFont(&notoserif_12_italic);
EpdFont notoserif12BoldItalicFont(&notoserif_12_bolditalic);
EpdFontFamily notoserif12FontFamily(&notoserif12RegularFont, &notoserif12BoldFont, &notoserif12ItalicFont,
                                    &notoserif12BoldItalicFont);
EpdFont notoserif16RegularFont(&notoserif_16_regular);
EpdFont notoserif16BoldFont(&notoserif_16_bold);
EpdFont notoserif16ItalicFont(&notoserif_16_italic);
EpdFont notoserif16BoldItalicFont(&notoserif_16_bolditalic);
EpdFontFamily notoserif16FontFamily(&notoserif16RegularFont, &notoserif16BoldFont, &notoserif16ItalicFont,
                                    &notoserif16BoldItalicFont);
EpdFont notoserif18RegularFont(&notoserif_18_regular);
EpdFont notoserif18BoldFont(&notoserif_18_bold);
EpdFont notoserif18ItalicFont(&notoserif_18_italic);
EpdFont notoserif18BoldItalicFont(&notoserif_18_bolditalic);
EpdFontFamily notoserif18FontFamily(&notoserif18RegularFont, &notoserif18BoldFont, &notoserif18ItalicFont,
                                    &notoserif18BoldItalicFont);

EpdFont notosans12RegularFont(&notosans_12_regular);
EpdFont notosans12BoldFont(&notosans_12_bold);
EpdFont notosans12ItalicFont(&notosans_12_italic);
EpdFont notosans12BoldItalicFont(&notosans_12_bolditalic);
EpdFontFamily notosans12FontFamily(&notosans12RegularFont, &notosans12BoldFont, &notosans12ItalicFont,
                                   &notosans12BoldItalicFont);
EpdFont notosans14RegularFont(&notosans_14_regular);
EpdFont notosans14BoldFont(&notosans_14_bold);
EpdFont notosans14ItalicFont(&notosans_14_italic);
EpdFont notosans14BoldItalicFont(&notosans_14_bolditalic);
EpdFontFamily notosans14FontFamily(&notosans14RegularFont, &notosans14BoldFont, &notosans14ItalicFont,
                                   &notosans14BoldItalicFont);
EpdFont notosans16RegularFont(&notosans_16_regular);
EpdFont notosans16BoldFont(&notosans_16_bold);
EpdFont notosans16ItalicFont(&notosans_16_italic);
EpdFont notosans16BoldItalicFont(&notosans_16_bolditalic);
EpdFontFamily notosans16FontFamily(&notosans16RegularFont, &notosans16BoldFont, &notosans16ItalicFont,
                                   &notosans16BoldItalicFont);
EpdFont notosans18RegularFont(&notosans_18_regular);
EpdFont notosans18BoldFont(&notosans_18_bold);
EpdFont notosans18ItalicFont(&notosans_18_italic);
EpdFont notosans18BoldItalicFont(&notosans_18_bolditalic);
EpdFontFamily notosans18FontFamily(&notosans18RegularFont, &notosans18BoldFont, &notosans18ItalicFont,
                                   &notosans18BoldItalicFont);

#endif  // OMIT_FONTS

EpdFont smallFont(&notosans_8_regular);
EpdFontFamily smallFontFamily(&smallFont);

EpdFont ui10RegularFont(&ubuntu_10_regular);
EpdFont ui10BoldFont(&ubuntu_10_bold);
EpdFontFamily ui10FontFamily(&ui10RegularFont, &ui10BoldFont);

EpdFont ui12RegularFont(&ubuntu_12_regular);
EpdFont ui12BoldFont(&ubuntu_12_bold);
EpdFontFamily ui12FontFamily(&ui12RegularFont, &ui12BoldFont);

// measurement of power button press duration calibration value
unsigned long t1 = 0;
unsigned long t2 = 0;

// Definitions for SilentRestart.h. RTC_NOINIT survives ESP.restart() but not power loss.
RTC_NOINIT_ATTR uint32_t silentRebootMagic;
RTC_NOINIT_ATTR uint32_t silentRebootTarget;
constexpr uint32_t SILENT_REBOOT_MAGIC = 0xC1EAB007;

// BLE HID host crash-loop guard. NimBLE init runs shortly after boot; if it
// panics, the panic-triggered reset preserves this RTC_NOINIT counter (a
// plugged-in / battery-backed crash loop is a reset, not a full power-off), so
// after a couple of failed attempts we skip BLE entirely and the device boots
// normally — the feature auto-disables instead of bricking the device. A clean
// full power-off (battery dead + unplugged) clears RTC and re-arms BLE.
RTC_NOINIT_ATTR uint32_t bleGuardMagic;
RTC_NOINIT_ATTR uint32_t bleBootAttempts;
constexpr uint32_t BLE_GUARD_MAGIC = 0xB1E5A7E0;
constexpr uint32_t BLE_MAX_BOOT_ATTEMPTS = 2;
static bool g_bleAllowed = false;  // decided in setup(), consumed in loop()

// A deliberate shutdown/restart proves this boot did NOT crash: reset the BLE
// crash counter so ordinary short sessions can't be mis-counted as failed BLE
// boots. Without this, any boot shorter than the 130 s healthy-clear window
// that ends in a power-button sleep, a 1-2 min auto-sleep, or a WiFi-activity
// silentRestart() leaves the pre-begin() attempt bump standing — two such
// clean boots in a row and BLE silently safe-modes with zero crashes.
// (ESP.restart() ALWAYS preserves RTC_NOINIT, and deep sleep preserves it when
// USB-powered; only a battery deep sleep cuts power via the GPIO13 latch.)
// Panic paths never execute this, so genuine crash-loops still hit the limit.
static void bleGuardNoteCleanShutdown() { bleBootAttempts = 0; }
constexpr uint32_t SILENT_REBOOT_TARGET_HOME = 0;
constexpr uint32_t SILENT_REBOOT_TARGET_READER = 1;

// How the device is coming back to life, resolved once at boot. Both resume
// flows suppress the splash and leave the panel holding its pre-boot frame; a
// plain boot shows the splash. See setup() for the resolution.
enum class BootResume : uint8_t {
  Splash,       // cold boot, flash, panic, or plain reboot
  Silent,       // heap-defrag ESP.restart() (RTC flag; lost on power loss)
  QuickResume,  // wake from a quick-resume deep sleep (SD flag; survives power loss)
};

// Latched true once enterDeepSleep() commits to sleeping, before it tears down
// the current activity. WiFi activities call silentRestart() in onExit() to
// clear heap fragmentation on the way out, but deep sleep is a full chip reset
// on wake and already clears the heap, so rebooting here would just power the
// device back up against the user's sleep gesture. Never cleared:
// startDeepSleep() does not return, so a set latch only ends at the wakeup reset.
static bool deepSleepInProgress = false;

void silentRestart() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  silentRebootTarget = SILENT_REBOOT_TARGET_HOME;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=home)");
  // E-ink retains the previous frame until Home's first paint lands (~2-3s).
  // Without an overlay, users don't see the reboot and fire input through to
  // Home. Select on the default selectorIndex=0 then opens the most-recent
  // book, looking like a trampoline back to the reader they just exited.
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  delay(50);
  bleGuardNoteCleanShutdown();  // deliberate reboot, not a crash — don't count it
  ESP.restart();
}

void silentRestartToReader() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  silentRebootTarget = SILENT_REBOOT_TARGET_READER;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=reader)");
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  delay(50);
  bleGuardNoteCleanShutdown();  // deliberate reboot, not a crash — don't count it
  ESP.restart();
}

// Verify power button press duration on wake-up from deep sleep
// Pre-condition: isWakeupByPowerButton() == true
void verifyPowerButtonDuration() {
  if (SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::SLEEP) {
    // Fast path for short press
    // Needed because inputManager.isPressed() may take up to ~500ms to return the correct state
    return;
  }

  // Give the user up to 1000ms to start holding the power button, and must hold for SETTINGS.getPowerButtonDuration()
  const auto start = millis();
  bool abort = false;
  // Subtract the current time, because inputManager only starts counting the HeldTime from the first update()
  // This way, we remove the time we already took to reach here from the duration,
  // assuming the button was held until now from millis()==0 (i.e. device start time).
  const uint16_t calibration = start;
  const uint16_t calibratedPressDuration =
      (calibration < SETTINGS.getPowerButtonDuration()) ? SETTINGS.getPowerButtonDuration() - calibration : 1;

  gpio.update();
  // Needed because inputManager.isPressed() may take up to ~500ms to return the correct state
  while (!gpio.isPressed(HalGPIO::BTN_POWER) && millis() - start < 1000) {
    delay(10);  // only wait 10ms each iteration to not delay too much in case of short configured duration.
    gpio.update();
  }

  t2 = millis();
  if (gpio.isPressed(HalGPIO::BTN_POWER)) {
    do {
      delay(10);
      gpio.update();
    } while (gpio.isPressed(HalGPIO::BTN_POWER) && gpio.getPowerButtonHeldTime() < calibratedPressDuration);
    abort = gpio.getPowerButtonHeldTime() < calibratedPressDuration;
  } else {
    abort = true;
  }

  if (abort) {
    // Button released too early. Returning to sleep.
    // IMPORTANT: Re-arm the wakeup trigger before sleeping again
    powerManager.startDeepSleep(gpio);
  }
}
void waitForPowerRelease() {
  gpio.update();
  while (gpio.isPressed(HalGPIO::BTN_POWER)) {
    delay(50);
    gpio.update();
  }
}

constexpr char SLEEP_FRAME_FILE[] = "/.crosspoint/sleep_frame.bin";

static void saveSleepFrameBuffer() {
  HalFile file;
  if (!Storage.openFileForWrite("SLP", SLEEP_FRAME_FILE, file)) return;
  file.write(renderer.getFrameBuffer(), renderer.getBufferSize());
  file.close();
}

static bool loadSleepFrameBuffer() {
  HalFile file;
  if (!Storage.openFileForRead("SLP", SLEEP_FRAME_FILE, file)) return false;
  const size_t bufferSize = display.getBufferSize();
  const size_t bytesRead = file.read(display.getFrameBuffer(), bufferSize);
  file.close();
  if (bytesRead != bufferSize) {
    Storage.remove(SLEEP_FRAME_FILE);
    return false;
  }
  Storage.remove(SLEEP_FRAME_FILE);
  return true;
}

// Enter deep sleep mode
void enterDeepSleep(bool fromTimeout = false) {
  HalPowerManager::Lock powerLock;  // Ensure we are at normal CPU frequency for sleep preparation
  APP_STATE.lastSleepFromReader = activityManager.isReaderActivity();

  const bool isQuickResumeSleep =
      SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::QUICK_RESUME ||
      (fromTimeout &&
       SETTINGS.quickResumeSleepScreen == CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT);
  APP_STATE.showBootScreen = !isQuickResumeSleep;

  APP_STATE.saveToFile();

  // Commit to sleeping before goToSleep() runs the outgoing activity's onExit():
  // a WiFi activity would otherwise silentRestart() here and reboot instead.
  deepSleepInProgress = true;
  activityManager.goToSleep(fromTimeout);

  if (isQuickResumeSleep) {
    saveSleepFrameBuffer();
  }

  // Tear down WiFi so the modem power domain isn't held alive across deep sleep.
  // Wake from deep sleep is effectively a chip reset, so no state needs to survive.
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }

  halTiltSensor.deepSleep();
  display.deepSleep();
  LOG_DBG("MAIN", "Entering deep sleep");

  // Last thing before sleeping (all the crash-capable teardown above is done):
  // a user-initiated / timeout sleep is a healthy end of boot, so the BLE
  // crash-guard must not carry this boot's attempt into the next wake (RTC
  // survives deep sleep on USB power; on battery the latch clears it anyway).
  bleGuardNoteCleanShutdown();

  powerManager.startDeepSleep(gpio);
}

void setupDisplayAndFonts(bool seamless = false) {
  display.begin(seamless);
  renderer.begin();
  activityManager.begin();
  LOG_DBG("MAIN", "Display initialized");

  // Initialize font decompressor for compressed reader fonts
  if (!fontDecompressor.init()) {
    LOG_ERR("MAIN", "Font decompressor init failed");
  }
  fontCacheManager.setFontDecompressor(&fontDecompressor);
  renderer.setFontCacheManager(&fontCacheManager);
  renderer.insertFont(NOTOSERIF_14_FONT_ID, notoserif14FontFamily);
#ifndef OMIT_FONTS
  renderer.insertFont(NOTOSERIF_12_FONT_ID, notoserif12FontFamily);
  renderer.insertFont(NOTOSERIF_16_FONT_ID, notoserif16FontFamily);
  renderer.insertFont(NOTOSERIF_18_FONT_ID, notoserif18FontFamily);

  renderer.insertFont(NOTOSANS_12_FONT_ID, notosans12FontFamily);
  renderer.insertFont(NOTOSANS_14_FONT_ID, notosans14FontFamily);
  renderer.insertFont(NOTOSANS_16_FONT_ID, notosans16FontFamily);
  renderer.insertFont(NOTOSANS_18_FONT_ID, notosans18FontFamily);
#endif  // OMIT_FONTS
  renderer.insertFont(UI_10_FONT_ID, ui10FontFamily);
  renderer.insertFont(UI_12_FONT_ID, ui12FontFamily);
  renderer.insertFont(SMALL_FONT_ID, smallFontFamily);

  // Discover and load SD card fonts
  sdFontSystem.begin(renderer);

  LOG_DBG("MAIN", "Fonts setup");
}

void setup() {
  t1 = millis();

#ifdef ENABLE_SERIAL_LOG
  // Earliest possible Serial setup. The 250 ms stall before begin() lets the
  // USB Serial/JTAG peripheral finish power-on and lets the host complete USB
  // enumeration before we touch the CDC state — otherwise cold boot races
  // and the host has to be physically replugged for logs to flow. Warm reboot
  // worked without the delay because USB was already enumerated.
  delay(250);
  Serial.begin(115200);
  logSerial.setTxTimeoutMs(1);  // This is a load-bearing 1. Do not modify.
#endif

  HalSystem::begin();

  // Read-and-clear so a panic later in setup() doesn't loop into silent reboot.
  // Bound the target range too — RTC_NOINIT memory is uninitialized on cold boot.
  const bool isSilentReboot = (silentRebootMagic == SILENT_REBOOT_MAGIC);
  const uint32_t snapshotTarget =
      (isSilentReboot && silentRebootTarget <= SILENT_REBOOT_TARGET_READER) ? silentRebootTarget : 0;
  silentRebootMagic = 0;
  silentRebootTarget = 0;

  gpio.begin();
  powerManager.begin();
  halTiltSensor.begin();
  halClock.begin();

  LOG_INF("MAIN", "Hardware detect: %s", gpio.deviceIsX3() ? "X3" : "X4");

  // SD Card Initialization
  // We need 6 open files concurrently when parsing a new chapter
  if (!Storage.begin()) {
    LOG_ERR("MAIN", "SD card initialization failed");
    setupDisplayAndFonts(isSilentReboot);
    activityManager.goToFullScreenMessage("SD card error", EpdFontFamily::BOLD);
    return;
  }

  HalSystem::checkPanic();

  SETTINGS.loadFromFile();
  APP_STATE.loadFromFile();
  RECENT_BOOKS.loadFromFile();
  I18N.setLanguage(static_cast<Language>(SETTINGS.language));
  KOREADER_STORE.loadFromFile();
  OPDS_STORE.loadFromFile();
  UITheme::getInstance().reload();
  ButtonNavigator::setMappedInputManager(mappedInputManager);

  // --- R500 BLE presenter / BLE HID host (hardened PoC) ---------------------
  // The first hardware test crash-looped in NimBLE init at boot and bricked the
  // device (BLE init ran here in setup, BEFORE the display/UI was even up). Two
  // changes prevent that recurring:
  //   1) begin() is DEFERRED to loop() — it never runs before the first UI draw,
  //      so a BLE fault can't take down the boot before the user sees a screen.
  //   2) an RTC crash-loop guard: on a cold boot the RTC magic is garbage, so
  //      seed it; if a prior boot bumped bleBootAttempts past the limit without
  //      clearing it (BLE init panicked before running stably), skip BLE this
  //      boot so the device comes up normally. begin() is invoked in loop().
  if (bleGuardMagic != BLE_GUARD_MAGIC) {
    bleGuardMagic = BLE_GUARD_MAGIC;
    bleBootAttempts = 0;
  }
  g_bleAllowed = (bleBootAttempts < BLE_MAX_BOOT_ATTEMPTS);
  if (!g_bleAllowed) {
    LOG_ERR("BLE", "Safe mode: skipping BLE init after %lu failed boot attempt(s)",
            (unsigned long)bleBootAttempts);
  }

  const auto wakeupReason = gpio.getWakeupReason();
  switch (wakeupReason) {
    case HalGPIO::WakeupReason::PowerButton:
      LOG_DBG("MAIN", "Verifying power button press duration");
      gpio.verifyPowerButtonWakeup(SETTINGS.getPowerButtonDuration(),
                                   SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::SLEEP);
      break;
    case HalGPIO::WakeupReason::AfterUSBPower:
      // If USB power caused a cold boot, go back to sleep
      LOG_DBG("MAIN", "Wakeup reason: After USB Power");
      powerManager.startDeepSleep(gpio);
      break;
    case HalGPIO::WakeupReason::AfterFlash:
      // After flashing, just proceed to boot
    case HalGPIO::WakeupReason::Other:
    default:
      break;
  }

  // Recovery firmware mode: hold left side button (BTN_UP) together with the power button at
  // boot to skip directly to the SD-card firmware update screen. Useful on devices where USB
  // flashing has been locked down (e.g. recent X3 firmware).
  bool recoveryFirmwareMode = false;
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton) {
    // Refresh the cached button state a few times — isPressed() needs ~half a second to settle
    // after boot per the HalGPIO contract. Use a millis-based deadline so we always wait the full
    // settle window even if the loop body takes longer than expected on slow boots.
    const unsigned long settleStart = millis();
    while (millis() - settleStart < 500) {
      gpio.update();
      delay(10);
    }
    if (gpio.isPressed(HalGPIO::BTN_UP)) {
      recoveryFirmwareMode = true;
      LOG_INF("MAIN", "Recovery firmware mode (UP + POWER held at boot)");
    }
  }

  // First serial output only here to avoid timing inconsistencies for power button press duration verification
  LOG_DBG("MAIN", "Starting CrossPoint version " CROSSPOINT_VERSION);

  // Resolve the single boot-presentation decision. Skipping the splash also
  // skips the panel-clearing pass and the X3 initial-full-sync arming (see
  // HalDisplay::begin), so the first paint is FAST_REFRESH (~500ms) over the
  // retained frame and input dispatches against a visible UI.
  const BootResume resume = isSilentReboot              ? BootResume::Silent
                            : !APP_STATE.showBootScreen ? BootResume::QuickResume
                                                        : BootResume::Splash;

  setupDisplayAndFonts(resume != BootResume::Splash);

  switch (resume) {
    case BootResume::Silent:
      // Splash skipped: the routing block below picks the target activity; the
      // panel keeps showing the pre-reboot popup until that first paint lands.
      break;
    case BootResume::QuickResume:
      // One-shot flag: re-arm the splash for the next non-quick-resume boot. Save
      // before any painting so a hang in the blocking paint path can't strand
      // us in a quick-resume-with-no-frame loop on the next boot.
      APP_STATE.showBootScreen = true;
      APP_STATE.saveToFile();
      if (loadSleepFrameBuffer()) {
        // Frame restored: swap the sleep moon for the loading icon.
        const auto pageHeight = renderer.getScreenHeight();
        renderer.drawImage(LoadingIcon, 0, pageHeight - LOADINGICON_HEIGHT, LOADINGICON_WIDTH, LOADINGICON_HEIGHT);
        renderer.displayBuffer(HalDisplay::HALF_REFRESH);
      } else {
        activityManager.goToBoot();  // frame file missing, fall back to the splash
      }
      break;
    case BootResume::Splash:
      activityManager.goToBoot();
      break;
  }

  if (recoveryFirmwareMode) {
    // Skip normal home/reader routing: jump straight into the SD firmware picker.
    activityManager.replaceActivity(
        std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInputManager, /*recoveryMode=*/true));
  } else if (HalSystem::isRebootFromPanic()) {
    // If we rebooted from a panic, go to crash report screen to show the panic info
    activityManager.goToCrashReport();
  } else if (resume == BootResume::Silent && snapshotTarget == SILENT_REBOOT_TARGET_READER &&
             !APP_STATE.openEpubPath.empty()) {
    activityManager.goToReader(APP_STATE.openEpubPath);
  } else if (resume == BootResume::Silent) {
    // target == home (or reader with no open book): land on home — don't fall
    // through to the sleep-wake "resume reader" logic, which fires on stale
    // openEpubPath + lastSleepFromReader from a prior session.
    activityManager.goHome();
  } else if (APP_STATE.openEpubPath.empty() || !APP_STATE.lastSleepFromReader ||
             mappedInputManager.isPressed(MappedInputManager::Button::Back) || APP_STATE.readerActivityLoadCount > 0) {
    // Boot to home screen if no book is open, last sleep was not from reader, back button is held, or reader activity
    // crashed (indicated by readerActivityLoadCount > 0)
    activityManager.goHome();
  } else {
    // Clear app state to avoid getting into a boot loop if the epub doesn't load
    const auto path = APP_STATE.openEpubPath;
    APP_STATE.openEpubPath = "";
    APP_STATE.readerActivityLoadCount++;
    APP_STATE.saveToFile();
    activityManager.goToReader(path);
  }

  if (resume == BootResume::Silent) {
    // Block until the first paint physically completes. refreshDisplay()
    // waits on the panel BUSY pin so when this returns the user can see the
    // new activity. Without the wait, an edge captured by gpio.update()
    // during boot dispatches against an invisible Home and the default
    // selectorIndex=0 opens the most-recent book.
    activityManager.requestUpdateAndWait();
    // Absorb any button held at this point into currentState as a non-edge:
    // two gpio.update() calls separated by > InputManager's 5ms debounce
    // transition the held bit through lastDebounceTime into currentState
    // without setting pressedEvents, so the first loop()'s own gpio.update()
    // sees state == currentState and emits nothing.
    gpio.update();
    delay(10);
    gpio.update();
  }

  // Ensure we're not still holding the power button before leaving setup
  waitForPowerRelease();
  allowSleepAt = millis() + 2000;
}

namespace {

#if FREEINK_BLE_LIGHT_SLEEP
// M-item 1 SCAFFOLD. Enable automatic light sleep with the BLE radio kept alive
// so an incoming HID report wakes the CPU, instead of pinning full frequency.
// The BLE controller holds a PM lock across radio events (keeping the APB clock
// pinned only when needed), so this both saves power AND avoids the connect-time
// controller wedge the PoC worked around by staying at full freq.
//
// Against the STOCK precompiled Arduino-ESP32 framework CONFIG_PM_ENABLE is off,
// so esp_pm_configure() returns ESP_ERR_NOT_SUPPORTED (logged) and the device
// simply stays awake as before — i.e. this is inert, not harmful, until the
// framework is rebuilt from source. See README-R500-POC.md "M-item 1" and
// sdkconfig.lightsleep.defaults for the required options.
void bleConfigureLightSleep() {
  esp_pm_config_t pm = {};
  pm.max_freq_mhz = getCpuFrequencyMhz();
  pm.min_freq_mhz = HalPowerManager::LOW_POWER_FREQ;
  pm.light_sleep_enable = true;
  const esp_err_t err = esp_pm_configure(&pm);
  if (err == ESP_OK) {
    LOG_INF("BLE", "Light-sleep PM enabled (%d-%d MHz DFS + auto light sleep)", pm.min_freq_mhz, pm.max_freq_mhz);
  } else {
    LOG_ERR("BLE", "esp_pm_configure failed (%d): framework lacks CONFIG_PM_ENABLE — staying awake", (int)err);
  }
}
#endif  // FREEINK_BLE_LIGHT_SLEEP

// PoC BLE remote service: pump the HID host, auto-bond the first HID peripheral
// when nothing is saved, and translate incoming keys into one-frame virtual
// button edges (page turns + minimal nav). Returns true when a remote key was
// received this frame so the caller can treat it as user activity. Every
// received usage is logged so the R500's exact key codes can be confirmed on
// real hardware.
bool serviceBleRemote() {
  BleHid.poll();  // auto-reconnect to a bonded remote + stale-key release

  // NOTE: no auto-bond here. Pairing is explicit only — the Settings > Bluetooth
  // Remote screen (BleRemoteActivity) opens a bounded scan window and is the sole
  // place a new remote is bonded. Outside that window nothing is ever bonded;
  // BleHid.poll() above still auto-RECONNECTS to an already-bonded remote.

  // Drain translated keys → virtual page-turn / nav edges. Inject BOTH a press
  // and a release for the same frame so detectPageTurn() fires under either
  // longPressButtonBehavior (press-edge vs release-edge) setting. next = PageDown
  // OR Right; prev = PageUp OR Left — covers the R500 whichever it emits.
  bool gotKey = false;
  freeink::KeyEvent ev;
  while (BleHid.popKey(ev)) {
    gotKey = true;
    LOG_INF("BLE", "key: usage=0x%02X mods=0x%02X ch=%d special=%d", ev.keycode, ev.mods, (int)ev.ch,
            (int)ev.special);
    switch (ev.special) {
      case freeink::SpecialKey::PageDown:
      case freeink::SpecialKey::Right:
        mappedInputManager.injectVirtualPress(MappedInputManager::Button::PageForward);
        mappedInputManager.injectVirtualRelease(MappedInputManager::Button::PageForward);
        break;
      case freeink::SpecialKey::PageUp:
      case freeink::SpecialKey::Left:
        mappedInputManager.injectVirtualPress(MappedInputManager::Button::PageBack);
        mappedInputManager.injectVirtualRelease(MappedInputManager::Button::PageBack);
        break;
      case freeink::SpecialKey::Enter:
        mappedInputManager.injectVirtualPress(MappedInputManager::Button::Confirm);
        mappedInputManager.injectVirtualRelease(MappedInputManager::Button::Confirm);
        break;
      case freeink::SpecialKey::Escape:
        mappedInputManager.injectVirtualPress(MappedInputManager::Button::Back);
        mappedInputManager.injectVirtualRelease(MappedInputManager::Button::Back);
        break;
      default:
        break;
    }
  }
  return gotKey;
}

}  // namespace

void loop() {
  static unsigned long maxLoopDuration = 0;
  const unsigned long loopStartTime = millis();
  static unsigned long lastMemPrint = 0;

  gpio.update();
  halTiltSensor.update(SETTINGS.tiltPageTurn, SETTINGS.orientation, activityManager.isReaderActivity());

  // --- R500 BLE presenter: deferred, guarded init + per-frame service --------
  // begin() is deferred here (never in setup) so it runs only after the first UI
  // is up — a BLE init fault can't brick the boot. The RTC crash-guard is bumped
  // BEFORE the risky begin() and cleared only after BLE has run for a few seconds
  // without crashing, so a panic in init self-heals within a couple of boots.
  static bool bleInitDone = false;
  static bool bleReady = false;
  static bool bleGuardCleared = false;
  static uint32_t firstLoopMs = 0;
  static uint32_t bleReadyAtMs = 0;
  if (firstLoopMs == 0) firstLoopMs = millis();

  if (g_bleAllowed && !bleInitDone && millis() - firstLoopMs > 1500) {
    bleInitDone = true;
    powerManager.setPowerSaving(false);  // controller init needs full CPU/APB frequency
    bleBootAttempts++;  // persist the attempt BEFORE the risky call (RTC survives a panic-reset)
    bleReady = BleHid.begin("CrossPoint");
    bleReadyAtMs = millis();
    if (bleReady) {
      LOG_INF("BLE", "HID host started; %d bonded device(s)", BleHid.pairedCount());
#if FREEINK_BLE_LIGHT_SLEEP
      bleConfigureLightSleep();
#endif
    } else {
      LOG_ERR("BLE", "HID host failed to start (init returned false)");
    }
  }

  // --- WiFi / BLE single-radio arbitration ----------------------------------
  // A network activity (WiFi join, hotspot, OTA, font/clock/KOReader sync, OPDS
  // browse) freed the BLE stack on entry (ActivityManager -> releaseForNetwork)
  // so WiFi could own the single C3 radio. Once no network activity remains, make
  // sure the WiFi radio is fully off before the re-init path below brings BLE
  // back — begin() must not run over a live WiFi radio. Most network activities
  // silentRestart() on exit (BLE then re-inits on a fresh boot), so this only
  // runs for the "backed out before WiFi came up" and Settings > Network cases.
  if (BleRadioRelief::networkReleaseActive() && !activityManager.isNetworkActivity()) {
    WiFi.mode(WIFI_OFF);
    BleRadioRelief::restoreAfterNetwork();  // flags reinitPending, consumed just below
  }

  // Bring BLE back after a reader chapter build released it for heap relief (see
  // BleRadioRelief). Runs here — main-loop context, full CPU freq — because the
  // controller can't tolerate begin() during a frequency change. NOT counted as
  // a boot attempt (bleBootAttempts): this is a post-boot re-init of an already-
  // proven-good stack, so a chapter load can't erode the crash-guard budget; a
  // genuine init crash-loop is still caught by the boot-time begin() below.
  if (bleInitDone && BleRadioRelief::reinitPending() && !BleHid.isRunning()) {
    BleRadioRelief::clearReinitPending();
    powerManager.setPowerSaving(false);
    bleReady = BleHid.begin("CrossPoint");
    LOG_INF("BLE", bleReady ? "BLE stack restored after heap/radio relief"
                            : "BLE restore FAILED after heap/radio relief");
#if FREEINK_BLE_LIGHT_SLEEP
    if (bleReady) bleConfigureLightSleep();
#endif
  }

  bool bleKeyThisFrame = false;
  // Suspend the whole BLE remote service while a network activity owns the radio:
  // the stack is torn down (networkReleaseActive) so poll() must not run — its
  // auto-reconnect would re-arm the connect task underneath WiFi and re-trigger
  // the crash. Resumes automatically once BLE is restored above.
  if (bleReady && !BleRadioRelief::networkReleaseActive()) {
    // Clear last frame's virtual edges, pump the host, and inject this frame's
    // remote key(s) — before the sleep/activity checks so a turn counts as activity.
    mappedInputManager.clearVirtualInput();
    bleKeyThisFrame = serviceBleRemote();
    // Crash-loop safety: only declare the boot healthy (and reset the crash-guard)
    // once BLE has actually PROVEN itself — a real remote key press, or a long
    // uninterrupted run past the observed connect-crash window (~113 s). Clearing
    // too early (the old 5 s) let a connection-time crash reboot with a fresh
    // counter and loop forever; now two crashing boots -> BLE-disabled safe mode.
    if (!bleGuardCleared && (bleKeyThisFrame || millis() - bleReadyAtMs > 130000)) {
      bleGuardCleared = true;
      bleBootAttempts = 0;
      LOG_INF("BLE", "Session healthy — crash-guard cleared");
    }
  }

  renderer.setFadingFix(SETTINGS.fadingFix);

  if (Serial && millis() - lastMemPrint >= 10000) {
    LOG_INF("MEM", "Free: %d bytes, Total: %d bytes, Min Free: %d bytes, MaxAlloc: %d bytes", ESP.getFreeHeap(),
            ESP.getHeapSize(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());
    lastMemPrint = millis();
  }

  // Handle incoming serial commands,
  // nb: we use logSerial from logging to avoid deprecation warnings
  if (logSerial.available() > 0) {
    String line = logSerial.readStringUntil('\n');
    if (line.startsWith("CMD:")) {
      String cmd = line.substring(4);
      cmd.trim();
      if (cmd == "SCREENSHOT") {
        const uint32_t bufferSize = display.getBufferSize();
        logSerial.printf("SCREENSHOT_START:%d\n", bufferSize);
        uint8_t* buf = display.getFrameBuffer();
        logSerial.write(buf, bufferSize);
        logSerial.printf("SCREENSHOT_END\n");
      }
    }
  }

  // Check for any user activity (button press or release) or active background work
  static unsigned long lastActivityTime = millis();
  if (gpio.wasAnyPressed() || gpio.wasAnyReleased() || halTiltSensor.hadActivity() ||
      activityManager.preventAutoSleep() || bleKeyThisFrame) {
    lastActivityTime = millis();         // Reset inactivity timer
    powerManager.setPowerSaving(false);  // Restore normal CPU frequency on user activity
  }

  static bool screenshotButtonsReleased = true;
  static bool screenshotComboActive = false;
  if (gpio.isPressed(HalGPIO::BTN_POWER) && gpio.isPressed(HalGPIO::BTN_DOWN)) {
    screenshotComboActive = true;
    if (screenshotButtonsReleased) {
      screenshotButtonsReleased = false;
      {
        RenderLock lock;
        ScreenshotUtil::takeScreenshot(renderer);
      }
    }
    return;
  }
  if (screenshotComboActive) {
    if (gpio.isPressed(HalGPIO::BTN_POWER)) return;
    if (gpio.wasReleased(HalGPIO::BTN_POWER)) {
      screenshotButtonsReleased = true;
      screenshotComboActive = false;
      return;
    }
    screenshotButtonsReleased = true;
    screenshotComboActive = false;
  }

  const unsigned long sleepTimeoutMs = SETTINGS.getSleepTimeoutMs();
  // --- Sleep policy while a BLE remote is connected -------------------------
  // TARGET (Yehor's real feature, M-version): on timeout enter LIGHT sleep with
  // the BLE radio kept alive and wake the CPU on an incoming HID report, so a
  // remote press wakes the device straight from sleep. That needs the IDF power-
  // management path (CONFIG_PM_ENABLE + CONFIG_FREERTOS_USE_TICKLESS_IDLE) plus a
  // low-power clock that survives light sleep — both are compiled OUT of the
  // precompiled Arduino-ESP32 libs (verified: CONFIG_PM_ENABLE is not set), and
  // this C3 has no external 32 kHz crystal (CONFIG_RTC_CLK_SRC_INT_RC). Enabling
  // it requires rebuilding the framework from source — out of scope for the PoC.
  //
  // POC FALLBACK (shipped here): while a remote is CONNECTED, just suppress deep
  // sleep so the device stays awake and the remote keeps working — enough to
  // validate the R500 handshake + key codes. Higher drain (see battery note),
  // gated ONLY on an active connection: with no remote, sleep is exactly as
  // before, and the manual power-button sleep below is still allowed.
  if (sleepTimeoutMs > 0 && !BleHid.isConnected() && millis() - lastActivityTime >= sleepTimeoutMs) {
    LOG_DBG("SLP", "Auto-sleep triggered after %lu ms of inactivity", sleepTimeoutMs);
    enterDeepSleep(true);
    // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
    return;
  }

  if (millis() >= allowSleepAt && gpio.isPressed(HalGPIO::BTN_POWER) &&
      gpio.getPowerButtonHeldTime() > SETTINGS.getPowerButtonDuration()) {
    // If the screenshot combination is potentially being pressed, don't sleep
    if (gpio.isPressed(HalGPIO::BTN_DOWN)) {
      return;
    }
    enterDeepSleep();
    // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
    return;
  }

  // Refresh screen when power button is short-pressed with FORCE_REFRESH setting.
  if (SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::FORCE_REFRESH &&
      mappedInputManager.wasReleased(MappedInputManager::Button::Power)) {
    LOG_DBG("MAIN", "Manual screen refresh triggered");
    RenderLock lock;
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
  }

  // Refresh the battery icon when USB is plugged or unplugged.
  // Placed after sleep guards so we never queue a render that won't be processed.
  if (gpio.wasUsbStateChanged()) {
    activityManager.requestUpdate();
  }

  const unsigned long activityStartTime = millis();
  activityManager.loop();
  const unsigned long activityDuration = millis() - activityStartTime;

  const unsigned long loopDuration = millis() - loopStartTime;
  if (loopDuration > maxLoopDuration) {
    maxLoopDuration = loopDuration;
    if (maxLoopDuration > 50) {
      LOG_DBG("LOOP", "New max loop duration: %lu ms (activity: %lu ms)", maxLoopDuration, activityDuration);
    }
  }

  // Add delay at the end of the loop to prevent tight spinning
  // When an activity requests skip loop delay (e.g., webserver running), use yield() for faster response
  // Otherwise, use longer delay to save power
  if (activityManager.skipLoopDelay()) {
    powerManager.setPowerSaving(false);  // Make sure we're at full performance when skipLoopDelay is requested
    yield();                             // Give FreeRTOS a chance to run tasks, but return immediately
  } else if (bleReady) {
#if FREEINK_BLE_LIGHT_SLEEP
    // M-item 1: the ESP-IDF power manager owns CPU frequency + automatic light
    // sleep while the BLE radio is up (the controller's PM lock pins the APB
    // clock only across radio events, so there's no manual-downclock wedge to
    // avoid). Don't pin frequency; idling here lets the framework enter light
    // sleep (radio alive, ~1mA) between remote keypresses, and a HID report
    // wakes the CPU. Requires the from-source PM framework (see top-of-file note).
    delay(10);
#else
    // ROOT-CAUSE FIX for the connect-time crash: the ESP32-C3 BLE controller
    // cannot tolerate a CPU/APB frequency change while it is active (this build
    // has CONFIG_PM_ENABLE off, so there's no PM lock to hold the clock). The
    // idle downclock below (setCpuFrequencyMhz) was desyncing the controller,
    // which then wedged in r_rwble_hw_disable on an HCI reset -> interrupt-WDT
    // panic. Hold full frequency for as long as the BLE controller is up. Costs
    // battery (no idle downclock during a live remote session) — inherent without
    // the PM framework; that's the M-version light-sleep path.
    powerManager.setPowerSaving(false);
    delay(10);
#endif
  } else {
    if (millis() - lastActivityTime >= HalPowerManager::IDLE_POWER_SAVING_MS) {
      // If we've been inactive for a while, increase the delay to save power
      powerManager.setPowerSaving(true);  // Lower CPU frequency after extended inactivity
      delay(50);
    } else {
      // Short delay to prevent tight loop while still being responsive
      delay(10);
    }
  }
}
