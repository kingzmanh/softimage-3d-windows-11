"""Build the Windows 11 layer for Softimage|3D 3.7 and its installer.

  python build.py            -> build\version.dll, build\Softimage 3D.exe
  python build.py installer  -> also installer\Output\Softimage3D-Win11-Setup.exe

Needs MSYS2 with the 32-bit MinGW toolchain (C:\\msys64\\mingw32) and, for the
installer, Inno Setup 6 (ISCC.exe).
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "src")
OUT = os.path.join(HERE, "build")
MINGW = r"C:\msys64\mingw32\bin"
GCC = os.path.join(MINGW, "gcc.exe")
WINDRES = os.path.join(MINGW, "windres.exe")
ENV = dict(os.environ, PATH=MINGW + ";" + os.environ["PATH"])
ISCC_PATHS = [r"C:\Program Files (x86)\Inno Setup 6\ISCC.exe", r"C:\Program Files\Inno Setup 6\ISCC.exe",
              os.path.expandvars(r"%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe")]


def run(cmd, cwd=SRC):
    r = subprocess.run(cmd, cwd=cwd, env=ENV, capture_output=True, text=True)
    if r.returncode:
        print(r.stdout, r.stderr)
        sys.exit("FAILED: " + " ".join(cmd))
    return r


def main():
    os.makedirs(OUT, exist_ok=True)
    # si3dhk: loaded by soft.exe as version.dll (forwards the real version.dll, adds the Windows 11 fixes)
    run([GCC, "-O2", "-Wall", "-shared", "-static-libgcc", "si3dhk.c", "-o", os.path.join(OUT, "version.dll"),
         "-Wl,--kill-at", "-lpsapi", "-lopengl32", "-lgdi32"])
    run([WINDRES, "launcher.rc", "-O", "coff", "-o", os.path.join(OUT, "launcher_res.o")])
    run([GCC, "-O2", "-Wall", "-mwindows", "-static-libgcc", "launcher.c", os.path.join(OUT, "launcher_res.o"),
         "-o", os.path.join(OUT, "Softimage 3D.exe")])
    shutil.copy2(os.path.join(HERE, "si3dhk.ini"), os.path.join(OUT, "si3dhk.ini"))
    print("built:", OUT)
    if "installer" in sys.argv[1:]:
        iscc = next((p for p in ISCC_PATHS if os.path.exists(p)), None) or shutil.which("ISCC")
        if not iscc:
            sys.exit("Inno Setup 6 (ISCC.exe) not found")
        r = run([iscc, os.path.join(HERE, "installer", "softimage3d.iss")], cwd=HERE)
        print(r.stdout.strip().splitlines()[-1])


if __name__ == "__main__":
    main()
