"""File picker and live Docker build log for the N64 cartridge targets."""

from http.client import HTTPException
import os
from pathlib import Path
from queue import Empty, Queue
import subprocess
import sys
from threading import Thread, Event
from time import monotonic
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
import webbrowser

from builder import Build, ROOT, TARGETS, docker_path, supports_soundtrack
from builder_source import VERSION
import docker_setup
from docker_session import DockerSession

FIELDS = (
    ("Boot and sound ROMs", "Choose kinst.zip", "*.zip"),
    ("Hard disk", "Choose kinst.chd or kinst.raw", "*.chd *.raw"),
    ("KI (2013) announcer", "", "*.wav *.flac *.aif *.aiff *.zip"),
    (
        "Soundtrack",
        "Music files or ZIP archives",
        "*.wav *.flac *.mp3 *.m4a *.ogg *.opus *.aac *.aif *.aiff *.wma *.zip",
    ),
)
BG, PANEL, TEXT, MUTED, ACCENT = "#101722", "#1c2839", "#f3f6fb", "#afbed2", "#64e5c1"


def apply_theme(root):
    root.configure(bg=BG)
    style = ttk.Style(root)
    style.theme_use("clam")
    style.configure(".", font=("TkDefaultFont", 11), background=BG, foreground=TEXT)
    style.configure("TLabel", background=BG)
    style.configure("TCheckbutton", foreground=MUTED)
    style.map("TCheckbutton", background=[("active", BG)], foreground=[("active", TEXT)])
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
    style.configure(
        "TCombobox",
        arrowcolor=TEXT,
        padding=6,
        bordercolor=PANEL,
        lightcolor=PANEL,
        darkcolor=PANEL,
    )
    style.configure(
        "Vertical.TScrollbar",
        background=PANEL,
        troughcolor=BG,
        bordercolor=BG,
        lightcolor=PANEL,
        darkcolor=PANEL,
        arrowcolor=MUTED,
    )
    style.map(
        "TCombobox",
        fieldbackground=[("disabled", PANEL), ("readonly", PANEL)],
        foreground=[("disabled", TEXT), ("readonly", TEXT)],
        selectbackground=[("disabled", PANEL), ("readonly", PANEL)],
        selectforeground=[("disabled", TEXT), ("readonly", TEXT)],
    )
    style.configure(
        "TProgressbar",
        background=ACCENT,
        troughcolor=PANEL,
        borderwidth=0,
        thickness=5,
        bordercolor=PANEL,
        lightcolor=ACCENT,
        darkcolor=ACCENT,
    )


def audio_help(parent):
    icon = tk.Canvas(parent, width=18, height=18, bg=BG, highlightthickness=0, takefocus=True)
    icon.pack(side="left", padx=(6, 0))
    icon.create_oval(1, 1, 17, 17, outline=ACCENT)
    icon.create_text(9, 9, text="?", fill=ACCENT, font=("TkDefaultFont", 10, "bold"))
    tip = None

    def show(event):
        nonlocal tip
        if tip is not None:
            return
        tip = tk.Toplevel(icon)
        tip.withdraw()
        tip.overrideredirect(True)
        tk.Label(
            tip,
            text=(
                "Choose a KI (2013) announcer folder, ZIP or individual clips. "
                "KI Builder finds Ultra Combo and Combo Breaker automatically, "
                "even in subfolders. A music-only album won't contain these calls.\n\n"
                "To use them in-game, choose Options → Gameplay → Announcer → KI (2013). "
                "Missing clips use the original arcade voice."
            ),
            bg=PANEL,
            fg=TEXT,
            justify="left",
            wraplength=320,
            padx=12,
            pady=10,
            highlightbackground=MUTED,
            highlightthickness=1,
        ).pack()
        tip.update_idletasks()
        x = min(icon.winfo_rootx(), icon.winfo_screenwidth() - tip.winfo_reqwidth() - 8)
        y = icon.winfo_rooty() + icon.winfo_height() + 5
        if y + tip.winfo_reqheight() > icon.winfo_screenheight():
            y = icon.winfo_rooty() - tip.winfo_reqheight() - 5
        tip.geometry(f"+{max(0, x)}+{max(0, y)}")
        tip.deiconify()

    def hide(event):
        nonlocal tip
        if tip is not None:
            tip.destroy()
            tip = None

    for event in ("<Enter>", "<FocusIn>"):
        icon.bind(event, show)
    for event in ("<Leave>", "<FocusOut>", "<Escape>", "<Unmap>"):
        icon.bind(event, hide)


class Window:
    def __init__(self, root, start_docker=True):
        self.root = root
        self.events = Queue()
        self.job = None
        self.started_at = None
        self.starting = start_docker
        self.closing = False
        self.session = DockerSession(docker_path(), lambda *event: self.events.put(event))
        self.files = [[], [], [], []]
        self.controls = []
        self.labels = []
        root.title("KI Builder")
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.columnconfigure(0, weight=1)
        root.rowconfigure(0, weight=1)
        apply_theme(root)
        view = ttk.Frame(root, padding=(24, 18))
        view.grid(sticky="nsew")
        view.columnconfigure(1, weight=1)
        view.rowconfigure(13, weight=1)
        ttk.Label(view, text="Killer Instinct", font=("TkDefaultFont", 23, "bold")).grid(
            row=0, column=0, columnspan=3, sticky="w"
        )
        ttk.Label(view, text=f"KI BUILDER   /   v{VERSION}", style="Section.TLabel").grid(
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
                section = ttk.Frame(view)
                section.grid(row=row - 1, column=0, columnspan=4, sticky="w", pady=(9, 4))
                heading = "ARCADE FILES    /    v1.5d" if i == 0 else "OPTIONAL AUDIO"
                ttk.Label(section, text=heading, style="Section.TLabel").pack(side="left")
                if i == 2:
                    audio_help(section)
            ttk.Label(view, text=name).grid(row=row, column=0, sticky="w")
            field = ttk.Frame(view)
            field.grid(row=row, column=1, sticky="ew", padx=(10, 0))
            if i == 2:
                self.folder = ttk.Button(field, text="Folder…", command=self.pick_folder)
                self.folder.pack(side="right")
            label = ttk.Label(field, text=hint, style="Hint.TLabel", width=1 if i == 2 else 33)
            label.pack(side="left", fill="x", expand=True, padx=(0, 5))
            self.labels.append(label)
            for col, title, action in [
                (2, ("Choose…", "Choose…", "ZIP / files…", "Add…")[i], self.pick),
                (3, "Clear", self.clear),
            ]:
                button = ttk.Button(
                    view,
                    text=title,
                    width=10 if col == 2 else 5,
                    command=lambda i=i, action=action: action(i),
                )
                button.grid(row=row, column=col, pady=3, padx=(5, 0), sticky="ew")
                self.controls.append(button)
        self.soundtrack_row = view.grid_slaves(row=7)
        details = ttk.Frame(view)
        details.grid(row=8, column=0, columnspan=4, sticky="ew", pady=(12, 6))
        self.destination = ttk.Label(details, style="Hint.TLabel")
        self.destination.pack(anchor="w")
        self.close_docker = tk.BooleanVar(value=True)
        self.cleanup = ttk.Checkbutton(
            details,
            variable=self.close_docker,
            text="Close Docker when finished if KI Builder started it and it’s idle",
        )
        self.cleanup.pack(anchor="w", pady=(4, 0))
        self.controls_to_lock = [*self.controls, self.folder, self.cleanup]
        actions = ttk.Frame(view)
        actions.grid(row=9, column=0, columnspan=4, sticky="ew")
        self.start = ttk.Button(actions, text="Build", style="Build.TButton", command=self.build)
        self.start.pack(side="left")
        self.stop = ttk.Button(actions, text="Cancel", command=self.cancel, state="disabled")
        self.stop.pack(side="left", padx=8)
        self.open = ttk.Button(actions, text="Open output folder", command=self.open_output)
        self.open.pack(side="right")
        meter = ttk.Frame(view)
        meter.grid(row=10, column=0, columnspan=4, sticky="ew", pady=(12, 7))
        self.estimate = ttk.Label(meter, style="Section.TLabel", text="0%", width=9)
        self.estimate.pack(side="left")
        self.elapsed = ttk.Label(meter, style="Hint.TLabel", text="Elapsed  00:00")
        self.elapsed.pack(side="right", padx=(12, 0))
        self.progress = ttk.Progressbar(meter, mode="determinate", length=1)
        self.progress.pack(fill="x", expand=True)
        self.status = ttk.Label(view, wraplength=590)
        self.status.grid(row=11, column=0, columnspan=4, sticky="w")
        ttk.Label(view, text="BUILD LOG", style="Section.TLabel").grid(
            row=12, column=0, sticky="w", pady=(8, 4)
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
            highlightthickness=0,
            padx=9,
            pady=6,
        )
        self.log.grid(row=13, column=0, columnspan=4, sticky="nsew")
        scroll = ttk.Scrollbar(view, command=self.log.yview)
        scroll.grid(row=13, column=3, sticky="nse")
        self.log.configure(yscrollcommand=scroll.set)
        for i, candidates in enumerate([["kinst.zip"], ["kinst.chd", "kinst.raw"]]):
            for name in candidates:
                path = ROOT / "roms" / name
                if path.is_file():
                    self.files[i] = [path]
                    break
        self.refresh()
        root.after(100, self.poll)
        if start_docker:
            Thread(target=self.start_session, daemon=True).start()

    def start_session(self):
        self.session.start()
        self.events.put(("initialized", ""))

    def pick_folder(self):
        chosen = filedialog.askdirectory(
            parent=self.root, title="KI (2013) announcer folder", mustexist=True
        )
        if chosen and Path(chosen) not in self.files[2]:
            self.files[2].append(Path(chosen))
            self.refresh()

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
        for widget in self.soundtrack_row:
            if supports_soundtrack(self.target.get()):
                widget.grid()
            else:
                widget.grid_remove()
        for i, files in enumerate(self.files):
            label = FIELDS[i][1]
            if files:
                label = files[0].name if len(files) == 1 else f"{len(files)} items selected"
            side = 9 if i == 2 else 16
            self.labels[i].configure(
                text=label if len(label) <= 2 * side + 1 else label[:side] + "…" + label[-side:],
                foreground=TEXT if files else MUTED,
            )
            self.controls[i * 2 + 1].configure(state="normal" if files else "disabled")
        self.destination.configure(text="Output    /    output/" + TARGETS[self.target.get()][1])
        self.open.configure(state="normal" if (ROOT / "output").is_dir() else "disabled")
        ready = all(self.files[:2]) and not self.starting
        self.start.configure(state="normal" if ready else "disabled")
        message = (
            "Ready to build. The first build can take several minutes."
            if ready
            else "Choose both arcade files to continue."
        )
        if self.starting:
            message = "Checking Docker in the background…"
        self.status.configure(text=message, foreground=TEXT)

    def open_output(self):
        folder = str(ROOT / "output")
        if os.name == "nt":
            os.startfile(folder)
        else:
            subprocess.Popen(["open" if sys.platform == "darwin" else "xdg-open", folder])

    def build(self):
        job = Build(
            self.target.get(), self.files, self.session.send, self.session, self.close_docker.get()
        )
        if job.output.exists() and not messagebox.askyesno(
            "Replace ROM?", f"Replace {job.output.name} after a successful build?"
        ):
            return
        self.job = job
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")
        for widget in self.controls_to_lock + [self.start, self.target]:
            widget.configure(state="disabled")
        self.stop.configure(state="normal")
        self.started_at = monotonic()
        self.update_elapsed()
        self.progress.configure(value=0)
        self.estimate.configure(text="0%")
        Thread(target=job.run, daemon=True).start()

    def update_elapsed(self):
        seconds = int(monotonic() - self.started_at)
        hours, rest = divmod(seconds, 3600)
        minutes, seconds = divmod(rest, 60)
        clock = f"{minutes:02}:{seconds:02}"
        if hours:
            clock = f"{hours}:{clock}"
        self.elapsed.configure(text=f"Elapsed  {clock}")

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
        elif not self.closing:
            self.closing = True
            self.root.withdraw()
            if self.close_docker.get():
                Thread(target=self.finish_session, daemon=True).start()
            else:
                self.root.destroy()

    def finish_session(self):
        self.session.finish()
        self.events.put(("closed", ""))

    def poll(self):
        lines = []
        for _ in range(500):
            try:
                kind, value = self.events.get_nowait()
            except Empty:
                break
            if kind == "closed":
                self.root.destroy()
                return
            if kind == "initialized":
                self.starting = False
                self.refresh()
            elif kind == "log":
                lines.append(value)
            elif kind in ("status", "progress"):
                if self.job and self.job.cancel.is_set():
                    continue
                if kind == "progress":
                    percent, value = value
                    self.progress.configure(value=percent)
                    self.estimate.configure(text=f"≈ {percent}%")
                self.status.configure(text=value, foreground=TEXT)
            else:
                self.update_elapsed()
                self.job = None
                if kind == "ready":
                    self.progress.configure(value=100)
                    self.estimate.configure(text="100%")
                self.stop.configure(state="disabled")
                self.target.configure(state="readonly")
                for control in self.controls_to_lock:
                    control.configure(state="normal")
                self.refresh()
                if kind == "ready":
                    value = f"Ready!  {Path(value).name}"
                self.status.configure(
                    text=value, foreground="#ff9b8e" if kind == "error" else ACCENT
                )
        if self.job:
            self.update_elapsed()
        if lines:
            self.log.configure(state="normal")
            self.log.insert("end", "".join(lines))
            self.log.delete("1.0", "end - 2500 lines")
            self.log.see("end")
            self.log.configure(state="disabled")
        self.root.after(100, self.poll)


def install_prompt(root):
    package = docker_setup.installer()
    cancel = Event()
    events = Queue()

    def fetch():
        try:
            path = docker_setup.download(
                package,
                ROOT / "build/installers",
                cancel,
                lambda size: events.put(("progress", size)),
            )
            if path and not cancel.is_set():
                events.put(("downloaded", path))
        except (HTTPException, OSError, ValueError, RuntimeError) as exc:
            events.put(("error", str(exc)))

    def launch(path):
        try:
            docker_setup.launch_installer(path)
            events.put(("launched", None))
        except (OSError, RuntimeError) as exc:
            events.put(("error", str(exc)))

    def check():
        if docker_path():
            root.unbind("<Escape>")
            panel.destroy()
            root.resizable(True, True)
            root.geometry("")
            Window(root)
            root.tk.call("tk::PlaceWindow", root, "center")
        else:
            root.after(2000, check)

    def poll():
        while not events.empty():
            kind, value = events.get_nowait()
            if kind == "progress":
                description.configure(text=f"Downloading Docker Desktop… {value} MiB")
                continue
            if kind == "downloaded":
                quit_button.configure(state="disabled")
                description.configure(
                    text="Approve the installation when prompted by your computer."
                )
                Thread(target=launch, args=(value,), daemon=True).start()
                continue
            quit_button.configure(state="normal")
            if kind == "launched":
                description.configure(
                    text="Complete any Docker Desktop setup prompts. KI Builder will continue automatically."
                )
                guide.configure(text="Waiting for installation…")
                check()
                return
            description.configure(
                text="Installation could not start. Try again or open the setup guide."
            )
            guide.configure(state="normal", text="Retry")
            messagebox.showerror("Docker Desktop", str(value), parent=root)
            return
        root.after(150, poll)

    def install():
        if not package:
            webbrowser.open(docker_setup.GUIDE)
            guide.configure(state="disabled")
            check()
            return
        guide.configure(state="disabled", text="Downloading…")
        description.configure(text="Getting the official Docker Desktop installer…")
        Thread(target=fetch, daemon=True).start()
        root.after(150, poll)

    def quit_setup():
        if quit_button.instate(["disabled"]):
            return
        cancel.set()
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", quit_setup)
    root.title("KI Builder")
    root.resizable(False, False)
    apply_theme(root)
    panel = ttk.Frame(root, padding=(28, 24))
    panel.pack()
    header = ttk.Frame(panel)
    header.pack(fill="x")
    icon = tk.Canvas(header, width=38, height=32, bg=BG, highlightthickness=0)
    icon.pack(side="left", padx=(0, 10))
    icon.create_polygon(1, 7, 7, 2, 31, 2, 37, 7, 37, 30, 1, 30, fill=ACCENT)
    icon.create_rectangle(7, 8, 31, 23, fill=PANEL, outline="")
    icon.create_rectangle(11, 26, 27, 31, fill=BG, outline="")
    icon.create_line(19, 10, 19, 20, fill=TEXT, width=2)
    icon.create_line(14, 15, 19, 20, 24, 15, fill=TEXT, width=2)
    ttk.Label(header, text="KI BUILDER   /   SETUP", style="Section.TLabel").pack(side="left")
    ttk.Label(header, text=f"v{VERSION}", style="Hint.TLabel").pack(side="right")
    ttk.Label(
        panel,
        text="KI Builder needs some\nsoftware dependencies",
        font=("TkDefaultFont", 20, "bold"),
        justify="left",
    ).pack(anchor="w", pady=(20, 10))
    description = ttk.Label(
        panel,
        style="Hint.TLabel",
        wraplength=355,
        text=(
            "Install Docker Desktop with administrator approval. KI Builder won’t enable startup at login."
            if sys.platform == "darwin" and package
            else "Download and open the official Docker Desktop installer. KI Builder won’t enable startup at login."
            if package
            else "Automatic installation isn’t available on this system. Set up Docker and Compose, then return here."
        ),
    )
    description.pack(anchor="w", pady=(0, 24))
    guide = ttk.Button(
        panel,
        text="Download & Install" if package else "Open installation guide",
        style="Build.TButton",
        command=install,
    )
    guide.pack(side="right")
    quit_button = ttk.Button(panel, text="Quit", command=quit_setup, padding=(16, 10))
    quit_button.pack(side="left")
    if package:
        ttk.Button(
            panel, text="Setup guide", command=lambda: webbrowser.open(docker_setup.GUIDE)
        ).pack(side="left", padx=6)
    guide.bind("<Return>", lambda _: guide.invoke())
    guide.focus_set()
    root.bind("<Escape>", lambda _: quit_setup())
    root.tk.call("tk::PlaceWindow", root, "center")


def main():
    root = tk.Tk()
    check_package = sys.argv[1:] == ["--check-package"]
    if not check_package and not docker_path():
        install_prompt(root)
        root.mainloop()
        return

    window = Window(root, start_docker=not check_package)
    if check_package:
        import tempfile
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
