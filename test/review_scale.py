"""Run the production loop and snapshot handoff with no BLE hardware."""
from pathlib import Path
import subprocess
import tempfile

source = Path('src/display/plugins/BLEScalePlugin.cpp').read_text()
code = r'''
#include <cassert>
#include <thread>
#include <mutex>
#include <atomic>
#include <memory>
#include <display/core/Plugin.h>
#define private public
#include <display/plugins/BLEScalePlugin.h>
#undef private
#define ESP_LOGI(...)
unsigned long millis(){return 100;}
void delay(int){}
struct Controller {
    Controller& getSettings(){return *this;}
    std::string getSavedScale(){return "id";}
    std::string getSavedScaleName(){return "name";}
    void setSavedScale(const char*){}
    void setSavedScaleName(const char*){}
};
BLEScalePlugin::BLEScalePlugin() = default;
BLEScalePlugin::~BLEScalePlugin() = default;
void BLEScalePlugin::setup(Controller*,PluginManager*){}
void BLEScalePlugin::selectScale(const std::string&){}
void BLEScalePlugin::onProcessStart() const {}
void BLEScalePlugin::update(){}
void BLEScalePlugin::establishConnection(){}
void BLEScalePlugin::emitScanComplete(){}
'''
for start, end in [('loop', 'update'), ('scan', 'emitScanComplete'), ('disconnect', 'onProcessStart')]:
    code += source[source.index('void BLEScalePlugin::'+start+'('):source.index('void BLEScalePlugin::'+end+'(')]
code += r'''
int main(){
    BLEScalePlugin p;
    Controller c;
    p.controller=&c;
    for(int i=0;i<20;i++) p.loop(); // scanner allocation failed
    p.scanner.reset(new RemoteScalesScanner);
    std::thread reader([&]{for(int i=0;i<100000;i++){
        auto s=p.getStatus();
        assert(s.connected == (s.uuid=="id"));
        assert(s.connected == (s.name=="scale"));
    }});
    for(int i=0;i<10000;i++){
        p.scale.reset(new RemoteScales);
        p.publishStatus();
        if(i%2) p.forget(); else p.shutdownPending=true;
        p.loop();
        assert(!p.isConnected());
    }
    reader.join();
}
'''
with tempfile.TemporaryDirectory() as d:
    stub = Path('sim/web/remote_scales.h').read_text().replace('isConnected() { return false;', 'isConnected() { return true;')
    stub = stub.replace('getDeviceAddress() { return "";', 'getDeviceAddress() { return "id";')
    stub = stub.replace('getDeviceName() { return "";', 'getDeviceName() { return "scale";')
    Path(d,'remote_scales.h').write_text(stub.replace('  public:', '''  public:
        void disconnect(){} void shutdown(){} bool hasTimerControl(){return false;} void stopTimer(){}
        bool isScanRunning(){return false;} void initializeAsyncScan(){} void stopAsyncScan(){}'''))
    Path(d,'remote_scales_plugin_registry.h').write_text('class RemoteScalesPluginRegistry;')
    Path(d,'WString.h').write_text('#include <string>\nusing String=std::string;')
    subprocess.run(['c++','-std=c++17','-pthread','-fsanitize=address,undefined','-Isrc','-I'+d,'-xc++','-', '-o',d+'/test'],input=code,text=True,check=True)
    subprocess.run([d+'/test'],check=True)
