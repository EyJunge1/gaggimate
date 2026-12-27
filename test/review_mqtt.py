"""Exercise the real reconnect and state publishing code with a fake broker clock."""
from pathlib import Path
import subprocess
import tempfile

src = Path('src/display/plugins/MQTTPlugin.cpp').read_text()
header = Path('src/display/plugins/MQTTPlugin.h').read_text()
assert 'void loop() override {}' in header
assert 'delay(' not in src and 'client.' not in src.split('void MQTTPlugin::setup')[1]
# Exercise both discovery configurations and the actual client ID expression.
identity = src[src.index('    String clientId'):src.index('    const String haUser')]
prefix = src[src.index('    String prefix'):src.index('    // Components information')]
assert src.count('["unique_id"] = prefix +') == 3
code = r'''
#include <cassert>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#define ESP_LOGW(...)
uint32_t t=0xfffffff0;
uint32_t millis(){return t;}
struct Controller {};
struct Wifi {bool up=true; bool isConnected(){return up;}} WiFi;
struct Client {
    bool active=false;
    bool connected(){return active;}
    bool loop(){return active;}
    void disconnect(){active=false;}
    void stop(){}
};
struct MQTTPlugin {
    Client client,net;
    int attempts=0, discovery=0;
    bool available=false;
    bool connect(Controller*){attempts++;return client.active=available;}
    bool publishDiscovery(Controller*){discovery++;return true;}
    std::vector<std::string> messages;
    bool publish(std::string,std::string msg){messages.push_back(msg);return true;}
    void tick(Controller*);
    bool publishState(bool);
''' + header[header.index('    struct State'):header.index('    void tick')] + '};\n'
code += src[src.index('bool MQTTPlugin::publishState'):src.index('void MQTTPlugin::setup')]
code += r'''
using String=std::string;
struct Mac { String value; String macAddress(){return value;} };
String id(Mac WiFi){
    struct Address : String {
        Address(String s):String(s){}
        void replace(const char*,const char*) {while(find(':')!=npos)erase(find(':'),1);}
    };
''' + identity.replace('String clientId', 'Address clientId') + r'''
    return clientId;
}
String discovery(String mac){
''' + prefix + r'''
    return prefix+"mode";
}
int main(){
    assert(id({"00:11:22:33:44:55"})=="GaggiMate001122334455");
    assert(id({"00:11:22:33:44:55"})!=id({"00:11:22:33:44:56"}));
#ifdef GAGGIMATE_MQTT_SCOPED_DISCOVERY
    assert(discovery("A")!=discovery("B"));
#else
    assert(discovery("A")=="mode");
#endif
    MQTTPlugin p;
    p.tick(nullptr);
    t+=999; p.tick(nullptr); assert(p.attempts==1);
    t++; p.tick(nullptr); assert(p.retryMs==2000);
    p.available=true; t+=2000; p.tick(nullptr);
    assert(p.discovery==1 && p.messages.size()==4);
    p.tick(nullptr); assert(p.messages.size()==4);
    p.client.active=false; p.latest.target=93; p.tick(nullptr);
    assert(p.discovery==2 && p.messages.size()==8 && p.messages[5].find("93.")!=std::string::npos);
    p.available=false; p.client.active=false;
    for(int i=0;i<20;i++){t+=60000;p.tick(nullptr);}
    assert(p.retryMs==60000);
}
'''
for flag in ([], ["-DGAGGIMATE_MQTT_SCOPED_DISCOVERY"]):
  with tempfile.TemporaryDirectory() as d:
    subprocess.run(['c++',*flag,'-std=c++17','-xc++','-','-o',d+'/test'],input=code,text=True,check=True)
    subprocess.run([d+'/test'],check=True)
