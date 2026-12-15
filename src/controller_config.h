#ifndef CONTROLLER_CONFIG_H
#define CONTROLLER_CONFIG_H

#define SW_GPIO_SIZE 11              // Number of switches
#define LED_GPIO_SIZE 11             // Number of switch LEDs
#define ENC_GPIO_SIZE 1              // Number of encoders
#define ENC_PPR 360                  // Encoder PPR
#define MOUSE_SENS 1                 // Mouse sensitivity multiplier
#define ENC_DEBOUNCE false           // Encoder Debouncing
#define SW_DEBOUNCE_TIME_US 4000     // Switch debounce delay in us
#define ENC_PULSE (ENC_PPR * 4)      // 4 pulses per PPR
#define REACTIVE_TIMEOUT_MAX 1000000 // HID to reactive timeout in us
#define UPDATE_MODE_SW_IDX 6         // Switch index that enters update mode (USB bootloader) when held while plugging in; -1 disables it
// Lighting values below are the defaults. The controller keeps a working copy
// that can be read and changed over USB with tools/picogc-light-config.py and
// stores it in the last flash sector when asked (src/settings/settings.h). Times
// here are microseconds; over USB they are milliseconds. What stays compile
// time: GPIO use, LED/switch/encoder counts, LED_PWM_FREQ_HZ, mouse sensitivity,
// encoder debouncing, the boot RGB mode and update mode.
#define LED_BRIGHTNESS 255             // Switch LED master brightness, 0-255 (0 turns them off)
#define LED_PWM_FREQ_HZ 8000           // Switch LED PWM frequency in Hz; 0 = plain on/off, no PWM
#define LED_FADE_IN_US 40000          // Switch LED fade-in time on press, in us; 0 = instant
#define LED_FADE_OUT_US 250000         // Switch LED fade-out time on release, in us; 0 = instant
#define WS2812B_BRIGHTNESS 255         // WS2812B master brightness, 0-255
#define WS2812B_DEFAULT_MODE 0         // Effect for a controller that has never picked one: 0 = colour cycle, 1 = turbocharger, 2 = turntable spin. After that the choice is remembered in flash - a held switch below, or "set rgb-mode=..." over USB
#define WS2812B_SPIN_SW_IDX 2         // Hold this switch while plugging in to pick turntable spin mode (and remember it); -1 = never
#define WS2812B_SPIN_ENC_IDX 0         // Encoder the spin effect follows (the turntable)
#define WS2812B_SPIN_RENDER_MODE 0     // Trail rendering: 0 = painted (the highlight paints each LED, then it fades on its own), 1 = procedural tail drawn from the highlight every frame
#define WS2812B_SPIN_HEAD_SIZE 1.5f    // Painted mode: width of the highlight in LEDs
#define WS2812B_SPIN_TAIL_MIN 3       // Procedural mode: tail length in LEDs when barely turning
#define WS2812B_SPIN_TAIL_MAX 20      // Procedural mode: tail length in LEDs at full speed
#define WS2812B_SPIN_FADE_IN_US 100000  // Time to reach full brightness while turning; 0 = instant
#define WS2812B_SPIN_FADE_OUT_US 1000000 // Time to fade to black after the turntable stops; 0 = instant (procedural mode only: painted LEDs fade on their own)
#define WS2812B_SPIN_FULL_RPS 2.0f    // Turntable rotations per second that map to full brightness
#define WS2812B_SPIN_MIN_RPS 0.3f     // Deadzone: nothing lights below this net rotation (keep under FULL_RPS)
#define WS2812B_SPIN_SPEED_SMOOTH_US 50000 // Rotation speed measurement window; longer = steadier light, slower reaction
#define WS2812B_SPIN_REVERSE_DEG 3.0f // Procedural mode: minimum turn distance before the tail may change side; 0 = flip at once (whole degrees over USB)
#define WS2812B_SPIN_DIR_SWITCH_US 100000 // Procedural mode: crossfade time when the tail changes side; 0 = instant flip
#define WS2812B_SPIN_PIXEL_FADE_IN_US 80000 // Per strip LED: time constant to brighten as the highlight arrives; 0 = instant
#define WS2812B_SPIN_PIXEL_FADE_OUT_US 300000 // Per strip LED: how long it keeps glowing once the highlight has passed (0 = instant). In painted mode this is the trail: paint fades by itself, so turning faster automatically leaves a longer trail
#define WS2812B_SPIN_COLOR_MODE 3       // Strip colours: 0 = one hue cycling with the turntable, 1 = single colour, 2 = gradient along the tail, 3 = palette ramp around the ring
#define WS2812B_SPIN_COLOR 0xFF2020     // Colour for mode 1, as 0xRRGGBB
#define WS2812B_SPIN_COLOR_HEAD 0xFFC800 // Gradient colour at the highlight (mode 2)
#define WS2812B_SPIN_COLOR_TAIL 0x0064FF // Gradient colour at the tip of the tail (mode 2)
#define WS2812B_SPIN_PALETTE_SIZE 4     // Number of colours in WS2812B_SPIN_PALETTE (mode 3, up to 5)
#define WS2812B_LED_SIZE 46          // Number of WS2812B LEDs
#define WS2812B_LED_ZONES 1          // Number of WS2812B LED Zones
#define WS2812B_LEDS_PER_ZONE                                                  \
  WS2812B_LED_SIZE / WS2812B_LED_ZONES // Number of LEDs per zone

#ifdef PICO_GAME_CONTROLLER_C

// MODIFY KEYBINDS HERE, MAKE SURE LENGTHS MATCH SW_GPIO_SIZE
const uint8_t SW_KEYCODE[] = {HID_KEY_D, HID_KEY_F, HID_KEY_J, HID_KEY_K,
                              HID_KEY_C, HID_KEY_M, HID_KEY_A, HID_KEY_B,
                              HID_KEY_1, HID_KEY_E, HID_KEY_G};
const uint8_t SW_GPIO[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
const uint8_t LED_GPIO[] = {13, 14, 15, 16, 18, 20, 21, 22, 23, 24, 25};
const uint8_t ENC_GPIO[] = {11}; // TT(11, 12)
const bool ENC_REV[] = {false};  // Reverse Encoders
const uint8_t WS2812B_GPIO = 26;

// Colours blended around the ring by the palette colour mode (mode 3), R/G/B
const uint8_t WS2812B_SPIN_PALETTE[WS2812B_SPIN_PALETTE_SIZE][3] = {
    {255, 200, 0}, {255, 32, 32}, {0, 100, 255}, {0, 255, 170}};

#endif

extern bool joy_mode_check;

#endif
