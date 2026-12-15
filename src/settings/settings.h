/**
 * Runtime lighting settings
 *
 * The lighting tunables can be changed from the connected machine over a
 * dedicated HID configuration report, and are kept in the last flash sector so
 * they survive an unplug. Everything else - GPIO use, LED and switch counts,
 * PWM frequency, encoder setup, which RGB mode boots - stays compile time.
 *
 * Defaults come from controller_config.h, so a controller that has never been
 * configured over USB behaves exactly as it is compiled.
 *
 * The protocol is deliberately not GP2040-CE compatible: the joystick, keyboard
 * and lights reports are used by arcade simulators and runners to control the
 * LEDs, and those keep working untouched.
 **/

#ifndef SETTINGS_H_
#define SETTINGS_H_

#include <stdbool.h>
#include <stdint.h>

// Largest palette a settings record can hold
#define SETTINGS_PALETTE_MAX 5

// Settings layout this firmware speaks; a host tool has to match it
#define SETTINGS_LAYOUT_VERSION 2

// Which strip effect the controller runs. Same numbering as the compiled in
// WS2812B_DEFAULT_MODE. "RGB off" is not one of these: that is the held switch
// at boot, which leaves the second core unused altogether.
#define RGB_MODE_CYCLE 0u // hue cycle around the ring
#define RGB_MODE_TURBO 1u // turbocharger sweep
#define RGB_MODE_SPIN 2u  // turntable trail, follows the encoder
#define RGB_MODE_LAST RGB_MODE_SPIN

// Both directions of the configuration report, in bytes (6 byte header +
// settings). The USB HID report size in usb_descriptors.h uses this.
#define SETTINGS_REPORT_SIZE 63
// Configuration report (report ID 5), 57 byte payload either way.
//
//   host -> device: cmd, sync, version, [settings]
//   device -> host: reply, cmd, status, size, version, [settings]
//
#define SETTINGS_CMD_GET 0x01      // send me the settings in use
#define SETTINGS_CMD_SET 0x02      // apply the settings in this report
#define SETTINGS_CMD_SAVE 0x03     // write them to flash
#define SETTINGS_CMD_DEFAULTS 0x04 // go back to the compiled in defaults
#define SETTINGS_CMD_INFO 0x05     // layout version and size

#define SETTINGS_REPLY 0x81
#define SETTINGS_SYNC 0x4C

#define SETTINGS_STATUS_OK 0x00
#define SETTINGS_STATUS_SHORT 0x01    // report too small for the command
#define SETTINGS_STATUS_VERSION 0x02  // settings layout does not match
#define SETTINGS_STATUS_BADLEN 0x03   // settings size does not match

// The record travels as bytes, over USB and into flash, so it must not carry
// trailing padding to satisfy an alignment the transfer never asks for.
#if defined(__GNUC__)
#define SETTINGS_PACKED __attribute__((packed))
#else
#define SETTINGS_PACKED
#endif

typedef struct SETTINGS_PACKED {
  // Colours, as 0xRRGGBB
  uint32_t colour_solid;  // single colour mode
  uint32_t colour_head;   // highlight colour of the gradient
  uint32_t colour_tail;   // colour the gradient ages into

  // Times in milliseconds; 0 means instant
  uint16_t led_fade_in_ms;   // switch LEDs, on press
  uint16_t led_fade_out_ms;  // switch LEDs, on release
  uint16_t spin_fade_in_ms;  // brightness ramp while turning
  uint16_t spin_fade_out_ms; // brightness ramp once stopped
  uint16_t spin_pixel_fade_in_ms;   // how softly a strip LED brightens
  uint16_t spin_pixel_fade_out_ms;  // how long a strip LED keeps glowing
  uint16_t spin_speed_smooth_ms;    // rotation speed averaging window
  uint16_t spin_dir_switch_ms;      // tail side crossfade (render mode 1)

  // Speeds in rotations/second, multiplied by 100
  uint16_t spin_min_rps_x100;  // below this nothing lights
  uint16_t spin_full_rps_x100; // at this the lights are at full brightness

  // Levels and counts
  uint8_t led_brightness;     // switch LED master brightness
  uint8_t strip_brightness;   // WS2812B master brightness
  uint8_t spin_render_mode;   // 0 painted trail, 1 profile tail
  uint8_t spin_colour_mode;   // 0 hue, 1 solid, 2 gradient, 3 palette
  uint8_t spin_head_size_x10; // painted highlight width, in 1/10 LEDs
  uint8_t spin_tail_min;      // render mode 1 tail length in LEDs
  uint8_t spin_tail_max;
  uint8_t spin_reverse_deg;   // render mode 1 back turn before the side flips
  uint8_t rgb_mode;           // which strip effect runs, see RGB_MODE_*
  uint8_t palette_size;       // entries in palette
  uint8_t palette[SETTINGS_PALETTE_MAX][3];
} settings_t;

extern settings_t settings;

// Fill settings with the values from controller_config.h and clamp to range.
void settings_defaults(void);
// Reject out of range values so a bad report cannot wedge the effects.
void settings_sanitize(void);
// Handle a configuration report from the host; sends a report back.
void settings_handle_report(const uint8_t *data, uint16_t len);
// Send the answer again if the endpoint was busy; call from the loop that
// already sends HID reports.
void settings_tx_poll(void);
// Flash record (settings_flash.c)
bool settings_load(void);         // from flash into settings, false = not found
void settings_request_save(void); // written by the next settings_service() call
// Do the pending flash write, from the core that is not running effects. Pass
// whether the other core is running, so the pause is only attempted when there
// is a core that can be paused.
void settings_service(bool other_core_running);

#endif /* SETTINGS_H_ */
