"""Run the UI/loader handoff against fake SD reads and an LVGL image slot."""
from pathlib import Path
import subprocess
import tempfile

ui = Path('src/display/ui/default/DefaultUI.cpp')
source = ui.read_text()
header = ui.with_suffix('.h').read_text()
code = '''
#include <cassert>
#include <atomic>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
struct String : std::string {
    using std::string::string;
    bool isEmpty() const { return empty(); }
};
namespace profile_image { constexpr int SIZE=1, FILE_BYTES=6, HEADER_BYTES=4; }
constexpr int LV_IMG_CF_TRUE_COLOR=1;
struct lv_img_dsc_t {
    struct { int always_zero, cf, w, h; } header;
    int data_size;
    uint8_t *data;
};
struct { lv_img_dsc_t *profile_preview; } objects;
void lv_img_set_src(lv_img_dsc_t *&obj, lv_img_dsc_t *src){obj=src;}
lv_img_dsc_t *lv_img_get_src(lv_img_dsc_t *obj){return obj;}
struct DefaultUI {
    std::atomic<bool> rerender{false};
    struct {
        bool available=false, loaded=false;
        void has_image(bool v){available=v;}
        void image_loaded(bool v){loaded=v;}
    } previewProfileInfo;
    DefaultUI *profileManager=this;
    int calls=0, failures=0;
    std::function<void()> duringRead;
    uint8_t *loadProfileImage(const String &id){
        ++calls;
        if(duringRead) duringRead();
        if(calls<=failures) return nullptr;
        auto *p=static_cast<uint8_t *>(malloc(2));
        *p=id[0];
        return p;
    }
    void check(char expected){
        assert(previewProfileInfo.available==bool(expected));
        assert(previewProfileInfo.loaded==bool(expected));
        assert(expected ? objects.profile_preview && *objects.profile_preview->data==expected : !objects.profile_preview);
    }
'''
code += header[header.index('    void loadRequestedImage();'):header.index('    String getErrorMessage();')] + '};\n'
for name in ['loadRequestedImage', 'invalidateImageRequest', 'updatePreviewImage']:
    start = source.index('void DefaultUI::' + name + '(')
    code += source[start:source.index('\n}', start) + 2] + '\n'
code += '''
int main(){
    DefaultUI ui;
    ui.failures=10;
    for(int i=0;i<10;i++){
        ui.updatePreviewImage("bad"); ui.loadRequestedImage(); ui.check(0);
    }
    assert(ui.calls==2);
    ui.failures=3;
    ui.updatePreviewImage("good"); ui.loadRequestedImage();
    ui.updatePreviewImage("good"); ui.check(0);
    ui.loadRequestedImage(); ui.updatePreviewImage("good"); ui.check('g');
    ui.loadRequestedImage(); assert(ui.calls==4 && ui.rerender);
    objects.profile_preview=nullptr;
    ui.updatePreviewImage("good"); ui.check('g');
    ui.invalidateImageRequest(); ui.updatePreviewImage("good"); ui.check(0);
    ui.duringRead=[&]{ui.updatePreviewImage("new");};
    ui.loadRequestedImage(); ui.updatePreviewImage("new"); ui.check(0);
    ui.duringRead=nullptr;
    ui.loadRequestedImage(); ui.invalidateImageRequest();
    ui.updatePreviewImage("new"); ui.check(0);
    ui.loadRequestedImage(); ui.updatePreviewImage("new"); ui.check('n');
    ui.updatePreviewImage(""); ui.check(0);
    ui.loadRequestedImage(); assert(ui.calls==7);
}
'''
with tempfile.TemporaryDirectory(dir='.') as tmp:
    exe = str(Path(tmp, 'test'))
    subprocess.run(['c++', '-std=c++17', '-fsanitize=address,undefined', '-x', 'c++', '-', '-o', exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True)
