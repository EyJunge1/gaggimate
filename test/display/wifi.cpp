// c++ -std=c++17 -Isrc test/display/wifi.cpp -o .pio/wifi && .pio/wifi
#include <cassert>
#include <display/core/WifiLink.h>

int main() {
    WifiLink link;
    assert(link.take() == WifiLink::Idle);
    link.publish(WifiLink::Connected);
    link.publish(WifiLink::Disconnected);
    assert(link.take() == WifiLink::Disconnected);
    link.publish(WifiLink::Disconnected);
    link.publish(WifiLink::Connected);
    assert(link.take() == WifiLink::Connected);
    assert(link.take() == WifiLink::Idle);
}
