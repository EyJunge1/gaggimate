"""Interleave competing requests inside dispatch, before test is set."""
from pathlib import Path
import subprocess
import tempfile

src = Path('src/display/plugins/SetupWizardPlugin.cpp').read_text()
code = r'''
#include <cassert>
#include <atomic>
#include <memory>
#include <algorithm>
#define private public
#include <display/plugins/SetupWizardPlugin.h>
#undef private
struct Controller {void activateStandby(){} void setBrewHeaterTestActive(bool){}};
int millis(){return 0;}
constexpr int SCAN_TIMEOUT_MS=1;
void SetupWizardPlugin::setup(Controller*,PluginManager*){}
void SetupWizardPlugin::startHeaterTest(){
    assert(!reserve(Job::PRESSURE) && !reserve(Job::SCAN));test=Test::HEATER;
}
void SetupWizardPlugin::startPressureTest(){assert(!reserve(Job::SCAN));releaseTest();}
void SetupWizardPlugin::startScan(){assert(!reserve(Job::HEATER));scan=Scan::RUNNING;}
void SetupWizardPlugin::publishScan(bool){scan=Scan::IDLE;job=Job::IDLE;}
void SetupWizardPlugin::publish(const char*,const char*){}
void SetupWizardPlugin::loopHeater(unsigned long){}
void SetupWizardPlugin::loopPressure(unsigned long){}
''' + src[src.index('void SetupWizardPlugin::loop()'):src.index('float SetupWizardPlugin::heaterTemp')]
code += r'''
int main(){
    SetupWizardPlugin p;Controller c;p.controller=&c;
    using J=SetupWizardPlugin::Job;
    assert(p.reserve(J::HEATER));p.loop();assert(!p.reserve(J::SCAN));
    p.abortRequested=true;p.loop();assert(p.reserve(J::PRESSURE));p.loop();
    assert(p.reserve(J::SCAN));p.loop();assert(!p.reserve(J::HEATER));
    p.scanDone=true;p.loop();assert(p.reserve(J::HEATER));
}
'''
with tempfile.TemporaryDirectory() as d:
    subprocess.run(['c++','-std=c++17','-Isrc','-xc++','-', '-o',d+'/test'],input=code,text=True,check=True)
    subprocess.run([d+'/test'],check=True)
