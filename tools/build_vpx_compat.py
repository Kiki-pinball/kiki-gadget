"""Build the optional Windows helper with Python 3.11+, Tk, olefile and PyInstaller.

Run from a Gadget checkout beside kiki and kiki-vpx-plugin. Place the resulting
kiki-vpx-compat.exe beside Gadget to enable the Table Guidance button.
"""
import json
from pathlib import Path
import subprocess
import sys

from vpx_compat_window import inventory


def main():
    tools = Path(__file__).resolve().parent
    output = tools.parent / "build" / "vpx-compat"
    output.mkdir(parents=True, exist_ok=True)
    catalog = output / "inventory.json"
    data = inventory(tools.parents[1])
    catalog.write_text(json.dumps(data), encoding="utf-8")
    print(f"Packaging {len(data)} device inventories", flush=True)
    subprocess.run([sys.executable, "-m", "PyInstaller", "--onefile", "--windowed",
                    "--name", "kiki-vpx-compat", "--noconfirm", "--noupx",
                    "--icon", tools.parent / "src/resources/kiki-icon.ico",
                    "--specpath", output, "--workpath", output / "work", "--distpath", output,
                    "--add-data", f"{catalog}:.", tools / "vpx_compat_window.py"], check=True)
    subprocess.run([output / "kiki-vpx-compat.exe", "--check"], check=True, timeout=60)


if __name__ == "__main__":
    main()
