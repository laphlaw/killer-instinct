"""File picker and live Docker build log for the N64 cartridge targets."""

import os
from pathlib import Path
from queue import Empty, Queue
import subprocess
import sys
from threading import Thread
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
import webbrowser

from builder import Build, ROOT, TARGETS, docker_path
from builder_source import VERSION

FIELDS = (
    ("Boot and sound ROMs", "Choose kinst.zip", "*.zip"),
    ("Hard disk", "Choose kinst.chd or kinst.raw", "*.chd *.raw"),
    ("KI (2013) announcer", "Ultra, Combo Breaker or both", "*.wav *.flac *.aif *.aiff *.zip"),
    (
        "Soundtrack",
        "Music files or ZIP archives",
        "*.wav *.flac *.mp3 *.m4a *.ogg *.opus *.aac *.aif *.aiff *.wma *.zip",
    ),
)
BG, PANEL, TEXT, MUTED, ACCENT = "#101722", "#1c2839", "#f3f6fb", "#afbed2", "#64e5c1"


class Window:
    def __init__(self, root):
        self.root = root
        self.events = Queue()
        self.job = None
        self.files = [[], [], [], []]
        self.controls = []
        self.labels = []
        self.audio = {}
        root.title("Killer Instinct  •  ROM builder")
        root.configure(bg=BG)
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.columnconfigure(0, weight=1)
        root.rowconfigure(0, weight=1)
        style = ttk.Style(root)
        style.theme_use("clam")
        style.configure(".", font=("TkDefaultFont", 11), background=BG, foreground=TEXT)
        style.configure("TLabel", background=BG)
        style.configure("Hint.TLabel", foreground=MUTED)
        style.configure("Section.TLabel", foreground=ACCENT, font=("TkDefaultFont", 10, "bold"))
        style.configure("TButton", background=PANEL, borderwidth=0, padding=(10, 6))
        style.configure(
            "Build.TButton",
            background=ACCENT,
            foreground=BG,
            font=("TkDefaultFont", 12, "bold"),
            padding=(18, 9),
        )
        style.map(
            "TButton",
            background=[("disabled", PANEL), ("active", "#31445f")],
            foreground=[("disabled", MUTED)],
        )
        style.map("Build.TButton", background=[("disabled", PANEL), ("active", "#a1f6de")])
        style.configure("TCombobox", arrowcolor=TEXT, padding=6)
        style.map(
            "TCombobox",
            fieldbackground=[("readonly", PANEL)],
            selectbackground=[("readonly", PANEL)],
            selectforeground=[("readonly", TEXT)],
        )
        style.configure("TProgressbar", background=ACCENT, troughcolor=PANEL, borderwidth=0)
        view = ttk.Frame(root, padding=(24, 18))
        view.grid(sticky="nsew")
        view.columnconfigure(1, weight=1)
        view.rowconfigure(14, weight=1)
        ttk.Label(view, text="Killer Instinct", font=("TkDefaultFont", 23, "bold")).grid(
            row=0, column=0, columnspan=3, sticky="w"
        )
        ttk.Label(view, text=f"ROM BUILDER   /   v{VERSION}", style="Section.TLabel").grid(
            row=0, column=1, columnspan=3, sticky="e"
        )
        ttk.Label(view, text="Build for").grid(row=1, column=0, sticky="w", pady=14)
        self.target = ttk.Combobox(view, values=list(TARGETS), state="readonly", width=34)
        self.target.current(0)
        self.target.grid(row=1, column=1, columnspan=3, sticky="ew", padx=(10, 0))
        self.target.bind("<<ComboboxSelected>>", lambda _: self.refresh())
        for i, (name, hint, _) in enumerate(FIELDS):
            row = (3, 4, 6, 7)[i]
            if i in (0, 2):
                heading = (
                    "ARCADE FILES    /    v1.5d"
                    if i == 0
                    else "OPTIONAL AUDIO    /    ARCADE AUDIO BY DEFAULT"
                )
                ttk.Label(view, text=heading, style="Section.TLabel").grid(
                    row=row - 1, column=0, columnspan=4, sticky="w", pady=(9, 4)
                )
            ttk.Label(view, text=name).grid(row=row, column=0, sticky="w")
            label = ttk.Label(view, text=hint, style="Hint.TLabel", width=33)
            label.grid(row=row, column=1, sticky="ew", padx=10)
            self.labels.append(label)
            for col, title, action in [
                (2, "Choose…" if i < 2 else "Add…", self.pick),
                (3, "Clear", self.clear),
            ]:
                button = ttk.Button(
                    view,
                    text=title,
                    width=8 if col == 2 else 5,
                    command=lambda i=i, action=action: action(i),
                )
                button.grid(row=row, column=col, pady=3, padx=(5, 0), sticky="ew")
                self.controls.append(button)
        self.destination = ttk.Label(view, style="Hint.TLabel")
        self.destination.grid(row=8, column=0, columnspan=4, sticky="w", pady=(13, 6))
        actions = ttk.Frame(view)
        actions.grid(row=9, column=0, columnspan=4, sticky="ew")
        self.start = ttk.Button(
            actions, text="Build ROM", style="Build.TButton", command=self.build
        )
        self.start.pack(side="left")
        self.stop = ttk.Button(actions, text="Cancel", command=self.cancel, state="disabled")
        self.stop.pack(side="left", padx=8)
        self.open = ttk.Button(actions, text="Open output folder", command=self.open_output)
        self.open.pack(side="right")
        self.progress = ttk.Progressbar(view, mode="indeterminate")
        self.progress.grid(row=10, column=0, columnspan=4, sticky="ew", pady=(12, 7))
        self.status = ttk.Label(view, wraplength=590)
        self.status.grid(row=11, column=0, columnspan=4, sticky="w")
        self.summary = ttk.Label(view, style="Hint.TLabel", wraplength=610)
        self.summary.grid(row=12, column=0, columnspan=4, sticky="w")
        ttk.Label(view, text="BUILD LOG", style="Section.TLabel").grid(
            row=13, column=0, sticky="w", pady=(8, 4)
        )
        self.log = tk.Text(
            view,
            height=6,
            width=68,
            wrap="word",
            bg="#090f18",
            fg=MUTED,
            font=("TkFixedFont", 10),
            state="disabled",
            borderwidth=0,
            padx=9,
            pady=6,
        )
        self.log.grid(row=14, column=0, columnspan=4, sticky="nsew")
        scroll = ttk.Scrollbar(view, command=self.log.yview)
        scroll.grid(row=14, column=3, sticky="nse")
        self.log.configure(yscrollcommand=scroll.set)
        for i, candidates in enumerate([["kinst.zip"], ["kinst.chd", "kinst.raw"]]):
            for name in candidates:
                path = ROOT / "roms" / name
                if path.is_file():
                    self.files[i] = [path]
                    break
        self.refresh()
        root.after(100, self.poll)

    def pick(self, index):
        name, _, patterns = FIELDS[index]
        picker = filedialog.askopenfilenames if index >= 2 else filedialog.askopenfilename
        chosen = picker(
            parent=self.root, title=name, filetypes=[(name, patterns), ("All files", "*")]
        )
        if chosen:
            if index < 2:
                self.files[index] = [Path(chosen)]
            else:
                self.files[index] = list(
                    dict.fromkeys(self.files[index] + [Path(f) for f in chosen])
                )
            self.refresh()

    def clear(self, index):
        self.files[index] = []
        self.refresh()

    def refresh(self):
        for i, files in enumerate(self.files):
            label = FIELDS[i][1]
            if files:
                label = files[0].name if len(files) == 1 else f"{len(files)} files selected"
            self.labels[i].configure(
                text=label if len(label) <= 34 else label[:16] + "…" + label[-16:],
                foreground=TEXT if files else MUTED,
            )
            self.controls[i * 2 + 1].configure(state="normal" if files else "disabled")
        self.destination.configure(text="Output    /    output/" + TARGETS[self.target.get()][1])
        self.open.configure(state="normal" if (ROOT / "output").is_dir() else "disabled")
        ready = all(self.files[:2])
        self.start.configure(state="normal" if ready else "disabled")
        message = (
            "Ready to build. The first build can take several minutes."
            if ready
            else "Choose both arcade files to continue."
        )
        self.status.configure(text=message, foreground=TEXT)
        self.summary.configure(text="")

    def open_output(self):
        folder = str(ROOT / "output")
        if os.name == "nt":
            os.startfile(folder)
        else:
            subprocess.Popen(["open" if sys.platform == "darwin" else "xdg-open", folder])

    def build(self):
        job = Build(self.target.get(), self.files, lambda *event: self.events.put(event))
        if job.output.exists() and not messagebox.askyesno(
            "Replace ROM?", f"Replace {job.output.name} after a successful build?"
        ):
            return
        self.job = job
        self.audio.clear()
        self.summary.configure(text="")
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")
        for widget in self.controls + [self.start, self.target]:
            widget.configure(state="disabled")
        self.stop.configure(state="normal")
        self.progress.start()
        Thread(target=job.run, daemon=True).start()

    def cancel(self):
        self.stop.configure(state="disabled")
        self.status.configure(text="Cancelling…")
        self.job.cancel.set()

    def close(self):
        if self.job:
            if messagebox.askyesno(
                "Build running",
                "Cancel the build? The window will stay open until cleanup finishes.",
            ):
                self.cancel()
        else:
            self.root.destroy()

    def poll(self):
        lines = []
        for _ in range(500):
            try:
                kind, value = self.events.get_nowait()
            except Empty:
                break
            if kind == "log":
                lines.append(value)
            elif kind == "status":
                self.status.configure(text=value, foreground=TEXT)
            elif kind == "audio":
                self.audio[value.split(":")[0]] = value
                self.summary.configure(text="\n".join(self.audio.values()))
            else:
                self.job = None
                self.progress.stop()
                self.stop.configure(state="disabled")
                self.target.configure(state="readonly")
                for control in self.controls:
                    control.configure(state="normal")
                self.refresh()
                self.summary.configure(text="\n".join(self.audio.values()))
                if kind == "ready":
                    value = f"Ready!  {Path(value).name}"
                self.status.configure(
                    text=value, foreground="#ff9b8e" if kind == "error" else ACCENT
                )
        if lines:
            self.log.configure(state="normal")
            self.log.insert("end", "".join(lines))
            self.log.delete("1.0", "end - 2500 lines")
            self.log.see("end")
            self.log.configure(state="disabled")
        self.root.after(100, self.poll)


def install_prompt(root):
    url = "https://docs.docker.com/get-started/get-docker/"

    def install():
        if webbrowser.open(url):
            root.destroy()
        else:
            messagebox.showerror("Open Docker's installation guide", url, parent=root)

    root.title("KI Builder")
    root.resizable(False, False)
    panel = ttk.Frame(root, padding=24)
    panel.pack()
    ttk.Label(panel, text="Install Docker to build a ROM", font=("TkDefaultFont", 15, "bold")).pack(
        anchor="w"
    )
    ttk.Label(
        panel,
        text="KI Builder couldn't find Docker. Install and start Docker, then reopen KI Builder.",
        wraplength=340,
    ).pack(anchor="w", pady=(10, 20))
    ttk.Button(panel, text="Install Docker", command=install).pack(side="right")
    ttk.Button(panel, text="Quit", command=root.destroy).pack(side="right", padx=8)
    root.bind("<Escape>", lambda _: root.destroy())
    root.tk.call("tk::PlaceWindow", root, "center")


def main():
    root = tk.Tk()
    check_package = sys.argv[1:] == ["--check-package"]
    if not check_package and not docker_path():
        install_prompt(root)
        root.mainloop()
        return

    window = Window(root)
    if check_package:
        import tempfile
        from threading import Event
        from builder_source import RELEASE, checkout

        root.update()
        assert window.target.get() in TARGETS
        root.destroy()
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            source = checkout(work, work, RELEASE, lambda *_: None, Event())
            assert (source / "compose.yaml").is_file()
        return
    root.mainloop()
