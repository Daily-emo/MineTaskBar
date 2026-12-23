from pathlib import Path
import tempfile,subprocess,sys
base=Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as tmp:
    for name in ['launch_test','temperature_test','local_test']:
        target=Path(tmp)/name
        subprocess.run(['g++','-std=c++20',str(base/(name+'.cpp')),'-o',str(target)],check=True)
        subprocess.run([str(target)],check=True)
for name in ['scenarios','register_regression','task_conditions','verify_exe']:
    subprocess.run([sys.executable,str(base/(name+'.py'))],check=True)
