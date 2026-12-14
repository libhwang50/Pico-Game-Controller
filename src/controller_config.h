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
#define LED_BRIGHTNESS 255             // Switch LED master brightness, 0-255 (0 turns them off)
#define LED_PWM_FREQ_HZ 8000           // Switch LED PWM frequency in Hz; 0 = plain on/off, no PWM
#define LED_FADE_IN_US 40000          // Switch LED fade-in time on press, in us; 0 = instant
#define LED_FADE_OUT_US 250000         // Switch LED fade-out time on release, in us; 0 = instant
#define WS2812B_BRIGHTNESS 255         // WS2812B master brightness, 0-255
#define WS2812B_DEFAULT_MODE 0         // Boot RGB mode: 0 = color cycle, 1 = turbocharger, 2 = turntable spin
#define WS2812B_SPIN_SW_IDX 2         // Hold this switch while plugging in to force turntable spin mode; -1 = never
#define WS2812B_SPIN_ENC_IDX 0         // Encoder the spin effect follows (the turntable)
#define WS2812B_SPIN_TAIL_MIN 3       // Tail length in LEDs when barely turning
#define WS2812B_SPIN_TAIL_MAX 20      // Tail length in LEDs at full speed (grows with rotation speed)
#define WS2812B_SPIN_FADE_IN_US 100000  // Time to reach full brightness while turning; 0 = instant
#define WS2812B_SPIN_FADE_OUT_US 1000000 // Time to fade to black after the turntable stops; 0 = instant
#define WS2812B_SPIN_FULL_RPS 2.0f    // Turntable rotations per second that map to full brightness
#define WS2812B_SPIN_MIN_RPS 0.3f     // Deadzone: nothing lights below this net rotation (keep under FULL_RPS)
#define WS2812B_SPIN_SPEED_SMOOTH_US 50000 // Rotation speed measurement window; longer = steadier light, slower reaction
#define WS2812B_SPIN_REVERSE_DEG 3.0f // Minimum turn distance before the tail may change side; 0 = flip at once
#define WS2812B_SPIN_DIR_SWITCH_US 100000 // Crossfade time when the tail changes side; 0 = instant flip
#define WS2812B_SPIN_PIXEL_FADE_IN_US 80000 // Per strip LED: time constant to brighten as the highlight arrives; 0 = instant
#define WS2812B_SPIN_PIXEL_FADE_OUT_US 120000 // Per strip LED: time constant to dim once the highlight has passed; 0 = instant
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

#endif

extern bool joy_mode_check;

#endif
