/**
 * Turntable spin effect
 *
 * For a WS2812B strip mounted in the turntable: the highlight tracks the actual
 * turntable angle, with a tail trailing behind the direction of rotation, and the
 * hue flows as the turntable turns.
 *
 * A brightness envelope gives the same fade behaviour as the button LEDs:
 * - fades up to the level matching the turntable speed (WS2812B_SPIN_FADE_IN_US)
 * - fades out to black after the turntable stops (WS2812B_SPIN_FADE_OUT_US)
 *
 * Gameplay stability (fast direction changes and slow turning do not flicker):
 * - rotation speed is measured from a low-pass filtered velocity
 *   (WS2812B_SPIN_SPEED_SMOOTH_US) instead of one frame's encoder steps, so
 *   quantisation of a few ticks per frame cannot pulse the lights
 * - WS2812B_SPIN_MIN_RPS is a deadzone: below that net rotation nothing lights
 * - the tail only changes side after the turntable has actually turned back by
 *   WS2812B_SPIN_REVERSE_DEG (minimum turn distance), and it then crossfades
 *   from the old side to the new one over WS2812B_SPIN_DIR_SWITCH_US
 * - tail length grows with rotation speed (WS2812B_SPIN_TAIL_MIN .. MAX)
 * - every strip LED is low-pass filtered on its own, so an LED the highlight
 *   sweeps into brightens over WS2812B_SPIN_PIXEL_FADE_IN_US instead of
 *   snapping on, and keeps glowing for WS2812B_SPIN_PIXEL_FADE_OUT_US after the
 *   highlight has moved past it
 *
 * Everything is timed against the real elapsed time, so durations in
 * microseconds stay correct regardless of the core1 loop timing.
 **/

#if WS2812B_SPIN_ENC_IDX >= ENC_GPIO_SIZE
#error "WS2812B_SPIN_ENC_IDX must be a valid index into ENC_GPIO"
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
uint64_t spin_last_time;
static float spin_pixel[WS2812B_LED_SIZE]; // per strip LED, smoothed profile value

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

/** First order low-pass step towards target over dt; tau 0 = instant **/
static float spin_follow(float current, float target, float dt_s, uint32_t tau_us) {
  if (tau_us == 0) {
    return target;
  }
  return current + (target - current) * (dt_s / (tau_us / 1000000.0f + dt_s));
}

/** Tail profile: distance behind the head -> 1.0 at the head, 0 at its end **/
static float spin_tail_gain(float distance, float tail) {
  if (distance < 0.0f || distance > tail) {
    return 0.0f;
  }
  const float f = 1.0f - distance / tail;
  return f * f;
}

static uint8_t spin_channel(uint8_t value, float strength) {
  return (uint8_t)spin_clamp((float)value * strength, 0.0f, UINT8_MAX);
}

void turntable_spin(uint32_t unused) {
  const int idx = WS2812B_SPIN_ENC_IDX;
  const float ring = (float)WS2812B_LED_SIZE;
  // Minimum turn distance before the tail may change side.
  const int32_t reverse_ticks =
      (int32_t)(WS2812B_SPIN_REVERSE_DEG * (float)ENC_PULSE / 360.0f);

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
      spin_back_ticks[i] = 0;
    }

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
      float max = spin_level[i] + dt_s * 1000000.0f / WS2812B_SPIN_FADE_IN_US;
      spin_level[i] = spin_clamp(target, spin_level[i], max);
    } else if (target < spin_level[i]) {
      float min = spin_level[i] - dt_s * 1000000.0f / WS2812B_SPIN_FADE_OUT_US;
      spin_level[i] = spin_clamp(target, min, spin_level[i]);
    }
  }

  // Highlight sits at the turntable's own angle; hue cycles once per turn.
  float head = spin_wrap((float)spin_enc_ticks[idx] * ring / (float)ENC_PULSE, ring);
  uint32_t color = color_wheel((int)((float)spin_hue_ticks[idx] * 768.0f /
                                    (float)ENC_PULSE));
  uint8_t r = (color >> 8) & UINT8_MAX;
  uint8_t g = (color >> 16) & UINT8_MAX;
  uint8_t b = color & UINT8_MAX;
  float level = spin_level[idx];

  // Longer tail the faster the turntable turns (level follows the speed).
  float tail = (float)WS2812B_SPIN_TAIL_MIN +
               ((float)WS2812B_SPIN_TAIL_MAX - (float)WS2812B_SPIN_TAIL_MIN) *
                   level;
  if (tail < 1.0f) {
    tail = 1.0f;
  }

  // Fade the tail from the previous side to the new one after a reversal.
  bool crossed_over = spin_dir[idx] != spin_dir_from[idx];
  float towards_new = 1.0f;
  if (crossed_over && WS2812B_SPIN_DIR_SWITCH_US > 0) {
    towards_new = spin_clamp((float)(now - spin_dir_switch_start[idx]) /
                                 (float)WS2812B_SPIN_DIR_SWITCH_US,
                             0.0f, 1.0f);
  }

  for (int i = 0; i < WS2812B_LED_SIZE; i++) {
    // Distance behind the head along the travel direction.
    float profile =
        spin_tail_gain(
            spin_wrap_signed((head - (float)i) * (float)spin_dir[idx], ring),
            tail) *
        towards_new;
    if (crossed_over) {
      profile +=
          spin_tail_gain(
              spin_wrap_signed((head - (float)i) * (float)spin_dir_from[idx],
                               ring),
              tail) *
          (1.0f - towards_new);
    }
    if (profile > 0.0f) {
      profile = spin_clamp(profile, 0.0f, 1.0f);
    }

    // Smooth each strip LED on its own: the profile is spatial, so without this
    // an LED steps from dark to full the moment the highlight reaches it.
    spin_pixel[i] =
        spin_follow(spin_pixel[i], profile, dt_s,
                    profile > spin_pixel[i] ? WS2812B_SPIN_PIXEL_FADE_IN_US
                                            : WS2812B_SPIN_PIXEL_FADE_OUT_US);
    float strength = spin_pixel[i] * level;

    put_pixel(urgb_u32(spin_channel(r, strength), spin_channel(g, strength),
                       spin_channel(b, strength)));
  }
}
