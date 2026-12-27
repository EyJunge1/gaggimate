"""Exercise consecutive shots, delayed history and ID zero."""
from pathlib import Path
import subprocess
import tempfile

src = Path('src/display/plugins/mahlkonig/MahlkonigPlugin.cpp').read_text()
code = r'''
#include <cassert>
#include <cmath>
#include <mutex>
#include <cstdint>
#define ESP_LOGI(...)
unsigned long millis(){return 100;}
constexpr int GRINDER_START_WINDOW_MS=500;
struct ShotIndexEntry {uint32_t id; int volume;};
struct History {ShotIndexEntry row{};int readRecentEntries(ShotIndexEntry *e,int){*e=row;return 1;}} ShotHistory;
struct Event {int id; int getInt(const char*){return id;}};
struct MahlkonigPlugin {
    enum class Phase {IDLE,BREWING,SETTLING,FINISHING};Phase phase=Phase::IDLE;
    std::mutex mutex;
    uint32_t expectedShotId=0,index=0,startRequestedAt=0,phaseSince,brewStartedAt,extractionMs;
    bool historySaved=false,shotIsGrinderStarted;
    float lastScaleWeight=0,shotWeight,recipeWeight=36;
    MahlkonigPlugin *controller=this;
    auto& getSettings(){return *this;}
    int getHistoryIndex(){return index;}
    void finishShot(unsigned long);
    void saved(Event event){
''' + src.split('"evt:history-shot-saved"')[1].split('{',1)[1].split('});')[0] + '''}
    void start(){
''' + src.split('    if (utility)\n        return;')[1].split('void MahlkonigPlugin::onBrewEnd')[0] + '};\n'
code += next(line for line in src.splitlines() if line.startswith('bool isUsable'))+'\n'
code += src[src.index('void MahlkonigPlugin::finishShot'):src.index('void MahlkonigPlugin::startRequestedBrew')]
code += r'''
int main(){
    MahlkonigPlugin p;
    p.start();p.lastScaleWeight=36;p.finishShot(1);assert(p.shotWeight==36);
    p.index=1;p.start();p.saved({0});assert(!p.historySaved);p.finishShot(2);assert(p.shotWeight==0);
    p.index=0;p.start();p.saved({0});ShotHistory.row={0,355};p.finishShot(3);assert(p.shotWeight==35.5);
    p.index=2;p.start();p.saved({2});p.finishShot(4);assert(p.shotWeight==0);
}
'''
with tempfile.TemporaryDirectory() as d:
    subprocess.run(['c++','-std=c++17','-xc++','-', '-o',d+'/test'],input=code,text=True,check=True)
    subprocess.run([d+'/test'],check=True)
