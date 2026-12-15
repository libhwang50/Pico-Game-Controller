/**
 * Keeping the lighting settings between boots
 *
 * The last sector of the flash is free (the firmware image is a fraction of the
 * 2MB), so it holds the settings record. The write is done by the USB core,
 * which pauses the core running the effects while the flash is busy, and only
 * when a save was asked for, so trying values out over USB cannot wear the
 * flash out.
 **/

#include "../settings/settings.h"
#include "hardware/flash.h"
#include "pico/error.h"
#include "pico/flash.h"

#define SETTINGS_MAGIC 0x4c475343u // "CGSL"
#define SETTINGS_FLASH_OFFSET (PICO_FLASH_SIZE_BYTES - 4096)
#define SETTINGS_SAVE_TIMEOUT_MS 100u

typedef struct {
  uint32_t magic;
  uint16_t version;
  uint16_t length;
  uint32_t checksum;
  settings_t values;
} settings_record_t;

static settings_record_t settings_record; // RAM copy used for the flash write
static bool settings_save_pending;

/** FNV-1a, so a half written record is never trusted **/
static uint32_t settings_checksum(const void *data, uint32_t len) {
  const uint8_t *bytes = (const uint8_t *)data;
  uint32_t hash = 0x811c9dc5u;
  for (uint32_t i = 0; i < len; i++) {
    hash ^= bytes[i];
    hash *= 0x01000193u;
  }
  return hash;
}

bool settings_load(void) {
  const settings_record_t *stored =
      (const settings_record_t *)(XIP_BASE + SETTINGS_FLASH_OFFSET);

  if (stored->magic != SETTINGS_MAGIC ||
      stored->version != SETTINGS_LAYOUT_VERSION ||
      stored->length != sizeof(settings_t)) {
    return false;
  }
  if (settings_checksum(&stored->values, sizeof(settings_t)) !=
      stored->checksum) {
    return false;
  }

  memcpy(&settings, &stored->values, sizeof(settings_t));
  settings_sanitize();
  return true;
}

/** Runs while the flash controller is busy: keep it out of flash **/
static void __not_in_flash_func(settings_write_flash)(void *unused) {
  (void)unused;
  flash_range_erase(SETTINGS_FLASH_OFFSET, 4096);
  flash_range_program(SETTINGS_FLASH_OFFSET, (const uint8_t *)&settings_record,
                      sizeof(settings_record));
}

void settings_request_save(void) { settings_save_pending = true; }

void settings_service(bool other_core_running) {
  if (!settings_save_pending) {
    return;
  }

  settings_record.magic = SETTINGS_MAGIC;
  settings_record.version = SETTINGS_LAYOUT_VERSION;
  settings_record.length = (uint16_t)sizeof(settings_t);
  settings_record.values = settings;
  settings_record.checksum =
      settings_checksum(&settings_record.values, sizeof(settings_t));

  if (!other_core_running) {
    // Nothing else is executing code out of flash (the RGB core was never
    // started), so there is nobody to pause - and pausing would wait forever.
    settings_write_flash(NULL);
    settings_save_pending = false;
    return;
  }

  // Pause the core that runs the effects. It has to be the other core that
  // called flash_safe_execute_core_init(); calling this from the core that
  // initialized itself as the pausable one does nothing at all.
  int rc = flash_safe_execute(settings_write_flash, NULL,
                             SETTINGS_SAVE_TIMEOUT_MS);
  settings_save_pending = rc != PICO_OK; // otherwise try again next time
}
