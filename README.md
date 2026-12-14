# Pico-Game-Controller

This branch was developed with IIDX in mind. Capable of handling 11 buttons, 11 LEDs, 1 WS2812B RGB strip, and 1 encoder. Note: 12 buttons/LEDs are reported but B8 should probably not be used (https://github.com/veroxzik/arduino-konami-spoof)

Demo of this firmware running on Pocket SDVX Pico, purchasable at https://discord.gg/MmuKd73XbY

![Pocket SDVX Pico](demo.gif)

Currently working/fixed:

- Gamepad mode - default boot mode
- NKRO Keyboard & Mouse Mode - hold first button(gpio4) to enter kb mode
- HID LEDs with Reactive LED fallback
- ws2812b rgb on second core
- 2 ws2812b hid descriptor zones
- sdvx/iidx spoof - Tested on EAC - checkout branches release/pocket-sdvx-pico or release/pocket-iidx
- 1000hz polling
- Reversable Encoders with debouncing
- Switch debouncing
- Switch and LED pins are now staggered for easier wiring
- Fix 0-~71% encoder rollover in gamepad mode, uint32 max val isn't divisible evenly by ppr\*4 for joystick - thanks friends
- HID LEDs now have labels, thanks CrazyRedMachine
- refactor ws2812b into a seperate file for cleaner code & implement more RGB modes (added turbocharger mode) - hold second button (gpio 6) to swap to turbocharger mode; hold 9th button (gpio 20) to turn off RGB
- refactor debouncing algorithms into separate files for cleaner code
- update mode - hold 7th button while plugging in to enter the USB bootloader (no BOOTSEL button needed), ported from SilverIIDX
- customizable reactive/switch LED lighting - hardware PWM brightness (LED_BRIGHTNESS, LED_PWM_FREQ_HZ) and fade in/out on press/release (LED_FADE_IN_US, LED_FADE_OUT_US) for the button LEDs, master brightness for the WS2812B strip (WS2812B_BRIGHTNESS); all in controller_config.h
- turntable spin RGB mode - strip highlight follows the turntable angle with a trailing tail, hue flows with rotation, and the whole effect fades in as you spin and fades out when you stop (WS2812B_SPIN_FADE_IN_US / WS2812B_SPIN_FADE_OUT_US); meant for strips mounted in the turntable. Stable during real play: the rotation speed is measured over a window (WS2812B_SPIN_SPEED_SMOOTH_US) with a deadzone (WS2812B_SPIN_MIN_RPS), the tail only changes side after a minimum turn distance (WS2812B_SPIN_REVERSE_DEG) and crossfades when it does (WS2812B_SPIN_DIR_SWITCH_US), and the tail length grows with speed (WS2812B_SPIN_TAIL_MIN..MAX). Each strip LED is smoothed on its own (WS2812B_SPIN_PIXEL_FADE_IN_US / WS2812B_SPIN_PIXEL_FADE_OUT_US) so the highlight walks into an LED instead of snapping it on

TODO:

- Store last mode in flash memory (probably implement into above TODO if possible) https://www.raspberrypi.org/forums/viewtopic.php?t=305570
- store configuration settings in a text file? consider implementing littlefs https://github.com/littlefs-project/littlefs https://www.raspberrypi.org/forums/viewtopic.php?t=313009 https://www.raspberrypi.org/forums/viewtopic.php?p=1894014#p1894014

How to Use:

- For basic flashing, see README in build_uf2
- Otherwise, setup the C++ environment for the Pi Pico as per https://datasheets.raspberrypi.org/pico/getting-started-with-pico.pdf
- Build pico-examples directory once to ensure all the tinyusb and other libraries are there. You might have to move the pico-sdk folder into pico-examples/build for it to play nice.
- Move pico-sdk back outside to the same level directory as Pico-Game-Controller.
- Open Pico-Game-Controller in VSCode(assuming this is setup for the Pi Pico) and see if everything builds.
- Tweakable parameters are in controller_config.h
- LED lighting: LED_BRIGHTNESS / WS2812B_BRIGHTNESS are 0-255 master dimmers (0 turns the LEDs off). LED_PWM_FREQ_HZ sets the button-LED PWM frequency (~120Hz-490kHz is reachable, 8000 default, 0 disables PWM and keeps plain on/off). LED_FADE_IN_US / LED_FADE_OUT_US are fade durations in microseconds (0 = instant); fades apply to the switch-driven fallback and to HID LED reports alike. On RP2040 every GPIO 0-29 has a PWM function, so all LED pins dim; two LEDs sharing a PWM slice (e.g. GPIO 14/15) share frequency and resolution.
- RGB modes: WS2812B_DEFAULT_MODE picks the boot mode (0 = color cycle, 1 = turbocharger, 2 = turntable spin). Holding the 2nd button while plugging in still selects turbocharger; holding switch WS2812B_SPIN_SW_IDX (default 2, the 3rd button) selects turntable spin. For a strip in the turntable, set WS2812B_DEFAULT_MODE to 2. The spin effect follows the encoder named by WS2812B_SPIN_ENC_IDX: the tail length grows with rotation speed between WS2812B_SPIN_TAIL_MIN and WS2812B_SPIN_TAIL_MAX, WS2812B_SPIN_FULL_RPS is the rotations/second that reach full brightness (lower = lights up sooner), and WS2812B_SPIN_MIN_RPS keeps it dark below a slow crawl. WS2812B_SPIN_SPEED_SMOOTH_US is how long the rotation speed is averaged over: raise it if the lights still pulse at slow speed, lower it if they feel sluggish. Set WS2812B_SPIN_REVERSE_DEG to 0 and WS2812B_SPIN_DIR_SWITCH_US to 0 for the old behaviour where the tail flips instantly on any reversal. WS2812B_SPIN_PIXEL_FADE_IN_US / FADE_OUT_US are per-LED time constants (63% in one value, ~95% in three): they decide how softly the highlight arrives and how long an LED glows after it has passed. Long values smear the highlight around the ring and lower the peak brightness of the head, short values keep a hard comet.

Thanks to:

- Everyone in the Cons & Stuff Discord for providing near instant support to questions.
- https://github.com/hathach/tinyusb/tree/master/examples/device/hid_composite
- https://github.com/mdxtinkernick/pico_encoders for encoders which performed better than both interrupts and polling.
- My SE buddies who helped come up with a solution for the encoder rollover edge case scenario.
- https://github.com/Drewol/rp2040-gamecon for usb gamepad descriptor info.
- https://github.com/veroxzik/arduino-konami-spoof for konami spoof usb descriptor info.
- https://github.com/veroxzik/roxy-firmware for nkro descriptor and logic info.
- KyubiFox for bringing clkdiv to my attention for encoder debouncing
- 4yn for turbocharger lighting
- SushiRemover for alternate debounce mode
