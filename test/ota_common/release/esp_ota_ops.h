#pragma once
#include <cassert>
using esp_ota_handle_t = int;
struct esp_partition_t {
    const char *label;
};
constexpr int OTA_WITH_SEQUENTIAL_WRITES = 0;
inline const esp_partition_t *esp_ota_get_next_update_partition(void *) {
    assert(false);
    return nullptr;
}
inline void esp_ota_abort(int) {}
inline int esp_ota_begin(...) { return 1; }
inline int esp_ota_write(...) { return 1; }
inline int esp_ota_end(...) { return 1; }
inline int esp_ota_set_boot_partition(...) { return 1; }
