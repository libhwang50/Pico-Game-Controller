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
- turntable spin RGB mode - a highlight follows the actual turntable angle and *paints* the strip: every LED it passes keeps the colour it was painted with and then fades by itself, so the trail is longer the faster you turn (no tail length to set) and turning back never disturbs paint that is already fading. Tuned by WS2812B_SPIN_PIXEL_FADE_OUT_US (how long paint lasts, i.e. the trail), WS2812B_SPIN_PIXEL_FADE_IN_US (how softly it comes up) and WS2812B_SPIN_HEAD_SIZE (highlight width); brightness follows rotation speed, dark below WS2812B_SPIN_MIN_RPS and full at WS2812B_SPIN_FULL_RPS. Colours by WS2812B_SPIN_COLOR_MODE: 0 = hue cycling with the knob (the trail records every hue it passed through), 1 = single colour, 2 = highlight colour ageing into WS2812B_SPIN_COLOR_TAIL, 3 = WS2812B_SPIN_PALETTE ramp around the ring. WS2812B_SPIN_RENDER_MODE 1 selects the older procedural tail instead, drawn from the highlight every frame (WS2812B_SPIN_TAIL_MIN..MAX, WS2812B_SPIN_REVERSE_DEG, WS2812B_SPIN_DIR_SWITCH_US); meant for strips mounted in the turntable

- lighting settings from the connected machine - master brightness, fades, colours and every turntable spin knob can be read and changed over USB (tools/picogc-light-config.py) and kept in the last flash sector, while the joystick/keyboard/LED reports that arcade simulators use stay untouched
- the controller remembers which RGB mode you last chose (colour cycle, turbocharger or turntable spin), so you only have to hold a switch once

TODO:

- Store last mode in flash memory https://www.raspberrypi.org/forums/viewtopic.php?t=305570 - done, along with the lighting settings
- store configuration settings in a text file? consider implementing littlefs https://github.com/littlefs-project/littlefs https://www.raspberrypi.org/forums/viewtopic.php?t=313009 https://www.raspberrypi.org/forums/viewtopic.php?p=1894014#p1894014 - the lighting settings now live in a raw flash sector instead, see src/settings

How to Use:

- For basic flashing, see README in build_uf2
- Otherwise, setup the C++ environment for the Pi Pico as per https://datasheets.raspberrypi.org/pico/getting-started-with-pico.pdf
- Build pico-examples directory once to ensure all the tinyusb and other libraries are there. You might have to move the pico-sdk folder into pico-examples/build for it to play nice.
- Move pico-sdk back outside to the same level directory as Pico-Game-Controller.
- Open Pico-Game-Controller in VSCode(assuming this is setup for the Pi Pico) and see if everything builds.
- Tweakable parameters are in controller_config.h
- LED lighting: LED_BRIGHTNESS / WS2812B_BRIGHTNESS are 0-255 master dimmers (0 turns the LEDs off). LED_PWM_FREQ_HZ sets the button-LED PWM frequency (~120Hz-490kHz is reachable, 8000 default, 0 disables PWM and keeps plain on/off). LED_FADE_IN_US / LED_FADE_OUT_US are fade durations in microseconds (0 = instant); fades apply to the switch-driven fallback and to HID LED reports alike. On RP2040 every GPIO 0-29 has a PWM function, so all LED pins dim; two LEDs sharing a PWM slice (e.g. GPIO 14/15) share frequency and resolution.
- Changing the lighting without rebuilding: every LED/strip value in controller_config.h is a default, and the controller keeps a copy that can be changed while it runs. `python3 tools/picogc-light-config.py get` reads what it is currently using, and `set name=value ... --save` changes it and writes it to the last flash sector so it survives an unplug (without `--save` nothing is written, so you can try values out freely). For example:
  ```
  python3 tools/picogc-light-config.py set strip-brightness=120
  python3 tools/picogc-light-config.py set spin-pixel-fade-out-ms=250 spin-min-rps=0.4 --save
  python3 tools/picogc-light-config.py set colour-mode=gradient colour-head=ffc800 colour-tail=0064ff --save
  python3 tools/picogc-light-config.py set palette=ff6600,00ff88,3366ff --save
  python3 tools/picogc-light-config.py set rgb-mode=spin --save
  python3 tools/picogc-light-config.py defaults
  ```
  It needs `pip install hidapi`, and the controller identifies as 1ccf:8048. On Linux that also needs permission to talk to the device: the hidapi wheels on PyPI use libusb, so a udev rule for `/dev/hidraw` alone is not enough - `tools/99-pico-iidx-controller.rules` covers both nodes. Times are in milliseconds, speeds in rev/s, colours as 0xRRGGBB, and the palette holds up to 5 colours. The protocol is a 63 byte HID report (report ID 5) on the interface the device already has, described in src/settings/settings.h; it is deliberately not GP2040-CE compatible, since that Config Tool only knows GP2040-CE's own settings. What stays compile time: GPIO maps, LED/switch/encoder counts, the button-LED PWM frequency, encoder debouncing and mouse sensitivity, and update mode.
- RGB modes: the controller remembers the last one, so you pick it once. WS2812B_DEFAULT_MODE is what a controller uses before it has ever chosen (0 = colour cycle, 1 = turbocharger, 2 = turntable spin); holding the 2nd button while plugging in chooses turbocharger, holding switch WS2812B_SPIN_SW_IDX (default 2, the 3rd button) chooses turntable spin, and either choice is then stored in flash and comes back on the next boot without holding anything. `set rgb-mode=cycle|turbo|spin --save` does the same from the connected machine, and `set rgb-mode=...` without `--save` changes it just for this session - the strip switches effect straight away, no replug. `defaults` returns everything, including the mode, to what the firmware was compiled with. Turning the strip off stays a hardware thing: hold the 9th button (gpio 20) while plugging in, which leaves the second core unused. A record saved by an older firmware is ignored after an update, so the controller starts from its compiled defaults again.
- Turntable spin rendering: the default (WS2812B_SPIN_RENDER_MODE 0) paints the strip. The highlight is WS2812B_SPIN_HEAD_SIZE LEDs wide and lays colour plus brightness wherever it is; each LED then fades on its own over WS2812B_SPIN_PIXEL_FADE_OUT_US unless the highlight comes over it again. That is what makes the trail: at 2 rev/s on a 46 LED strip the highlight moves 92 LEDs per second, so 120 ms of fading paint gives a ~11 LED trail and a slow 0.5 rev/s turn gives ~3 - raising PIXEL_FADE_OUT_US lengthens every trail proportionally, and there is no tail length to configure. PIXEL_FADE_IN_US controls how softly paint comes up; it also lags the bright part of the trail behind the knob by that time (at 80 ms and 2 rev/s the peak sits ~7 LEDs behind the leading edge), so lower it if you want the brightness right under the knob. Below WS2812B_SPIN_MIN_RPS nothing is painted, WS2812B_SPIN_FULL_RPS is the speed that paints at full brightness, and WS2812B_SPIN_SPEED_SMOOTH_US is how long the speed is averaged over (raise it if slow turning still pulses, lower it if it feels sluggish). Colours are chosen with WS2812B_SPIN_COLOR_MODE: 0 = one hue that cycles with the knob (locked per LED, so the trail is a rainbow of the turn positions it passed), 1 = single colour WS2812B_SPIN_COLOR as 0xRRGGBB, 2 = WS2812B_SPIN_COLOR_HEAD at the highlight ageing into WS2812B_SPIN_COLOR_TAIL as the paint fades, 3 = a WS2812B_SPIN_PALETTE ramp of WS2812B_SPIN_PALETTE_SIZE colours around the ring that drifts as you turn. Only brightness varies with speed, so a solid colour still fades and follows the knob exactly like the others.
- The older renderer, WS2812B_SPIN_RENDER_MODE 1, draws a procedural tail from the highlight position and direction every frame instead: its length is WS2812B_SPIN_TAIL_MIN..MAX, it only changes side after WS2812B_SPIN_REVERSE_DEG of back-turning and crossfades over WS2812B_SPIN_DIR_SWITCH_US with the side being left behind fading out in place, and the whole strip shares one brightness envelope (WS2812B_SPIN_FADE_IN_US / WS2812B_SPIN_FADE_OUT_US). PIXEL_FADE_IN_US / PIXEL_FADE_OUT_US there limit how fast an LED follows that moving profile. Set WS2812B_SPIN_REVERSE_DEG and WS2812B_SPIN_DIR_SWITCH_US to 0 for the original behaviour where the tail flipped instantly on any reversal.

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
