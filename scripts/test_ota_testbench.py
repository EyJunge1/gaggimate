import os
from pathlib import Path
import socket
import subprocess
import tempfile
import unittest


class BenchTest(unittest.TestCase):
    def test_isolated_servers_and_failed_bind(self):
        with tempfile.TemporaryDirectory() as tmp:
            pio = Path(tmp, 'pio')
            pio.write_text('#!/bin/sh\necho "$OTA_CHAOS_URL"\nsleep 1\n')
            pio.chmod(0o755)
            env = dict(os.environ, PATH=tmp + os.pathsep + os.environ['PATH'], OTA_CHAOS_PORT='0')
            cmd = [str(Path(__file__).with_name('ota_testbench.sh'))]
            runs = [subprocess.Popen(cmd, env=env, stdout=subprocess.PIPE, text=True) for _ in range(2)]
            urls = [run.communicate(timeout=15)[0].splitlines()[-1] for run in runs]
            self.assertEqual([run.returncode for run in runs], [0, 0])
            self.assertNotEqual(*urls)
            with socket.socket() as sock:
                sock.bind(('127.0.0.1', 0))
                sock.listen()
                env['OTA_CHAOS_PORT'] = str(sock.getsockname()[1])
                failed = subprocess.run(cmd, env=env, capture_output=True, timeout=15)
                self.assertNotEqual(failed.returncode, 0)
                self.assertFalse(failed.stdout)


if __name__ == '__main__':
    unittest.main()
