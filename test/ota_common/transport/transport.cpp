// Run from the repository root: c++ -std=c++17 -Itest/ota_common/transport test/ota_common/transport/transport.cpp -o
// .pio/transport && .pio/transport
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#define ESP_LOGE(...)
#define ESP_LOGI(...)
#define ESP_LOGV(...)
#define ESP_LOGW(...)
#define NANOPBCOMM_BLE_CLIENT_TRANSPORT_H
#define NANOPBCOMM_UART_TRANSPORT_H
static uint32_t nowMs;
uint32_t millis() { return nowMs; }
void delay(uint32_t ms) { nowMs += ms; }
int os_msys_num_free() { return 10; }
using esp_err_t = int;
using esp_ota_handle_t = int;
struct esp_partition_t {
    size_t size = 65536;
};
constexpr int ESP_OK = 0, OTA_WITH_SEQUENTIAL_WRITES = 0, pdPASS = 1, pdTRUE = 1;
const esp_partition_t *esp_ota_get_next_update_partition(void *) {
    static esp_partition_t part;
    return &part;
}
int esp_ota_begin(const esp_partition_t *, int, int *handle) {
    *handle = 1;
    return 0;
}
int esp_ota_write(int, const void *, size_t) { return 0; }
int esp_ota_end(int) { return 0; }
int esp_ota_set_boot_partition(const esp_partition_t *) { return 0; }
static int aborts;
void esp_ota_abort(int) { ++aborts; }
void esp_restart() { assert(false); }
int xTaskCreate(...) { return 0; }
void vTaskDelete(void *) {}
#define pdMS_TO_TICKS(ms) (ms)
#define vTaskDelay delay
using TickType_t = uint32_t;
#define xTaskGetTickCount millis
namespace NIMBLE_PROPERTY {
enum { WRITE = 1, WRITE_NR = 2, NOTIFY = 4 };
}
struct NimBLECharacteristic;
struct NimBLECharacteristicCallbacks {
    virtual void onWrite(NimBLECharacteristic *) = 0;
};
struct NimBLECharacteristic {
    NimBLECharacteristicCallbacks *cb;
    std::string value;
    void setCallbacks(NimBLECharacteristicCallbacks *c) { cb = c; }
    std::string getValue() { return value; }
    void setValue(const uint8_t *, size_t) {}
    void notify() {}
    void write(std::initializer_list<uint8_t> bytes) {
        value.assign(bytes.begin(), bytes.end());
        cb->onWrite(this);
    }
};
struct NimBLEService {
    NimBLECharacteristic rx, tx;
    NimBLECharacteristic *createCharacteristic(const char *, int flags) { return flags == 4 ? &tx : &rx; }
    void start() {}
};
struct NimBLEServer {
    NimBLEService service;
    NimBLEService *createService(const char *) { return &service; }
    int getConnectedCount() { return 0; }
};
using NimBLEUUID = std::string;
struct NimBLERemoteCharacteristic {
    std::function<void(NimBLERemoteCharacteristic *, uint8_t *, size_t, bool)> cb;
    bool canNotify() { return true; }
    bool subscribe(bool, decltype(cb) fn) {
        cb = fn;
        return true;
    }
    bool reject = false;
    void emit(uint8_t code) {
        uint8_t data[] = {code, 1};
        cb(this, data, 2, true);
    }
    bool writeValue(uint8_t *data, size_t, bool) {
        if (*data == 0xFD)
            emit(0xAA);
        if (*data == 0xFC) {
            emit(0xF1);
            if (reject)
                emit(0x0F);
            emit(0xF2);
        }
        return true;
    }
};
struct NimBLERemoteService {
    NimBLERemoteCharacteristic ch;
    auto getCharacteristic(NimBLEUUID) { return &ch; }
};
struct NimBLEClient {
    NimBLERemoteService svc;
    auto getService(NimBLEUUID) { return &svc; }
    bool isConnected() { return true; }
    int getMTU() { return 247; }
};
struct BleClientTransport {
    NimBLEClient client;
    auto getNativeClient() { return &client; }
};
#include "../../../lib/NanoPbComm/src/ble/BleOtaReceiver.cpp"
#include "../../../lib/NanoPbComm/src/ble/BleOtaSender.cpp"
#include "../../../lib/NanoPbComm/src/uart/UartOta.h"
struct Queue : std::vector<uint8_t> {
    size_t itemSize;
};
using QueueHandle_t = Queue *;
auto xQueueCreate(int, size_t size) {
    auto q = new Queue;
    q->itemSize = size;
    return q;
}
void vQueueDelete(QueueHandle_t q) { delete q; }
void xQueueReset(QueueHandle_t q) { q->clear(); }
void xQueueSend(QueueHandle_t q, void *data, int) {
    auto p = static_cast<uint8_t *>(data);
    q->assign(p, p + q->itemSize);
}
bool xQueueReceive(QueueHandle_t q, void *out, TickType_t ticks) {
    if (q->empty()) {
        delay(ticks);
        return false;
    }
    memcpy(out, q->data(), q->size());
    q->clear();
    return true;
}
struct UartTransport {
    static constexpr int CHANNEL_OTA = 1;
    std::function<void(const uint8_t *, size_t)> cb;
    void onChannelData(int, decltype(cb) fn) { cb = fn; }
    bool isConnected() { return true; }
    int ends = 0;
    uint32_t verifiedAt = 0;
    bool sendOn(int, const uint8_t *data, size_t) {
        using namespace gm_uart_ota;
        if (*data == CMD_END) {
            ++ends;
            if (nowMs < verifiedAt || ends == 1 || nowMs - verifiedAt >= REBOOT_DELAY_MS)
                return true;
        }
        uint8_t reply[RESPONSE_LEN] = {static_cast<uint8_t>(*data | RESPONSE_FLAG), STATUS_OK, 1};
        cb(reply, sizeof(reply));
        return true;
    }
};
#include "../../../lib/NanoPbComm/src/uart/UartOtaSender.cpp"
int main() {
    NimBLEServer server;
    BleOtaReceiver receiver;
    assert(receiver.begin(&server));
    auto &rx = server.service.rx;
    rx.write({0xFE, 0, 0, 0, 1});
    rx.write({0xFF, 0, 1, 0, 120});
    receiver.onDisconnect();
    assert(!receiver.isUpdating() && aborts == 0);
    rx.write({0xFD});
    assert(!receiver.isUpdating());
    rx.write({0xFE, 0, 0, 0, 1});
    rx.write({0xFF, 0, 1, 0, 120});
    rx.write({0xFD});
    assert(receiver.isUpdating());
    receiver.onDisconnect();
    assert(!receiver.isUpdating() && aborts == 1);
    auto read = [](uint32_t, uint8_t *out, size_t len) {
        *out = 1;
        return len;
    };
    auto progress = [](uint32_t, uint32_t) {};
    uint8_t md5[16]{};
    BleClientTransport ble;
    BleOtaSender sender(ble);
    ble.client.svc.ch.reject = true;
    assert(!sender.run(1, md5, read, progress));
    ble.client.svc.ch.reject = false;
    assert(sender.run(1, md5, read, progress));
    UartTransport uart;
    UartOtaSender serial(uart);
    serial.begin();
    assert(serial.run(1, md5, read, progress) && uart.ends == 2);
    uart.verifiedAt = nowMs + 10000;
    assert(serial.run(1, md5, read, progress));
}
