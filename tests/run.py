"""Run the native Windows harness, or the portable Linux smoke tests."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

base = Path(__file__).resolve().parent
root = base.parent
cache = root / 'out' / 'Build' / 'logic'
if os.name == 'nt':
    sys.exit(subprocess.call([sys.executable, '-B', '-X', 'utf8', root / 'build_windows.py',
                              '--name', 'test', *sys.argv[1:]], cwd=root))
if len(sys.argv) != 1:
    sys.exit('On Linux use python3 -B tests/run.py. Live and Win32 tests require Windows.')
cache.mkdir(parents=True, exist_ok=True)
os.environ['TMPDIR'] = str(cache)
with tempfile.TemporaryDirectory(dir=cache) as tmp:
    for name in ('launch_test', 'temperature_test', 'local_test', 'history_scale', 'percent_check',
                 'settings_trend', 'temperature_deadline', 'thermal_persistence'):
        target = Path(tmp) / name
        subprocess.run(['g++', '-std=c++20', '-pthread', base / (name + '.cpp'), '-o', target], check=True)
        subprocess.run([target], check=True)
for name in ('scenarios', 'register_regression', 'task_conditions', 'verify_exe'):
    subprocess.run([sys.executable, '-B', '-X', 'utf8', base / (name + '.py')], check=True, cwd=root)
