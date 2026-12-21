"""Regenerate the tiny original VPX container. Only maintainers need vpxtool."""

import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def create(tool, target):
    if Path(tool).is_file():
        tool = Path(tool).resolve()

    def run(*args):
        subprocess.run([tool, *args], check=True)

    with TemporaryDirectory() as tmp:
        folder = Path(tmp) / "starter"
        run("new", folder.with_suffix(".vpx"))
        run("extract", folder.with_suffix(".vpx"))

        def write(name, data):
            (folder / name).write_text(json.dumps(data, indent=2), encoding="utf-8")

        info = json.loads((folder / "info.json").read_text(encoding="utf-8"))
        info.update(table_name="Kiki ScoreView", author_name="Kiki Project",
                    table_blurb="Display test. Keep the matching VBS and INI beside the table.")
        write("info.json", info)
        data = json.loads((folder / "gamedata.json").read_text(encoding="utf-8"))
        data.update(name="Table1", backdrop_color="#101821", ball_spherical_mapping=False)
        write("gamedata.json", data)
        (folder / "gameitems").mkdir(exist_ok=True)
        write("gameitems.json", [{"file_name": "Timer.KikiTimer.json", "is_locked": False}])
        write("gameitems/Timer.KikiTimer.json", {"Timer": {
            "center": {"x": 80, "y": 80}, "name": "KikiTimer",
            # The plugin sets the polling interval when KikiTimer_Init runs.
            "is_timer_enabled": True, "timer_interval": 20, "backglass": False,
        }})
        (folder / "script.vbs").write_text(
            "' VPX loads the matching .vbs with this game's exact Kiki profile.\r\n"
            "Option Explicit\r\nSub KikiTimer_Timer\r\n    Me.Enabled = False\r\nEnd Sub\r\n"
            'Sub Table1_Init\r\n    MsgBox "Keep the Kiki VBS and INI next to this table."\r\nEnd Sub\r\n',
            encoding="ascii", newline="")
        output = Path(tmp) / "example.vpx"
        run("assemble", folder, output)
        run("verify", "--json", output)
        run("audit", output)
        run("gameitems", "list", output)
        target.write_bytes(output.read_bytes())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vpxtool", default="vpxtool", help="Path to Gadget's vpxtool v0.40.4")
    parser.add_argument("--output", type=Path, default=Path(__file__).with_name("ScoreView.vpx.in"))
    args = parser.parse_args()
    create(args.vpxtool, args.output)
