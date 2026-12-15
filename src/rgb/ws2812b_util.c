/*
 * ws2812b utility class
 * @author SpeedyPotato
 */
#include "../settings/settings.h"
#include "ws2812.pio.h"

typedef struct {
  uint8_t r, g, b;
} RGB_t;

/**
 * WS2812B RGB Format Helper
 **/
static inline uint32_t urgb_u32(uint8_t r, uint8_t g, uint8_t b) {
  return ((uint32_t)(r) << 8) | ((uint32_t)(g) << 16) | (uint32_t)(b);
}

/**
 * 768 Color Wheel Picker
 * @param wheel_pos Color value, r->g->b->r...
 **/
static inline uint32_t color_wheel(uint16_t wheel_pos) {
  wheel_pos %= 768;
  if (wheel_pos < 256) {
    return urgb_u32(wheel_pos, 255 - wheel_pos, 0);
  } else if (wheel_pos < 512) {
    wheel_pos -= 256;
    return urgb_u32(255 - wheel_pos, 0, wheel_pos);
  } else {
    wheel_pos -= 512;
    return urgb_u32(0, wheel_pos, 255 - wheel_pos);
  }
}

/**
 * Scale one color channel by the master brightness (WS2812B_BRIGHTNESS)
 **/
static inline uint8_t scale_channel(uint8_t value, uint8_t brightness) {
  return (uint8_t)(((uint16_t)value * brightness + 127) / 255);
}

/**
 * WS2812B RGB Assignment, scaled by the master brightness from the settings
 * (settings.strip_brightness)
 **/
static inline void put_pixel(uint32_t pixel_grb) {
  if (settings.strip_brightness != UINT8_MAX) {
    uint8_t r =
        scale_channel((pixel_grb >> 8) & UINT8_MAX, settings.strip_brightness);
    uint8_t g =
        scale_channel((pixel_grb >> 16) & UINT8_MAX, settings.strip_brightness);
    uint8_t b = scale_channel(pixel_grb & UINT8_MAX, settings.strip_brightness);
    pixel_grb = ((uint32_t)r << 8) | ((uint32_t)g << 16) | b;
  }
  pio_sm_put_blocking(pio1, ENC_GPIO_SIZE, pixel_grb << 8u);
}