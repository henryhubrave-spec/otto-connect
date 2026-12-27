#pragma once

// First boot in an empty standby slot. A rollback-aware ESP-IDF bootloader
// only confirms this trial after USB is mounted and peripherals are ready.
#if !defined(OTTO_WIFI) && !defined(OTTO_HOST_TEST)
#include <esp_ota_ops.h>
extern "C" bool verifyRollbackLater(void) { return true; }

inline void checkStartup(bool ready, uint32_t now) {
    static bool done = false;
    static uint32_t goodSince = 0;
    if (done) return;
    if (!ready) { goodSince = 0; return; }
    if (goodSince == 0) { goodSince = now; return; }
    if (now - goodSince < 1200) return;
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) {
        done = true;
        return;
    }
    done = esp_ota_mark_app_valid_cancel_rollback() == ESP_OK;
    goodSince = now;
}
#else
inline void checkStartup(bool, uint32_t) {}
#endif
