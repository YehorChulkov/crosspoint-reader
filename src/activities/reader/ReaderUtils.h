#pragma once

#include <CrossPointSettings.h>
#include <GfxRenderer.h>
#include <HalTiltSensor.h>
#include <Logging.h>

#include "MappedInputManager.h"

namespace ReaderUtils {

constexpr unsigned long GO_HOME_MS = 1000;
constexpr unsigned long SKIP_HOLD_MS = 700;
constexpr unsigned long BOOKMARK_HOLD_MS = 400;
constexpr unsigned long BOOKMARK_MESSAGE_DURATION_MS = 2500;

inline void applyOrientation(GfxRenderer& renderer, const uint8_t orientation) {
  switch (orientation) {
    case CrossPointSettings::ORIENTATION::PORTRAIT:
      renderer.setOrientation(GfxRenderer::Orientation::Portrait);
      break;
    case CrossPointSettings::ORIENTATION::LANDSCAPE_CW:
      renderer.setOrientation(GfxRenderer::Orientation::LandscapeClockwise);
      break;
    case CrossPointSettings::ORIENTATION::INVERTED:
      renderer.setOrientation(GfxRenderer::Orientation::PortraitInverted);
      break;
    case CrossPointSettings::ORIENTATION::LANDSCAPE_CCW:
      renderer.setOrientation(GfxRenderer::Orientation::LandscapeCounterClockwise);
      break;
    default:
      break;
  }
}

struct PageTurnResult {
  bool prev;
  bool next;
  bool fromTilt;
};

// includeFrontLeftRight: when true (default) the front Left/Right buttons also
// turn pages, alongside the dedicated side Up/Down (PageBack/PageForward) buttons
// — the historical behavior, kept for the TXT/XTC readers. The EPUB reader passes
// false because it repurposes the front Left/Right buttons for font-size control;
// paging there stays on the side Up/Down buttons (plus tilt / power-turn).
inline PageTurnResult detectPageTurn(const MappedInputManager& input, bool includeFrontLeftRight = true,
                                     bool includeSidePagers = true) {
  const bool usePress = SETTINGS.longPressButtonBehavior == SETTINGS.OFF;
  const bool tiltNext = SETTINGS.tiltPageTurn && halTiltSensor.wasTiltedForward();
  const bool tiltPrev = SETTINGS.tiltPageTurn && halTiltSensor.wasTiltedBack();
  const bool swapFront = input.isNavDirectionSwapped();
  const auto prevButton = swapFront ? MappedInputManager::Button::Right : MappedInputManager::Button::Left;
  const auto nextButton = swapFront ? MappedInputManager::Button::Left : MappedInputManager::Button::Right;
  const bool frontPrev =
      includeFrontLeftRight && (usePress ? input.wasPressed(prevButton) : input.wasReleased(prevButton));
  const bool frontNext =
      includeFrontLeftRight && (usePress ? input.wasPressed(nextButton) : input.wasReleased(nextButton));
  // includeSidePagers gates the PHYSICAL PageBack/PageForward buttons — the EPUB
  // reader passes false because those physical buttons are repurposed for font
  // size there. But the BLE remote's page keys arrive as VIRTUAL PageBack/
  // PageForward presses and must ALWAYS turn pages (the remote is a pure page-
  // turner, never a font control), so they are OR'd in unconditionally.
  const bool sidePrev =
      (includeSidePagers && (usePress ? input.wasPressed(MappedInputManager::Button::PageBack)
                                      : input.wasReleased(MappedInputManager::Button::PageBack))) ||
      input.wasVirtuallyPressed(MappedInputManager::Button::PageBack);
  const bool sideNext =
      (includeSidePagers && (usePress ? input.wasPressed(MappedInputManager::Button::PageForward)
                                      : input.wasReleased(MappedInputManager::Button::PageForward))) ||
      input.wasVirtuallyPressed(MappedInputManager::Button::PageForward);
  const bool prev = tiltPrev || frontPrev || sidePrev;
  const bool powerTurn = SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::PAGE_TURN &&
                         input.wasReleased(MappedInputManager::Button::Power);
  const bool next = tiltNext || powerTurn || frontNext || sideNext;
  return {prev, next, tiltPrev || tiltNext};
}

inline void displayWithRefreshCycle(const GfxRenderer& renderer, int& pagesUntilFullRefresh) {
  if (pagesUntilFullRefresh <= 1) {
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
  } else {
    renderer.displayBuffer();
    pagesUntilFullRefresh--;
  }
}

// Grayscale anti-aliasing pass. Renders content twice (LSB + MSB) to build
// the grayscale buffer. Only the content callback is re-rendered — status bars
// and other overlays should be drawn before calling this.
// Kept as a template to avoid std::function overhead; instantiated once per reader type.
template <typename RenderFn>
void renderAntiAliased(GfxRenderer& renderer, RenderFn&& renderFn) {
  if (!renderer.storeBwBuffer()) {
    LOG_ERR("READER", "Failed to store BW buffer for anti-aliasing");
    return;
  }

  renderer.clearScreen(0x00);
  renderer.setRenderMode(GfxRenderer::GRAYSCALE_LSB);
  renderFn();
  renderer.copyGrayscaleLsbBuffers();

  renderer.clearScreen(0x00);
  renderer.setRenderMode(GfxRenderer::GRAYSCALE_MSB);
  renderFn();
  renderer.copyGrayscaleMsbBuffers();

  renderer.displayGrayBuffer();
  renderer.setRenderMode(GfxRenderer::BW);

  renderer.restoreBwBuffer();
}

}  // namespace ReaderUtils
