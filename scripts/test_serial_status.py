"""Compile and run the firmware's serial S handler with a printf-checked host logger."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'lib/GaggiMateController/src/GaggiMateController.cpp').read_text()
start = source.index('void GaggiMateController::handleSerialCommand(')
handler = source[start:source.index('\n}', start) + 2]

stubs = r'''
#include <cstdio>
#include <memory>
#define ESP_LOGI(tag, fmt, ...) std::printf(fmt "\n", ##__VA_ARGS__)
constexpr int MALLOC_CAP_DEFAULT = 1, MALLOC_CAP_INTERNAL = 2;
size_t heap_caps_get_free_size(int) { return 100; }
size_t heap_caps_get_largest_free_block(int) { return 50; }
size_t heap_caps_get_total_size(int) { return 200; }
struct DimmedPump {
    float getPressureTarget() { return 0; }
    float getFlowTarget() { return 0; }
    float getPumpFlow() { return 0; }
    float getPowerTarget() { return 0; }
};
struct Device {
    bool getState() { return true; }
    float getSetpoint() { return 125.25f; }
    float read() { return 90; }
    float getPressure() { return 0; }
    bool isErrorState() { return false; }
    struct Sample { bool error = false; float value() const { return 90; } };
    Sample snapshot() { return {}; }
};
struct GaggiMateController {
    struct { struct { bool dualBoiler = true, pressure = false, dimming = false; } capabilites; } _config;
    std::unique_ptr<DimmedPump> pump;
    int errorCode() const { return 0; }
    Device device, *waterSense = &device, *steamTemperature = &device, *brewTemperature = &device,
           *heater = &device, *heater2 = &device, *refill = &device, *aux = &device, *pressureSensor = &device;
    void handleSerialCommand(char);
};
int main() {
    GaggiMateController controller;
    controller.handleSerialCommand('S');
    controller.waterSense = nullptr;
    controller.handleSerialCommand('S');
}
'''
with tempfile.TemporaryDirectory() as directory:
    binary = Path(directory) / 'status'
    subprocess.run(['c++', '-std=gnu++17', '-Wformat=2', '-Werror=format', '-x', 'c++', '-', '-o', binary],
                   input=stubs + handler, text=True, check=True)
    status = subprocess.check_output([binary], text=True)
    assert 'Steam Boiler Low: 1\n' in status
    assert 'Steam Boiler Low: 0\n' in status
    assert status.count('Steam Temperature: 125.25\n') == 2
