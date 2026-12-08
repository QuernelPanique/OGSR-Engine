from pathlib import Path
import tempfile, os, subprocess

here = Path(__file__).resolve().parent
render = here.parents[1] / 'ogsr_engine/Layers/xrRender'
source = (render/'DetailManager.cpp').read_text()
a=source.index('void CDetailManager::UpdateExactCover')
b=source.index('\n}',a)+2
with tempfile.TemporaryDirectory() as out:
    unit, exe = Path(out)/'test.cpp', Path(out)/'test'
    unit.write_text((here/'anchors.cpp.in').read_text().replace('// IMPLEMENTATION',source[a:b]))
    flags = ['-O1','-g','-fsanitize=thread'] if os.getenv('TSAN') else ['-O2']
    subprocess.run([os.environ.get('CXX','g++'),'-std=c++20','-pthread','-Wall','-Wextra','-Werror',
                    *flags,'-I',str(render),str(unit),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
