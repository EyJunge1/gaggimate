"""Exercise DefaultUI's profile task and navigation with a gated fake SD read."""
from pathlib import Path
import subprocess
import tempfile

ui = Path('src/display/ui/default/DefaultUI.cpp')
source = ui.read_text()
header = ui.with_suffix('.h').read_text()


def method(name):
    start = source.index('void DefaultUI::' + name + '() {')
    return source[start:source.index('\n}', start) + 2] + '\n'


code = '''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
using String = std::string;
struct Profile {};
#define ESP_LOGW(...)
struct DefaultUI {
    DefaultUI *controller=this, *profileManager=this;
    DefaultUI &getSettings(){return *this;}
    String getSelectedProfile(){return "selected";}
    bool isSDCard(){return true;}
    std::vector<String> listProfileImages(){return {};}
    std::atomic<bool> reading{false}, resume{false};
    std::vector<String> favorites{"one","two"};
    std::vector<String> getFavoritedProfiles(){return favorites;}
    bool loadProfile(const String &, Profile &){
        reading=true;
        while(!resume) std::this_thread::yield();
        return true;
    }
    void loadRequestedImage(){}
    void changeScreen(int){}
    enum {SCREEN_ID_NEW_PROFILE_SCREEN};
    bool profileDetailsVisible=false;
    void loopProfiles(); void onProfileSwitch(); void onNextProfile(); void onPreviousProfile();
'''
code += header[header.index('    int currentProfileIdx'):header.index('    int currentThemeMode')]
code += next(line for line in header.splitlines() if ' rerender{' in line)
code += source[source.index('void DefaultUI::reloadProfiles'):source.index('DefaultUI::DefaultUI(')].replace('DefaultUI::', '')
code += '''
    struct Flags {
        bool prev,next;
        void has_prev_profile(bool v){prev=v;}
        void has_next_profile(bool v){next=v;}
    } uiFlags;
    void check(bool prev,bool next){
'''
a = source.index('        uiFlags.has_prev_profile(')
code += source[source.rindex('        std::lock_guard', 0, a):source.index('        // The profile task always puts', a)]
code += '''
        assert(uiFlags.prev==prev && uiFlags.next==next);
    }
    bool render(){
'''
code += source[source.index('    if (rerender'):source.index('        lastRender = now;')]
code += '''
        rerender=true; // image completion after the UI consumed the request
        return true;
        }
        return false;
    }
};
'''
for name in ['loopProfiles', 'onProfileSwitch', 'onNextProfile', 'onPreviousProfile']:
    code += method(name)
code += '''
int main(){
    DefaultUI ui;
    std::thread loader([&]{ui.loopProfiles();});
    while(!ui.reading) std::this_thread::yield();
    ui.favorites.clear();
    ui.reloadProfiles();
    ui.resume=true;
    loader.join();
    ui.check(false,true);
    ui.onNextProfile(); ui.check(true,true);
    ui.onNextProfile(); ui.check(true,false);
    ui.loopProfiles(); ui.check(false,false);
    assert(ui.profilesGeneration==2 && ui.currentProfileIdx==0);
    assert(ui.render() && ui.rerender.exchange(false));
    assert(!ui.render());
    std::thread reload([&]{for(int i=0;i<2000;i++){
        ui.favorites.resize(i%3,"foo"); ui.reloadProfiles(); ui.loopProfiles();
    }});
    for(int i=0;i<2000;i++){ui.onProfileSwitch(); ui.onNextProfile(); ui.onPreviousProfile();}
    reload.join();
}
'''
with tempfile.TemporaryDirectory(dir='.') as tmp:
    exe = str(Path(tmp, 'test'))
    subprocess.run(['c++', '-std=c++17', '-fsanitize=thread', '-x', 'c++', '-', '-o', exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True, timeout=30)
