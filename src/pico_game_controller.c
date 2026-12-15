/*
 * Pico Game Controller
 * @author SpeedyPotato
 */
#define PICO_GAME_CONTROLLER_C

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bsp/board.h"
#include "controller_config.h"
#include "encoders.pio.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "pico/bootrom.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "tusb.h"
#include "usb_descriptors.h"
// clang-format off
#include "debounce/debounce_include.h"
#include "settings/settings.h"
#include "settings/settings.c"
#include "settings/settings_flash.c"
#include "rgb/rgb_include.h"
#include "led/led_include.h"
// clang-format on

PIO pio, pio_1;
uint32_t enc_val[ENC_GPIO_SIZE];
uint32_t prev_enc_val[ENC_GPIO_SIZE];
int cur_enc_val[ENC_GPIO_SIZE];

bool prev_sw_val[SW_GPIO_SIZE];
uint64_t sw_timestamp[SW_GPIO_SIZE];

bool kbm_report;

uint64_t reactive_timeout_timestamp;

void (*ws2812b_mode)();
static bool rgb_core_running = false; // whether the second core is doing RGB
void (*loop_mode)();
uint16_t (*debounce_mode)();
bool joy_mode_check = true;

union {
  struct {
    uint8_t buttons[LED_GPIO_SIZE];
    RGB_t rgb[WS2812B_LED_ZONES];
  } lights;
  uint8_t raw[LED_GPIO_SIZE + WS2812B_LED_ZONES * 3];
} lights_report;

/**
 * Strip effect for a mode number (RGB_MODE_* in settings/settings.h)
 * Called by this core when the mode is picked, and by the second core when the
 * host changes it over USB.
 **/
void rgb_apply_mode(uint8_t mode) {
  switch (mode) {
    case RGB_MODE_TURBO:
      ws2812b_mode = &turbocharger_color_cycle;
      break;
    case RGB_MODE_SPIN:
      ws2812b_mode = &turntable_spin;
      break;
    default:
      ws2812b_mode = &ws2812b_color_cycle;
      break;
  }
}

/**
 * Pick an effect and remember it, so the next boot without any held switch
 * comes back to the same one. Only a real change is written to flash.
 **/
void rgb_remember_mode(uint8_t mode) {
  if (settings.rgb_mode != mode) {
    settings.rgb_mode = mode;
    settings_request_save();
  }
  rgb_apply_mode(mode);
}

/**
 * WS2812B Lighting
 * @param counter Current number of WS2812B cycles
 **/
void ws2812b_update(uint32_t counter) {
  if (time_us_64() - reactive_timeout_timestamp >= REACTIVE_TIMEOUT_MAX) {
    ws2812b_mode(counter);
  } else {
    for (int i = 0; i < WS2812B_LED_ZONES; i++) {
      for (int j = 0; j < WS2812B_LEDS_PER_ZONE; j++) {
        put_pixel(urgb_u32(lights_report.lights.rgb[i].r,
                           lights_report.lights.rgb[i].g,
                           lights_report.lights.rgb[i].b));
      }
    }
  }
}

/**
 * HID/Reactive Lights
 *
 * Only target levels are set here; led_update() ramps them, so both the
 * switch-driven fallback and HID LED reports fade in/out (settings.led_fade_*)
 * and are capped by settings.led_brightness.
 **/
void update_lights() {
  bool hid_active =
      time_us_64() - reactive_timeout_timestamp < REACTIVE_TIMEOUT_MAX;

  for (int i = 0; i < LED_GPIO_SIZE; i++) {
    uint8_t target = 0;
    if (hid_active) {
      // The host sends on/off per LED; anything non-zero means on.
      if (lights_report.lights.buttons[i] != 0) {
        target = settings.led_brightness;
      }
    } else if (!gpio_get(SW_GPIO[i])) {
      target = settings.led_brightness;
    }
    led_set_target(i, target);
  }

  led_update();
}

struct report {
  uint16_t buttons;
  uint8_t joy0;
  uint8_t joy1;
} report;

/**
 * Gamepad Mode
 **/
void joy_mode() {
  if (tud_hid_ready()) {
    // find the delta between previous and current enc_val
    for (int i = 0; i < ENC_GPIO_SIZE; i++) {
      cur_enc_val[i] +=
          ((ENC_REV[i] ? 1 : -1) * (enc_val[i] - prev_enc_val[i]));
      while (cur_enc_val[i] < 0) cur_enc_val[i] = ENC_PULSE + cur_enc_val[i];
      cur_enc_val[i] %= ENC_PULSE;

      prev_enc_val[i] = enc_val[i];
    }

    report.joy0 = ((double)cur_enc_val[0] / ENC_PULSE) * (UINT8_MAX + 1);
    report.joy1 = 127;

    tud_hid_n_report(0x00, REPORT_ID_JOYSTICK, &report, sizeof(report));
  }
}

/**
 * Keyboard Mode
 **/
void key_mode() {
  if (tud_hid_ready()) {  // Wait for ready, updating mouse too fast hampers
                          // movement
    if (kbm_report) {
      /*------------- Keyboard -------------*/
      uint8_t nkro_report[32] = {0};
      for (int i = 0; i < SW_GPIO_SIZE; i++) {
        if ((report.buttons >> i) % 2 == 1) {
          uint8_t bit = SW_KEYCODE[i] % 8;
          uint8_t byte = (SW_KEYCODE[i] / 8) + 1;
          if (SW_KEYCODE[i] >= 240 && SW_KEYCODE[i] <= 247) {
            nkro_report[0] |= (1 << bit);
          } else if (byte > 0 && byte <= 31) {
            nkro_report[byte] |= (1 << bit);
          }
        }
      }
      tud_hid_n_report(0x00, REPORT_ID_KEYBOARD, &nkro_report,
                       sizeof(nkro_report));
    } else {
      /*------------- Mouse -------------*/
      // find the delta between previous and current enc_val
      int delta[ENC_GPIO_SIZE] = {0};
      for (int i = 0; i < ENC_GPIO_SIZE; i++) {
        delta[i] = (enc_val[i] - prev_enc_val[i]) * (ENC_REV[i] ? 1 : -1);
        prev_enc_val[i] = enc_val[i];
      }
      tud_hid_mouse_report(REPORT_ID_MOUSE, 0x00, delta[0] * MOUSE_SENS, 0, 0,
                           0);
    }
    // Alternate reports
    kbm_report = !kbm_report;
  }
}

/**
 * Update Input States
 * Note: Switches are pull up, negate value
 **/
void update_inputs() {
  for (int i = 0; i < SW_GPIO_SIZE; i++) {
    // If switch gets pressed, record timestamp
    if (prev_sw_val[i] == false && !gpio_get(SW_GPIO[i]) == true) {
      sw_timestamp[i] = time_us_64();
    }
    prev_sw_val[i] = !gpio_get(SW_GPIO[i]);
  }
}

/**
 * DMA Encoder Logic For 2 Encoders
 **/
void dma_handler() {
  uint i = 1;
  int interrupt_channel = 0;
  while ((i & dma_hw->ints0) == 0) {
    i = i << 1;
    ++interrupt_channel;
  }
  dma_hw->ints0 = 1u << interrupt_channel;
  if (interrupt_channel < 4) {
    dma_channel_set_read_addr(interrupt_channel, &pio->rxf[interrupt_channel],
                              true);
  }
}

/**
 * Second Core Runnable
 **/
void core1_entry() {
  // This core runs effects out of flash, so it is the one that gets paused for
  // a settings save; the USB core does the writing.
  flash_safe_execute_core_init();

  uint32_t counter = 0;
  uint8_t applied_mode = settings.rgb_mode;
  while (1) {
    if (settings.rgb_mode != applied_mode) {
      // the host can change the effect without restarting the controller
      applied_mode = settings.rgb_mode;
      rgb_apply_mode(applied_mode);
    }
    ws2812b_update(++counter);
    sleep_ms(5);
  }
}

/**
 * Initialize Board Pins
 **/
void init() {
  // Lighting settings: the compiled in defaults, then anything the host saved
  settings_defaults();
  settings_load();

  // LED Pin on when connected
  gpio_init(25);
  gpio_set_dir(25, GPIO_OUT);
  gpio_put(25, 1);

  // Set up the state machine for encoders
  pio = pio0;
  uint offset = pio_add_program(pio, &encoders_program);

  // Setup Encoders
  for (int i = 0; i < ENC_GPIO_SIZE; i++) {
    enc_val[i], prev_enc_val[i], cur_enc_val[i] = 0;
    encoders_program_init(pio, i, offset, ENC_GPIO[i], ENC_DEBOUNCE);

    dma_channel_config c = dma_channel_get_default_config(i);
    channel_config_set_read_increment(&c, false);
    channel_config_set_write_increment(&c, false);
    channel_config_set_dreq(&c, pio_get_dreq(pio, i, false));

    dma_channel_configure(i, &c,
                          &enc_val[i],   // Destination pointer
                          &pio->rxf[i],  // Source pointer
                          0x10,          // Number of transfers
                          true           // Start immediately
    );
    irq_set_exclusive_handler(DMA_IRQ_0, dma_handler);
    irq_set_enabled(DMA_IRQ_0, true);
    dma_channel_set_irq0_enabled(i, true);
  }

  reactive_timeout_timestamp = time_us_64();

  // Set up WS2812B
  pio_1 = pio1;
  uint offset2 = pio_add_program(pio_1, &ws2812_program);
  ws2812_program_init(pio_1, ENC_GPIO_SIZE, offset2, WS2812B_GPIO, 800000,
                      false);

  // Setup Button GPIO
  for (int i = 0; i < SW_GPIO_SIZE; i++) {
    prev_sw_val[i] = false;
    sw_timestamp[i] = 0;
    gpio_init(SW_GPIO[i]);
    gpio_set_function(SW_GPIO[i], GPIO_FUNC_SIO);
    gpio_set_dir(SW_GPIO[i], GPIO_IN);
    gpio_pull_up(SW_GPIO[i]);
  }

  // Setup LED GPIO
  for (int i = 0; i < LED_GPIO_SIZE; i++) {
    gpio_init(LED_GPIO[i]);
    gpio_set_dir(LED_GPIO[i], GPIO_OUT);
  }

  // Brightness (PWM) + fade control for the LEDs
  led_init();

  // Set listener bools
  kbm_report = false;

  // Joy/KB Mode Switching
  if (!gpio_get(SW_GPIO[0])) {
    loop_mode = &key_mode;
    joy_mode_check = false;
  } else {
    loop_mode = &joy_mode;
    joy_mode_check = true;
  }

  // RGB Mode: whatever was saved last (or the compiled in default to start
  // with) is what runs. A held switch at boot picks a mode and is then
  // remembered, so the next boot without holding anything gets the same effect.
  rgb_apply_mode(settings.rgb_mode);

  if (!gpio_get(SW_GPIO[1])) {
    rgb_remember_mode(RGB_MODE_TURBO);
  }

#if WS2812B_SPIN_SW_IDX >= 0
  // Turntable spin mode wins over the other RGB modes when requested.
  if (!gpio_get(SW_GPIO[WS2812B_SPIN_SW_IDX])) {
    rgb_remember_mode(RGB_MODE_SPIN);
  }
#endif

  // Update Mode: hold this switch while plugging in to reboot into the USB
  // bootloader (RPI-RP2 drive), so a new .uf2 can be dragged on without
  // pressing BOOTSEL. Ported from SilverIIDX; interface 2 (PICOBOOT) is
  // disabled so only the mass storage interface is exposed.
#if UPDATE_MODE_SW_IDX >= 0
  if (!gpio_get(SW_GPIO[UPDATE_MODE_SW_IDX])) {
    reset_usb_boot(0, 2);
  }
#endif

  // Debouncing Mode
  debounce_mode = &debounce_eager;

  // Disable RGB: with this switch held at boot the second core is never
  // started, and a settings save is then written without pausing anybody.
  if (gpio_get(SW_GPIO[8])) {
    rgb_core_running = true;
    multicore_launch_core1(core1_entry);
  }
}

/**
 * Main Loop Function
 **/
int main(void) {
  board_init();
  init();
  tusb_init();

  while (1) {
    tud_task();  // tinyusb device task
    update_inputs();
    report.buttons = debounce_mode();
    // configuration answers get the endpoint before the next report of the stream
    // configuration answers get the endpoint before the next report of the stream
    settings_tx_poll();
    settings_service(rgb_core_running); // saved settings are written here
    loop_mode();
    update_lights();
  }

  return 0;
}

// Invoked when received GET_REPORT control request
// Application must fill buffer report's content and return its length.
// Return zero will cause the stack to STALL request
uint16_t tud_hid_get_report_cb(uint8_t itf, uint8_t report_id,
                               hid_report_type_t report_type, uint8_t* buffer,
                               uint16_t reqlen) {
  // TODO not Implemented
  (void)itf;
  (void)report_id;
  (void)report_type;
  (void)buffer;
  (void)reqlen;

  return 0;
}

// Invoked when received SET_REPORT control request or
// received data on OUT endpoint ( Report ID = 0, Type = 0 )
void tud_hid_set_report_cb(uint8_t itf, uint8_t report_id,
                           hid_report_type_t report_type, uint8_t const* buffer,
                           uint16_t bufsize) {
  (void)itf;
  if (report_id == REPORT_ID_CONFIG && report_type == HID_REPORT_TYPE_OUTPUT) {
    // Lighting settings from the host, see settings/settings.h
    settings_handle_report(buffer, bufsize);
    return;
  }
  if (report_id == 2 && report_type == HID_REPORT_TYPE_OUTPUT &&
      bufsize >= sizeof(lights_report))  // light data
  {
    size_t i = 0;
    for (i; i < sizeof(lights_report); i++) {
      lights_report.raw[i] = buffer[i];
    }
    reactive_timeout_timestamp = time_us_64();
  }
}
