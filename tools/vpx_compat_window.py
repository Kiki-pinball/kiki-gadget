"""Optional Windows review-copy tool. Run from source or package with build_vpx_compat.py."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import sys
from types import SimpleNamespace

from vpx_compat import Profile, stage


def inventory(root):
    ids = (root / "kiki/systems/spike2/profiles.txt").read_text().split()
    profiles = {}
    for name in ids:
        try:
            profile = Profile(root, name)
        except ValueError:
            # Shared inventories and nonstandard EOS layouts need manual mapping.
            continue
        profiles[name] = {key: list(value.items()) if isinstance(value, dict)
                          else sorted(value) if isinstance(value, set) else value
                          for key, value in vars(profile).items()}
    return profiles


def decode(row):
    profile = SimpleNamespace(**row)
    for field in ("switches", "roles", "names", "eos", "colors", "motors"):
        setattr(profile, field, dict(row[field]))
    for field in ("drivers", "lamps"):
        setattr(profile, field, {tuple(key): value for key, value in row[field]})
    profile.gi = set(row["gi"])
    return profile


def catalog():
    if getattr(sys, "frozen", False):
        return json.loads(Path(__file__).with_name("inventory.json").read_bytes())
    return inventory(Path(__file__).resolve().parents[2])


def prepare(profiles, source, name, parent, mapping="", images=""):
    if not source or not Path(source).is_file():
        raise ValueError("Choose a prepared VPX table.")
    if name not in profiles:
        raise ValueError("Choose a matching SPIKE 2 profile.")
    if not parent or not Path(parent).is_dir():
        raise ValueError("Choose an existing output folder.")
    table = Path(source).resolve()
    destination = Path(parent) / (table.stem + " - Kiki")
    if destination.exists():
        raise ValueError(f"Choose a different output folder. This copy already exists:\n{destination}")
    return stage(table, destination, decode(profiles[name]), Path(images) if images else None,
                 Path(mapping) if mapping else None, prepare_only=not images)


def show(profiles):
    import tkinter as tk
    from tkinter import filedialog, ttk
    import ctypes

    ctypes.windll.shcore.SetProcessDpiAwareness(1)
    root = tk.Tk()
    root.title("Kiki  |  VPX Compatibility")
    root.resizable(True, False)
    style = ttk.Style()
    style.theme_use("vista")
    frame = ttk.Frame(root, padding=24)
    frame.pack(fill="both", expand=True)
    frame.columnconfigure(1, weight=1)
    ttk.Label(frame, text="Prepare a Kiki table copy", font=("Segoe UI", 16, "bold")).grid(
        row=0, column=0, columnspan=3, sticky="w")
    ttk.Label(frame, text="For prepared VPMU, SPIKE2-VPX and UnSpike tables. Your original stays in place.").grid(
        row=1, column=0, columnspan=3, sticky="w", pady=(4, 16))
    fields = [tk.StringVar() for _ in range(5)]
    source, profile, parent, mapping, images = fields
    destination = None

    def browse(index):
        if index in (0, 3):
            types = [("VPX table", "*.vpx")] if index == 0 else [("Device map", "*.json")]
            chosen = filedialog.askopenfilename(parent=root, filetypes=types)
        else:
            chosen = filedialog.askdirectory(parent=root, mustexist=True)
        if not chosen:
            return
        fields[index].set(chosen)
        if index == 0:
            path = Path(chosen)
            if not parent.get():
                parent.set(str(path.parent))
            candidate = path.with_suffix(".vpxmap.json")
            mapping.set(str(candidate) if candidate.is_file() else "")
            profile.set("")

    for index, label in enumerate(("Prepared table", "SPIKE 2 profile", "Output folder", "Device map", "Images folder")):
        row = index + 2
        ttk.Label(frame, text=label).grid(row=row, column=0, sticky="w", padx=(0, 16), pady=6)
        if index == 1:
            ttk.Combobox(frame, textvariable=profile, values=sorted(profiles), state="readonly").grid(
                row=row, column=1, columnspan=2, sticky="ew")
        else:
            ttk.Entry(frame, textvariable=fields[index], width=58).grid(row=row, column=1, sticky="ew")
            ttk.Button(frame, text="Browse...", command=lambda i=index: browse(i)).grid(
                row=row, column=2, padx=(8, 0))
    ttk.Label(frame, text="SPIKE2-VPX and UnSpike require a matching .vpxmap.json file.\n"
              "Leave Images blank for review only, or select the parent of the extracted game folder.\n"
              "Only profiles with readable device maps are listed. Conversion depends on the table script.").grid(
        row=7, column=0, columnspan=3, sticky="w", pady=(12, 18))
    ttk.Separator(frame).grid(row=8, column=0, columnspan=3, sticky="ew")
    message = tk.StringVar(value="This tool never runs table scripts or launches VPX.")
    status = ttk.Label(frame, textvariable=message, wraplength=560)
    status.grid(row=9, column=0, columnspan=3, sticky="w", pady=14)
    bar = ttk.Frame(frame)
    bar.grid(row=10, column=0, columnspan=3, sticky="e")
    pool = ThreadPoolExecutor(max_workers=1)

    def finish(job):
        nonlocal destination
        if not job.done():
            root.after(120, finish, job)
            return
        root.protocol("WM_DELETE_WINDOW", root.destroy)
        create.configure(state="normal")
        try:
            destination = job.result().parent
            report = json.loads((destination / "mapping.json").read_bytes())
        except Exception as error:
            message.set(f"Could not prepare this table. {error}")
            return
        reveal.configure(state="normal")
        mode = "Game files found." if report["game_files_checked"] else "Review only. Game files were not checked."
        message.set(f"Created {report['profile']} copy from {report['family']}. {mode}\n"
                    "Keep all four files together. Review the script before playing. Gameplay is unverified.")

    def start():
        create.configure(state="disabled")
        reveal.configure(state="disabled")
        root.protocol("WM_DELETE_WINDOW", lambda: message.set("Please wait until copying finishes."))
        message.set("Checking the script and preparing a separate table copy...")
        finish(pool.submit(prepare, profiles, *(field.get().strip() for field in fields)))

    reveal = ttk.Button(bar, text="Open output folder", state="disabled", command=lambda: os.startfile(destination))
    reveal.pack(side="left", padx=8)
    create = ttk.Button(bar, text="Prepare copy", command=start)
    create.pack(side="left")
    root.update_idletasks()
    root.minsize(root.winfo_reqwidth(), 1)
    root.mainloop()
    pool.shutdown()


if __name__ == "__main__":
    profiles = catalog()
    if sys.argv[1:] == ["--check"]:
        import tkinter
        for name, row in profiles.items():
            if decode(row).id != name:
                raise ValueError("Incorrect profile inventory")
        if not {"STAR_WARS_LE/1.31.0", "GODZILLA_LE/1.16.0"} <= profiles.keys():
            raise ValueError("Missing reference profiles")
    else:
        show(profiles)
