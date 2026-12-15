/*
 * Switch LED brightness + fade utility
 *
 * Every LED is driven at a 0-255 level:
 *   - hardware PWM when the pin has the PWM function (all GPIO 0-29 on RP2040)
 *   - plain digital output when LED_PWM_FREQ_HZ is set to 0, or when the pin has
 *     no PWM channel on the chip
 * Levels are ramped with led_set_target(), so a pressed/released switch (or a
 * HID LED report) fades instead of snapping on/off. The fade times and the
 * master brightness come from the runtime settings (settings.h); the PWM
 * frequency stays compile time.
 **/
#include "../settings/settings.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "pico/stdlib.h"

// How often the ramp is stepped. 2ms gives a smooth ramp at ~0.1% CPU cost.
#define LED_FADE_STEP_US 2000

#define LED_PWM_STEPS 256 // 8 bit duty resolution

typedef struct {
  bool pwm;
  uint8_t slice;
  uint8_t chan;
} led_out_t;

static led_out_t led_out[LED_GPIO_SIZE];

static uint8_t led_level[LED_GPIO_SIZE];    // level currently driven, 0-255
static uint8_t led_from[LED_GPIO_SIZE];     // ramp start level
static uint8_t led_to[LED_GPIO_SIZE];       // ramp target level
static uint64_t led_ramp_start[LED_GPIO_SIZE];
static uint32_t led_ramp_us[LED_GPIO_SIZE]; // 0 = no ramp running

/**
 * Drive a single LED
 **/
static void led_write(uint8_t idx, uint8_t level) {
  led_level[idx] = level;
  if (led_out[idx].pwm) {
    pwm_set_chan_level(led_out[idx].slice, led_out[idx].chan, level);
  } else {
    // Digital fallback: dim levels are clamped to on/off.
    gpio_put(LED_GPIO[idx], level >= UINT8_MAX / 2);
  }
}

/**
 * Set up PWM slices / GPIO for every LED. Call after the LED GPIOs are set up.
 **/
void led_init(void) {
#if LED_PWM_FREQ_HZ > 0
  uint32_t slice_mask = 0;
  // The hardware DIV field is a 12.8 bit fixed point divider, while the SDK's
  // pwm_set_clkdiv() only writes the low 8.4 bits (max 255.94 -> ~1.9kHz at 8
  // bit duty). Write the field directly so LED_PWM_FREQ_HZ is honoured from
  // ~120Hz up to ~490kHz.
  float clkdiv =
      (float)clock_get_hz(clk_sys) / ((float)LED_PWM_STEPS * LED_PWM_FREQ_HZ);
  uint32_t div_reg = (uint32_t)(clkdiv * 256.0f + 0.5f);
  if (div_reg < 1u << 8) {
    div_reg = 1u << 8; // divider 1.0 is the fastest setting
  } else if (div_reg > 4095u << 8) {
    div_reg = 4095u << 8; // slowest setting reachable through the field
  }
#endif

  for (int i = 0; i < LED_GPIO_SIZE; i++) {
    uint8_t pin = LED_GPIO[i];
    led_level[i] = 0;
    led_from[i] = 0;
    led_to[i] = 0;
    led_ramp_us[i] = 0;
    led_ramp_start[i] = 0;

#if LED_PWM_FREQ_HZ > 0
    uint slice = pwm_gpio_to_slice_num(pin);
    led_out[i].pwm = slice < NUM_PWM_SLICES;
    led_out[i].slice = (uint8_t)slice;
    led_out[i].chan = (uint8_t)pwm_gpio_to_channel(pin);
    if (led_out[i].pwm) {
      gpio_set_function(pin, GPIO_FUNC_PWM);
      // Two LEDs on the same slice (e.g. GPIO 14/15) share wrap + divisor.
      if (!((slice_mask >> slice) & 1u)) {
        pwm_set_wrap(slice, LED_PWM_STEPS - 1);
        pwm_hw->slice[slice].div = div_reg;
        pwm_set_enabled(slice, true);
        slice_mask |= 1u << slice;
      }
      pwm_set_chan_level(slice, led_out[i].chan, 0);
      continue;
    }
#endif
    led_out[i].pwm = false;
    gpio_init(pin);
    gpio_set_dir(pin, GPIO_OUT);
    gpio_put(pin, 0);
  }
}

/**
 * Start a ramp towards a new level (0 = off, UINT8_MAX = full brightness)
 **/
void led_set_target(uint8_t idx, uint8_t target) {
  if (target == led_to[idx]) {
    return;
  }

  uint32_t fade_us = 1000u * (target > led_level[idx] ? settings.led_fade_in_ms
                                                      : settings.led_fade_out_ms);
  led_from[idx] = led_level[idx];
  led_to[idx] = target;

  if (fade_us == 0 || target == led_from[idx]) {
    led_ramp_us[idx] = 0;
    led_write(idx, target);
    return;
  }

  led_ramp_us[idx] = fade_us;
  led_ramp_start[idx] = time_us_64();
}

/**
 * Step all running ramps. Called from the main loop; rate limited internally.
 **/
void led_update(void) {
  static uint64_t next_step = 0;
  uint64_t now = time_us_64();
  if (now < next_step) {
    return;
  }
  next_step = now + LED_FADE_STEP_US;

  for (int i = 0; i < LED_GPIO_SIZE; i++) {
    if (led_ramp_us[i] == 0) {
      continue;
    }

    uint64_t elapsed = now - led_ramp_start[i];
    if (elapsed >= led_ramp_us[i]) {
      led_ramp_us[i] = 0;
      led_write(i, led_to[i]);
      continue;
    }

    int32_t delta = (int32_t)led_to[i] - (int32_t)led_from[i];
    int32_t level =
        (int32_t)led_from[i] +
        (int32_t)(((int64_t)delta * (int64_t)elapsed) / (int64_t)led_ramp_us[i]);
    led_write(i, (uint8_t)(level < 0 ? 0 : (level > UINT8_MAX ? UINT8_MAX : level)));
  }
}
