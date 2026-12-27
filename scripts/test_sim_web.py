"""Run from the project root after pio run -e display-sim."""
from http.client import HTTPConnection
from pathlib import Path
import socket
import subprocess
import time

build = Path('.pio/build/display-sim/sim')
exe = build / 'test-web'
subprocess.run(['c++', '-std=c++17', '-Isim/web', '-Isim/platform', '-Isim/platform/arduino',
                'scripts/test_sim_web.cpp', build / 'web/ESPAsyncWebServer.o',
                *build.glob('platform/arduino/*.o'), build / 'platform/arduino_shim.o', build / 'platform/fs_shim.o',
                build / 'platform/noniso_extra.o', '-o', exe], check=True)
with socket.socket() as sock:
    sock.bind(('127.0.0.1', 0))
    host, port = sock.getsockname()
with subprocess.Popen([exe, str(port)], stderr=subprocess.PIPE) as server:
    try:
        assert b'WebUI server' in server.stderr.readline()
        slow = HTTPConnection(host, port, timeout=3)
        slow.request('GET', '/large')
        response = slow.getresponse()
        time.sleep(0.3)
        assert server.poll() is None
        fast = HTTPConnection(host, port, timeout=2)
        fast.request('GET', '/ping')
        assert fast.getresponse().read() == b'ok'
        assert response.read() == b'x' * (8 * 1024 * 1024)
    finally:
        server.terminate()
