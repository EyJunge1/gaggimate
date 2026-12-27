"""Count allocating schedule snapshots at 20 Hz and verify inter-tick shutdown."""
from pathlib import Path
import subprocess
import tempfile

src = Path('src/display/plugins/AutoWakeupPlugin.cpp').read_text()
code = r'''
#include <cassert>
#include <memory>
#include <vector>
#include <string>
#define ESP_LOGI(...)
using String=std::string;
constexpr int MODE_STANDBY=0, MODE_BREW=1;
unsigned long nowMs=0;
unsigned long millis(){return nowMs;}
struct AutoWakeupSchedule {
    String time="06:00", offTime="07:00";
    bool isDayEnabled(int) const{return true;}
};
int allocations = 0;
template<class T> struct CountingAllocator : std::allocator<T> {
    template<class U> struct rebind { using other = CountingAllocator<U>; };
    T *allocate(std::size_t n) {
        ++allocations;
        return std::allocator<T>::allocate(n);
    }
};
using Schedules = std::vector<AutoWakeupSchedule, CountingAllocator<AutoWakeupSchedule>>;
struct AutoWakeupPlugin {
    AutoWakeupPlugin *settings=this,*controller=this,*pluginManager=this;
    int mode=MODE_BREW;
    Schedules schedules{{}};
    String currentTime="07:00";
    bool enabled=true,active=true,switchOffPending=false;
    unsigned long lastAutoWakeupCheck=0;
    String lastCheckedTime;
    bool isAutoWakeupEnabled(){return enabled;}
    Schedules getAutoWakeupSchedules() const {return schedules;}
    bool isTimeValid(){return true;}
    int getMode(){return mode;}
    void setMode(int value){mode=value;}
    void activateStandby(){mode=0;}
    bool isActive(){return active;}
    unsigned long getLastActionAt(){return 0;}
    void trigger(const char*,const char* = nullptr,String = ""){}
    String getCurrentTimeString(){return currentTime;}
    int getCurrentDayOfWeek(){return 1;}
    void loop();void checkAutoWakeup();
'''
header = Path('src/display/plugins/AutoWakeupPlugin.h').read_text()
code += '\n'.join(line for line in header.splitlines() if 'static const unsigned long' in line)+'\n};\n'
code += src[src.index('void AutoWakeupPlugin::loop'):src.index('bool AutoWakeupPlugin::isTimeValid')]
code += r'''
int main(){
    AutoWakeupPlugin p;
    allocations = 0;
    for (nowMs = 50; nowMs <= 60000; nowMs += 50) {
        p.loop();
        assert(allocations == nowMs / 30000);
    }
    assert(p.switchOffPending);
    nowMs = 119950;
    p.active = false;
    p.loop();
    assert(p.switchOffPending && p.mode == MODE_BREW);
    nowMs = 120000;
    p.loop();
    assert(allocations == 3 && !p.switchOffPending && p.mode == MODE_STANDBY);

    p.currentTime = "06:00";
    nowMs = 150000;
    p.loop();
    assert(allocations == 4 && p.mode == MODE_BREW);
    p.switchOffPending = true;
    p.enabled = false;
    nowMs = 180000;
    p.loop();
    assert(allocations == 4 && !p.switchOffPending && p.mode == MODE_STANDBY);
}
'''
with tempfile.TemporaryDirectory() as d:
    subprocess.run(['c++','-std=c++17','-xc++','-', '-o',d+'/test'],input=code,text=True,check=True)
    subprocess.run([d+'/test'],check=True)
