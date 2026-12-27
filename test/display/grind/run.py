# Run from repository root: python3 test/display/grind/run.py
from pathlib import Path
import subprocess

# Compile the production methods against a minimal host fixture instead of ESP/BLE.
core = Path('src/display/core/Controller.cpp').read_text()
plugin = Path('src/display/plugins/SmartGrindPlugin.cpp').read_text()
source = Path('test/display/grind/test.cpp').read_text()
for method in ('activateGrind', 'deactivateGrind', 'startProcessLocked', 'isGrindActive'):
    start = core.index('Controller::' + method + '(')
    source += core[core.rindex('\n', 0, start):core.index('\n}', start) + 2]
source += plugin[plugin.index('\nvoid SmartGrindPlugin::start()'):]
subprocess.run(['c++', '-std=c++17', '-Isrc', '-Itest/display/grind', '-x', 'c++', '-', '-o', '.pio/grind'],
               input=source, text=True, check=True)
subprocess.run(['.pio/grind'], check=True)
