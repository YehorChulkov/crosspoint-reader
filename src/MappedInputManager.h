#pragma once

#include <HalGPIO.h>

class GfxRenderer;

class MappedInputManager {
 public:
  enum class Button { Back, Confirm, Left, Right, Up, Down, Power, PageBack, PageForward, NavNext, NavPrevious };

  struct Labels {
    const char* btn1;
    const char* btn2;
    const char* btn3;
    const char* btn4;
  };

  MappedInputManager(HalGPIO& gpio, const GfxRenderer& renderer) : gpio(gpio), renderer(renderer) {}

  void update() const { gpio.update(); }
  bool wasPressed(Button button) const;
  bool wasReleased(Button button) const;
  bool isPressed(Button button) const;
  bool wasAnyPressed() const;
  bool wasAnyReleased() const;
  unsigned long getHeldTime() const;
  Labels mapLabels(const char* back, const char* confirm, const char* previous, const char* next) const;
  // Returns the raw front button index that was pressed this frame (or -1 if none).
  int getPressedFrontButton() const;

  // True when the control axis is flipped relative to the physical buttons: the user opted into
  // orientation-following front buttons AND the screen is *currently rendered* rotated (INVERTED /
  // LANDSCAPE_CCW). Keyed on the live renderer orientation rather than the persisted reader setting,
  // so portrait UI (home, settings) never swaps while the reader and its menus do.
  [[nodiscard]] bool isNavDirectionSwapped() const;

  // --- Virtual input overlay (BLE remote / external input sources) -----------
  // A one-frame overlay: a virtual press/release makes wasPressed()/wasReleased()
  // report a logical button exactly like a physical edge for the current frame.
  // The main loop calls clearVirtualInput() once per iteration (before injecting
  // this frame's BLE events), so the overlay never leaks across frames.
  void injectVirtualPress(Button button) { virtualPressed_ |= buttonBit(button); }
  void injectVirtualRelease(Button button) { virtualReleased_ |= buttonBit(button); }
  void clearVirtualInput() {
    virtualPressed_ = 0;
    virtualReleased_ = 0;
  }
  [[nodiscard]] bool hadVirtualInput() const { return virtualPressed_ != 0 || virtualReleased_ != 0; }
  // True only for a VIRTUAL (injected, e.g. BLE remote) press this frame, ignoring
  // physical edges — lets a consumer route remote input differently from the
  // physical button that maps to the same logical Button (the EPUB reader repurposes
  // the physical Up/Down for font, but the remote's PageBack/PageForward must page).
  [[nodiscard]] bool wasVirtuallyPressed(Button button) const { return (virtualPressed_ & buttonBit(button)) != 0; }

 private:
  // Named buttonBit (not "bit") to avoid Arduino.h's `#define bit(b) (1UL<<(b))` macro.
  static constexpr uint16_t buttonBit(Button b) { return static_cast<uint16_t>(1u << static_cast<uint8_t>(b)); }

  HalGPIO& gpio;
  // Logical-to-physical button mapping depends on what the user is actually looking at: when the
  // screen is rendered rotated, the directional buttons must flip to match. The renderer is the only
  // authority on the *live* orientation (the reader rotates it and restores portrait on exit), so we
  // read it here instead of CrossPointSettings.orientation, which is just the persisted reader
  // preference and stays "rotated" even while portrait UI like home/settings is on screen.
  const GfxRenderer& renderer;

  // One-frame virtual edges keyed by (1 << Button). OR'd into wasPressed()/
  // wasReleased() so injected input is indistinguishable from a physical edge.
  uint16_t virtualPressed_ = 0;
  uint16_t virtualReleased_ = 0;

  bool mapButton(Button button, bool (HalGPIO::*fn)(uint8_t) const) const;
};
