"""Simulate HomeSpan before commit and another update during controller dispatch."""
from pathlib import Path
import subprocess
import tempfile

src = Path('src/display/plugins/HomekitPlugin.cpp').read_text()
code = r'''
#include <cassert>
#include <functional>
#include <mutex>
#include <optional>
using boolean=bool;
constexpr int MODE_STANDBY=0;
struct Value {
    float old,next; bool changed;
    bool updated(){return changed;}
    template<class T> T getVal(){return old;}
    template<class T> T getNewVal(){return next;}
    void setVal(int){}
};
struct HomekitTarget {bool active; float temperature;};
struct HomekitAccessory {
    Value *targetState,*targetTemperature,*state;
    std::function<void(HomekitTarget)> callback;
    bool update();
};
struct HomekitPlugin {
    HomekitPlugin *controller=this;
    std::mutex mutex;
    std::optional<HomekitTarget> pending;
    int mode=0,calls=0;
    float temp=0;
    int getMode(){return mode;}
    void activateStandby(){mode=0;}
    void deactivateStandby(){mode=1;}
    std::function<void()> during;
    void setTargetTemp(float t){temp=t;if(++calls==1)during();}
    void loop();
    auto receiver(){return
''' + src[src.index('[this](HomekitTarget'):src.index('});',src.index('[this](HomekitTarget'))+1] + ';}};\n'
code += src[src.index('boolean HomekitAccessory::update'):src.index('void HomekitAccessory::setState')]
code += src[src.index('void HomekitPlugin::loop'):]
code += r'''
int main(){
    HomekitPlugin p;
    Value power{0,1,true}, temp{80,93.5,true}, state{};
    HomekitAccessory a{&power,&temp,&state,p.receiver()};
    p.during=[&]{power={1,0,true};temp={93.5,0,false};a.update();};
    a.update();p.loop();assert(p.mode==1 && p.temp==93.5);
    p.loop();p.loop();assert(p.mode==0 && p.temp==93.5 && p.calls==2);
}
'''
with tempfile.TemporaryDirectory() as d:
    subprocess.run(['c++','-std=c++17','-xc++','-', '-o',d+'/test'],input=code,text=True,check=True)
    subprocess.run([d+'/test'],check=True)
