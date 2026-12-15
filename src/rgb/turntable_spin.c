/**
 * Turntable spin effect
 *
 * For a WS2812B strip mounted in the turntable: a highlight follows the actual
 * turntable angle, brightens with rotation speed, and leaves a trail behind it.
 *
 * Two renderers, picked by WS2812B_SPIN_RENDER_MODE:
 *
 * 0 (painted trail, recommended): the highlight lays paint as it moves. Each LED
 *   keeps the colour it was painted with and fades on its own over
 *   WS2812B_SPIN_PIXEL_FADE_OUT_US, until the highlight comes over it again.
 *   There is no tail geometry at all, so nothing can snap:
 *   - the trail is longer the faster the turntable turns, because the highlight
 *     travels further while the paint fades (no tail length to tune)
 *   - turning back simply paints the other way; paint that is already on the
 *     strip keeps fading exactly where it is
 *   - WS2812B_SPIN_HEAD_SIZE is the width of the highlight,
 *     WS2812B_SPIN_PIXEL_FADE_IN_US how softly a painted LED comes up
 * 1 (procedural tail): the tail is drawn from the current highlight position and
 *   direction every frame. WS2812B_SPIN_TAIL_MIN..MAX set its length,
 *   WS2812B_SPIN_REVERSE_DEG is the minimum turn distance before it may change
 *   side, and it crossfades over WS2812B_SPIN_DIR_SWITCH_US with the side being
 *   left behind fading out in place.
 *
 * Shared behaviour:
 * - a brightness envelope fades up to the level matching the turntable speed
 *   (WS2812B_SPIN_FADE_IN_US) and down when it stops (WS2812B_SPIN_FADE_OUT_US,
 *   procedural mode only - in the painted mode each LED fades by itself)
 * - rotation speed is measured from a low-pass filtered velocity
 *   (WS2812B_SPIN_SPEED_SMOOTH_US) instead of one frame's encoder steps, so
 *   quantisation of a few ticks per frame cannot pulse the lights
 * - WS2812B_SPIN_MIN_RPS is a deadzone: below that net rotation nothing lights,
 *   and WS2812B_SPIN_FULL_RPS is the speed that reaches full brightness
 *
 * Colours follow WS2812B_SPIN_COLOR_MODE: one hue that cycles as the turntable
 * turns, a single fixed colour, a gradient from the highlight to the end of the
 * trail, or a palette ramp around the ring. In the painted mode the colour is
 * locked in when the highlight passes, so the trail itself becomes a record of
 * the colours it passed through. Brightness and timing behave the same in every
 * colour mode.
 *
 * Everything is timed against the real elapsed time, so durations in
 * microseconds stay correct regardless of the core1 loop timing.
 **/

#if WS2812B_SPIN_ENC_IDX >= ENC_GPIO_SIZE
#error "WS2812B_SPIN_ENC_IDX must be a valid index into ENC_GPIO"
#endif

#if WS2812B_SPIN_RENDER_MODE != 0 && WS2812B_SPIN_RENDER_MODE != 1
#error "WS2812B_SPIN_RENDER_MODE must be 0 (painted trail) or 1 (procedural tail)"
#endif

uint32_t spin_prev_enc_val[ENC_GPIO_SIZE];
int32_t spin_enc_ticks[ENC_GPIO_SIZE]; // accumulated rotation in quadrature ticks
int32_t spin_hue_ticks[ENC_GPIO_SIZE]; // rotation used for the hue, wrapped per turn
float spin_velocity[ENC_GPIO_SIZE];    // low-pass filtered speed, ticks per second
float spin_level[ENC_GPIO_SIZE];       // brightness envelope, 0.0 - 1.0
int32_t spin_dir[ENC_GPIO_SIZE] = {1};       // direction the tail currently follows
int32_t spin_dir_from[ENC_GPIO_SIZE] = {1};  // direction being faded out
int32_t spin_back_ticks[ENC_GPIO_SIZE];      // movement against spin_dir, in ticks
uint64_t spin_dir_switch_start[ENC_GPIO_SIZE];
float spin_switch_head[ENC_GPIO_SIZE]; // highlight position when the tail changed side
float spin_switch_tail[ENC_GPIO_SIZE]; // tail length at that moment
uint64_t spin_last_time;
#if WS2812B_SPIN_RENDER_MODE == 1
static float spin_pixel[WS2812B_LED_SIZE]; // per strip LED, smoothed profile value
#else
static float paint_target[WS2812B_LED_SIZE]; // paint laid down, evaporating
static float paint_peak[WS2812B_LED_SIZE];   // how bright that paint was when laid
static float paint_now[WS2812B_LED_SIZE];    // what the strip is showing
static RGB_t paint_rgb[WS2812B_LED_SIZE];    // colour locked in when painted
static RGB_t paint_rgb_end[WS2812B_LED_SIZE]; // colour the paint fades towards
#endif

static float spin_clamp(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

/** Wrap into [0, mod) **/
static float spin_wrap(float v, float mod) {
  while (v < 0) v += mod;
  while (v >= mod) v -= mod;
  return v;
}

/** Wrap into [-mod/2, mod/2) **/
static float spin_wrap_signed(float v, float mod) {
  return spin_wrap(v + mod / 2, mod) - mod / 2;
}

static float spin_abs(float v) { return v < 0.0f ? -v : v; }

/** First order low-pass step towards target over dt; tau 0 = instant **/
static float spin_follow(float current, float target, float dt_s, uint32_t tau_us) {
  if (tau_us == 0) {
    return target;
  }
  return current + (target - current) * (dt_s / (tau_us / 1000000.0f + dt_s));
}

/** How far the brightness envelope may move in one frame; 0 = no limit **/
static float spin_ramp_step(uint32_t fade_us, float dt_s) {
  if (fade_us == 0) {
    return 1.0f;
  }
  return dt_s * 1000000.0f / (float)fade_us;
}

/** Tail length for a brightness level **/
static float spin_tail_length(float level) {
  const float tail = (float)WS2812B_SPIN_TAIL_MIN +
                     ((float)WS2812B_SPIN_TAIL_MAX -
                      (float)WS2812B_SPIN_TAIL_MIN) *
                         level;
  return tail < 1.0f ? 1.0f : tail;
}

#if WS2812B_SPIN_RENDER_MODE == 1
/** Tail profile: distance behind the head -> 1.0 at the head, 0 at its end **/
static float spin_tail_gain(float distance, float tail) {
  if (distance < 0.0f || distance > tail) {
    return 0.0f;
  }
  const float f = 1.0f - distance / tail;
  return f * f;
}
#else
/** Highlight kernel: 1.0 under the highlight, 0 at WS2812B_SPIN_HEAD_SIZE away **/
static float spin_head_gain(float distance) {
  const float size =
      WS2812B_SPIN_HEAD_SIZE < 0.25f ? 0.25f : (float)WS2812B_SPIN_HEAD_SIZE;
  if (distance >= size) {
    return 0.0f;
  }
  const float f = distance / size;
  return 1.0f - f * f;
}
#endif

static uint8_t spin_channel(uint8_t value, float strength) {
  return (uint8_t)spin_clamp((float)value * strength, 0.0f, UINT8_MAX);
}

/** Blend two colours **/
static RGB_t spin_mix(RGB_t from, RGB_t to, float t) {
  return (RGB_t){
      .r = (uint8_t)((float)from.r + (float)(to.r - from.r) * t),
      .g = (uint8_t)((float)from.g + (float)(to.g - from.g) * t),
      .b = (uint8_t)((float)from.b + (float)(to.b - from.b) * t),
  };
}

#if WS2812B_SPIN_COLOR_MODE == 3
#if WS2812B_SPIN_PALETTE_SIZE < 2
#error "WS2812B_SPIN_PALETTE_SIZE must be at least 2 for palette colour mode"
#endif
/** Sample the palette ramp at pos 0..1, wrapping back to its start **/
static RGB_t spin_palette(float pos) {
  const float scaled = spin_wrap(pos, 1.0f) * (float)WS2812B_SPIN_PALETTE_SIZE;
  const int first = (int)scaled;
  const int next = (first + 1) % WS2812B_SPIN_PALETTE_SIZE;
  return spin_mix((RGB_t){.r = WS2812B_SPIN_PALETTE[first][0],
                          .g = WS2812B_SPIN_PALETTE[first][1],
                          .b = WS2812B_SPIN_PALETTE[first][2]},
                  (RGB_t){.r = WS2812B_SPIN_PALETTE[next][0],
                          .g = WS2812B_SPIN_PALETTE[next][1],
                          .b = WS2812B_SPIN_PALETTE[next][2]},
                  scaled - (float)first);
}
#endif

/**
 * Colour of one strip LED.
 *
 * @param idx Encoder the effect follows
 * @param t   0 at the highlight, 1 at the far end of the trail
 * @param pos LED position around the ring, 0..1
 **/
static RGB_t spin_color(int idx, float t, float pos) {
#if WS2812B_SPIN_COLOR_MODE == 1
  (void)idx;
  (void)t;
  (void)pos;
  return (RGB_t){.r = (WS2812B_SPIN_COLOR >> 16) & UINT8_MAX,
                 .g = (WS2812B_SPIN_COLOR >> 8) & UINT8_MAX,
                 .b = WS2812B_SPIN_COLOR & UINT8_MAX};
#elif WS2812B_SPIN_COLOR_MODE == 2
  (void)idx;
  (void)pos;
  return spin_mix((RGB_t){.r = (WS2812B_SPIN_COLOR_HEAD >> 16) & UINT8_MAX,
                          .g = (WS2812B_SPIN_COLOR_HEAD >> 8) & UINT8_MAX,
                          .b = WS2812B_SPIN_COLOR_HEAD & UINT8_MAX},
                  (RGB_t){.r = (WS2812B_SPIN_COLOR_TAIL >> 16) & UINT8_MAX,
                          .g = (WS2812B_SPIN_COLOR_TAIL >> 8) & UINT8_MAX,
                          .b = WS2812B_SPIN_COLOR_TAIL & UINT8_MAX},
                  t);
#elif WS2812B_SPIN_COLOR_MODE == 3
  (void)t;
  return spin_palette(pos + (float)spin_hue_ticks[idx] / (float)ENC_PULSE);
#else
  // One hue for the whole strip, cycling with the turntable angle.
  (void)t;
  (void)pos;
  const uint32_t wheel = color_wheel((int)((float)spin_hue_ticks[idx] * 768.0f /
                                          (float)ENC_PULSE));
  return (RGB_t){.r = (wheel >> 8) & UINT8_MAX, .g = (wheel >> 16) & UINT8_MAX,
                 .b = wheel & UINT8_MAX};
#endif
}

void turntable_spin(uint32_t unused) {
  const int idx = WS2812B_SPIN_ENC_IDX;
  const float ring = (float)WS2812B_LED_SIZE;
#if WS2812B_SPIN_RENDER_MODE == 1
  // Minimum turn distance before the tail may change side.
  const int32_t reverse_ticks =
      (int32_t)(WS2812B_SPIN_REVERSE_DEG * (float)ENC_PULSE / 360.0f);
#endif

  uint64_t now = time_us_64();
  uint64_t dt_us = now - spin_last_time;
  spin_last_time = now;
  if (dt_us == 0) {
    return;
  }
  if (dt_us > 50000) { // first frame or a long stall: don't let anything jump
    dt_us = 50000;
  }
  float dt_s = (float)dt_us / 1000000.0f;

  for (int i = 0; i < ENC_GPIO_SIZE; i++) {
    int32_t delta = (int32_t)(enc_val[i] - spin_prev_enc_val[i]) *
                    (ENC_REV[i] ? 1 : -1);
    spin_prev_enc_val[i] = enc_val[i];

    spin_enc_ticks[i] += delta;
    spin_hue_ticks[i] = (int32_t)spin_wrap((float)(spin_hue_ticks[i] + delta),
                                           (float)ENC_PULSE);

    // Low-pass the signed velocity: a few ticks per frame cannot make the
    // lights pulse, and jitter that nets out to nothing stays dark.
    float target_velocity = (float)delta / dt_s;
    float smooth =
        dt_s / (WS2812B_SPIN_SPEED_SMOOTH_US / 1000000.0f + dt_s);
    spin_velocity[i] += (target_velocity - spin_velocity[i]) * smooth;

    // Direction only changes once the turntable has genuinely turned back.
#if WS2812B_SPIN_RENDER_MODE == 1
    if (delta != 0 && delta * spin_dir[i] > 0) {
      spin_back_ticks[i] = 0; // turning the committed way: counter-turn forgiven
    } else {
      spin_back_ticks[i] += delta;
    }
    int32_t turned_back = -spin_back_ticks[i] * spin_dir[i];
    if (delta != 0 && turned_back > 0 && turned_back >= reverse_ticks) {
      spin_dir_from[i] = spin_dir[i];
      spin_dir[i] = delta > 0 ? 1 : -1;
      spin_dir_switch_start[i] = now;
      // The old tail fades out where it is, instead of being dragged back into
      // the highlight (which would also drag its colours back to the head one).
      spin_switch_head[i] =
          spin_wrap((float)spin_enc_ticks[i] * ring / (float)ENC_PULSE, ring);
      spin_switch_tail[i] = spin_tail_length(spin_level[i]);
      spin_back_ticks[i] = 0;
    }
#endif

    // Filtered speed sets the target brightness, with a deadzone below
    // WS2812B_SPIN_MIN_RPS.
    float rps = (float)(spin_velocity[i] < 0 ? -spin_velocity[i] : spin_velocity[i]) /
                (float)ENC_PULSE;
    float target = rps >= WS2812B_SPIN_MIN_RPS
                       ? spin_clamp(rps / WS2812B_SPIN_FULL_RPS, 0.0f, 1.0f)
                       : 0.0f;

    // Slew limit the envelope: fast attack while turning, slow release once
    // stopped. Never overshoot the target, so a steady spin holds its level.
    if (target > spin_level[i]) {
      spin_level[i] = spin_clamp(target, spin_level[i],
                                 spin_level[i] +
                                     spin_ramp_step(WS2812B_SPIN_FADE_IN_US, dt_s));
    } else if (target < spin_level[i]) {
      spin_level[i] = spin_clamp(target,
                                 spin_level[i] -
                                     spin_ramp_step(WS2812B_SPIN_FADE_OUT_US, dt_s),
                                 spin_level[i]);
    }
  }

  // Highlight sits at the turntable's own angle.
  float head = spin_wrap((float)spin_enc_ticks[idx] * ring / (float)ENC_PULSE, ring);
  float level = spin_level[idx];

#if WS2812B_SPIN_RENDER_MODE == 1
  // Longer tail the faster the turntable turns (level follows the speed).
  const float tail = spin_tail_length(level);
  const float tail_old =
      spin_switch_tail[idx] > 0.0f ? spin_switch_tail[idx] : 1.0f;

  // Fade the tail from the previous side to the new one after a reversal. The
  // side being left behind keeps the position it had when the direction changed.
  bool crossed_over = spin_dir[idx] != spin_dir_from[idx];
  const float head_old = spin_switch_head[idx];
  float towards_new = 1.0f;
  if (crossed_over && WS2812B_SPIN_DIR_SWITCH_US > 0) {
    towards_new = spin_clamp((float)(now - spin_dir_switch_start[idx]) /
                                 (float)WS2812B_SPIN_DIR_SWITCH_US,
                             0.0f, 1.0f);
  }

  for (int i = 0; i < WS2812B_LED_SIZE; i++) {
    // Distance behind the head along the travel direction. While the tail is
    // fading from one side to the other, both sides are lit and blended, and
    // the gradient position has to be blended the same way - otherwise a
    // fading-out tail is re-coloured from the new side's geometry and loses its
    // gradient colours immediately.
    const float off_new =
        spin_wrap_signed((head - (float)i) * (float)spin_dir[idx], ring);
    const float w_new = spin_tail_gain(off_new, tail) * towards_new;
    float off_old = off_new;
    float w_old = 0.0f;
    if (crossed_over) {
      off_old = spin_wrap_signed((head_old - (float)i) * (float)spin_dir_from[idx],
                                 ring);
      w_old = spin_tail_gain(off_old, tail_old) * (1.0f - towards_new);
    }
    // The two weights add up to at most 1, so the profile stays in range.
    const float profile = w_new + w_old;
    float along_tail = spin_clamp(off_new / tail, 0.0f, 1.0f);
    if (w_old > 0.0f) {
      along_tail = (w_new * along_tail +
                    w_old * spin_clamp(off_old / tail_old, 0.0f, 1.0f)) / profile;
    }

    // Smooth each strip LED on its own: the profile is spatial, so without this
    // an LED steps from dark to full the moment the highlight reaches it.
    spin_pixel[i] =
        spin_follow(spin_pixel[i], profile, dt_s,
                    profile > spin_pixel[i] ? WS2812B_SPIN_PIXEL_FADE_IN_US
                                            : WS2812B_SPIN_PIXEL_FADE_OUT_US);
    float strength = spin_pixel[i] * level;

    // Gradient colours run from the highlight out to the tip of the tail.
    const RGB_t color = spin_color(idx, along_tail, (float)i / ring);
    put_pixel(urgb_u32(spin_channel(color.r, strength),
                       spin_channel(color.g, strength),
                       spin_channel(color.b, strength)));
  }
#else
  // Painted trail: the highlight sets colour and brightness wherever it is, and
  // what it left behind fades on its own. Nothing is redrawn from the highlight
  // position, so turning back cannot disturb paint that is already fading.
  const float evaporate = WS2812B_SPIN_PIXEL_FADE_OUT_US == 0
                              ? 0.0f
                              : 1.0f - dt_s / ((WS2812B_SPIN_PIXEL_FADE_OUT_US /
                                                1000000.0f) +
                                               dt_s);

  for (int i = 0; i < WS2812B_LED_SIZE; i++) {
    paint_target[i] *= evaporate;

    // Fresh paint wins over older, fainter paint, and brings its own colour.
    const float distance = spin_abs(spin_wrap_signed(head - (float)i, ring));
    const float fresh = spin_head_gain(distance) * level;
    if (fresh > paint_target[i]) {
      paint_target[i] = fresh;
      paint_peak[i] = fresh;
      paint_rgb[i] = spin_color(idx, 0.0f, (float)i / ring);
      paint_rgb_end[i] = spin_color(idx, 1.0f, (float)i / ring);
    }
    if (paint_target[i] < 0.002f) { // nothing left to fade
      paint_target[i] = 0.0f;
      paint_peak[i] = 0.0f;
    }

    // Rising paint comes up softly; fading paint just follows its own decay.
    paint_now[i] = spin_follow(paint_now[i], paint_target[i], dt_s,
                               paint_target[i] > paint_now[i]
                                   ? WS2812B_SPIN_PIXEL_FADE_IN_US
                                   : 0);

    // Paint drifts from the highlight colour towards the far end of the trail as
    // it ages. Colour modes without a gradient return the same colour at both
    // ends, so their paint simply keeps the colour it was painted with.
    const float age = paint_peak[i] > 0.0f
                          ? spin_clamp(1.0f - paint_target[i] / paint_peak[i],
                                       0.0f, 1.0f)
                          : 0.0f;
    const RGB_t color = spin_mix(paint_rgb[i], paint_rgb_end[i], age);
    put_pixel(urgb_u32(spin_channel(color.r, paint_now[i]),
                       spin_channel(color.g, paint_now[i]),
                       spin_channel(color.b, paint_now[i])));
  }
#endif
}
