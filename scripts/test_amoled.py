"""Compile the actual callbacks against host doubles without Arduino/LVGL."""
from pathlib import Path
import subprocess
import tempfile


def method(path, start):
    text = Path('src/display/drivers', path).read_text()
    i = text.index(start)
    return text[i:text.index('\n}', i) + 2] + '\n'


code = '''
#include <algorithm>
#include <cassert>
#include <cstdint>
struct Touch {
    int count = 2;
    bool isPressed() { return true; }
    uint8_t getPoint(int16_t *x, int16_t *y, uint8_t n) {
        assert(n == 2);
        for(int i=0;i<count;i++) { x[i]=10+i; y[i]=20+i; }
        return count;
    }
};
constexpr int TOUCH_CST92XX=1;
struct Amoled_DisplayPanel {
    Touch *_touchDrv;
    int touchType, _rotation=1;
    struct { int lcd_gram_offset_x=1, lcd_gram_offset_y=2; } hwConfig;
    int width(){return 466;} int height(){return 466;}
    uint8_t getPoint(int16_t*,int16_t*,uint8_t);
};
using lv_color_t=uint16_t;
struct lv_area_t { int x1,y1,x2,y2; };
struct Display {
    int bytes=0;
    void pushColors(int,int,int w,int h,uint16_t *p){bytes+=w*h*2; assert(*p==4 || bytes==*p*434312);}
};
struct lv_disp_drv_t { Display *user_data; bool direct_mode,last; int ready=0; };
bool lv_disp_flush_is_last(lv_disp_drv_t *d){return d->last;}
void lv_disp_flush_ready(lv_disp_drv_t *d){d->ready++;}
'''
code += method('AmoledDisplay/Amoled_DisplayPanel.cpp', 'uint8_t Amoled_DisplayPanel::getPoint')
code += method('common/LV_Helper.cpp', 'static void disp_flush')
code += '''
int main(){
    for(int cst:{0,1}) {
        Touch t;
        Amoled_DisplayPanel panel{&t,cst};
        int16_t x[]={0,77},y[]={0,88};
        assert(!panel.getPoint(x,y,0));
        assert(panel.getPoint(x,y,1)==1);
        assert(x[0]==(cst?10:22) && y[0]==(cst?20:455));
        assert(x[1]==77 && y[1]==88);
        assert(panel.getPoint(x,y,2)==2 && x[1]==(cst?11:23));
        t.count=14;
        assert(!panel.getPoint(x,y,1));
    }
    for(bool direct:{false,true}) {
        Display display;
        lv_disp_drv_t d{&display,direct,false};
        lv_area_t area{0,0,465,465};
        for(uint16_t i=1;i<=4;i++){d.last=i==4; disp_flush(&d,&area,&i);}
        assert(d.ready==4 && display.bytes==(direct?1:4)*434312);
    }
}
'''
with tempfile.TemporaryDirectory(dir='.') as tmp:
    exe = str(Path(tmp, 'test'))
    subprocess.run(['c++', '-std=c++17', '-fsanitize=address,undefined', '-x', 'c++', '-', '-o', exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True)
