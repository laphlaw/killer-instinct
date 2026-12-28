"""File picker and live Docker build log for the N64 cartridge targets."""

from http.client import HTTPException
from pathlib import Path
from queue import Empty, Queue
import subprocess
import sys
from threading import Thread, Event
from time import monotonic
import tkinter as tk
from tkinter import filedialog, font, messagebox, ttk
import webbrowser

import announcer
from builder import Build, MENU_NAME, ROOT, TARGETS, docker_path
import builder_source
import game_releases
from builder_version import LABEL as BUILDER_VERSION
import docker_setup
from docker_session import DockerSession

VOICE_SLOTS = tuple(announcer.SLOTS)
FIELDS = (
    ("Boot and sound ROMs", "Choose kinst.zip", "*.zip"),
    ("Hard disk", "Choose kinst.chd or kinst.raw", "*.chd *.raw"),
    *((name, "", "*.wav *.flac *.aif *.aiff *.mp3 *.ogg") for name in announcer.SLOTS.values()),
)
BG, PANEL, TEXT, MUTED, ACCENT = "#101722", "#1c2839", "#f3f6fb", "#afbed2", "#64e5c1"


def checkbox_icon(root, checked):
    icon = tk.PhotoImage(master=root, width=20, height=16)
    icon.put(ACCENT if checked else MUTED, to=(0, 1, 14, 15))
    if checked:
        for x in range(10):
            y = 10 - abs(x - 3)
            icon.put(BG, to=(x + 2, y, x + 3, y + 2))
    else:
        icon.put(PANEL, to=(1, 2, 13, 14))
    return icon


def apply_theme(root):
    root.configure(bg=BG)
    style = ttk.Style(root)
    style.theme_use("clam")
    style.configure(".", font=("TkDefaultFont", 11), background=BG, foreground=TEXT)
    style.configure("TLabel", background=BG)
    # Setup and the main window share the same Tk theme after installation.
    if "KI.indicator" not in style.element_names():
        root.checkbox_icons = (checkbox_icon(root, False), checkbox_icon(root, True))
        empty, checked = root.checkbox_icons
        style.element_create("KI.indicator", "image", empty, ("selected", checked))
    style.layout(
        "TCheckbutton",
        [
            ("KI.indicator", {"side": "left"}),
            (
                "Checkbutton.focus",
                {"side": "left", "children": [("Checkbutton.label", {"sticky": "nswe"})]},
            ),
        ],
    )
    style.map("TCheckbutton", background=[("active", BG)], foreground=[("disabled", MUTED)])
    style.configure("Hint.TLabel", foreground=MUTED)
    style.configure("Section.TLabel", foreground=ACCENT, font=("TkDefaultFont", 10, "bold"))
    style.configure("TButton", background=PANEL, borderwidth=0, padding=(10, 6))
    style.configure(
        "Section.TButton",
        background=BG,
        foreground=ACCENT,
        font=("TkDefaultFont", 10, "bold"),
        padding=(0, 4),
    )
    style.map("Section.TButton", background=[("active", BG)], foreground=[("active", TEXT)])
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


def announcer_help(slot):
    reference = announcer.REFERENCES[slot]
    return (
        f"Unlocks the N64 menu option to change the {announcer.SLOTS[slot]} announcer.",
        "You must provide your own copy of the KI 2013 WAV files.",
        f"Tested KI (2013) recording\n{reference['source']['name']}\n\n"
        "Custom clips are welcome. Use them at your own risk. "
        f"Keep this clip within {reference['frames'] / announcer.RATE:.2f} seconds "
        "and 32 KiB after encoding.",
    )


def audio_tooltip(root):
    # Keep help inside the builder so it cannot leave a separate window behind.
    tip = tk.Canvas(root, bg=PANEL, borderwidth=0, highlightbackground=MUTED, highlightthickness=1)
    tip.bold = font.nametofont("TkDefaultFont").copy()
    tip.bold.configure(weight="bold")

    def dismiss(event):
        if event.widget is root or event.type != tk.EventType.Configure:
            tip.place_forget()

    for event in ("<Configure>", "<FocusOut>", "<Escape>", "<ButtonPress>"):
        root.bind(event, dismiss, add="+")
    return tip


def help_icon(parent, symbol, tip, show):
    icon = tk.Canvas(parent, width=18, height=18, bg=BG, highlightthickness=0, takefocus=True)
    icon.pack(side="left", padx=(6, 0))
    icon.create_oval(1, 1, 17, 17, outline=ACCENT)
    icon.create_text(9, 9, text=symbol, fill=ACCENT, font=("TkDefaultFont", 10, "bold"))

    def hide(event):
        tip.place_forget()
        if event.type == tk.EventType.KeyPress:
            return "break"

    for event in ("<Enter>", "<FocusIn>"):
        icon.bind(event, show)
    for event in ("<Leave>", "<FocusOut>", "<Escape>", "<Unmap>"):
        icon.bind(event, hide)


def audio_help(parent, text, tip):
    def show(event):
        icon = event.widget
        root = icon.winfo_toplevel()
        tip.delete("all")
        paragraphs = (text,) if isinstance(text, str) else text
        bottom = 10
        for i, paragraph in enumerate(paragraphs):
            item = tip.create_text(
                13,
                bottom + (8 if i else 0),
                anchor="nw",
                text=paragraph,
                fill=TEXT,
                font=tip.bold if i == 1 else "TkDefaultFont",
                width=360,
            )
            bottom = tip.bbox(item)[3]
        width = tip.bbox("all")[2] + 12
        tip.configure(width=width, height=bottom + 10)
        x = icon.winfo_rootx() - root.winfo_rootx()
        y = icon.winfo_rooty() - root.winfo_rooty()
        x = min(x, root.winfo_width() - width - 10)
        tip.place(x=max(8, x), y=max(bottom + 12, y - 5), anchor="sw")
        # Canvas.lift raises drawing items rather than the widget.
        tk.Misc.lift(tip)

    help_icon(parent, "?", tip, show)


def confirm_custom(root, slot, path):
    dialog = tk.Toplevel(root)
    dialog.withdraw()
    dialog.title("Unverified audio file")
    dialog.transient(root)
    dialog.resizable(False, False)
    panel = ttk.Frame(dialog, padding=20)
    panel.pack()
    name = announcer.SLOTS[slot]
    ttk.Label(panel, text=f"Use a custom {name} clip?", style="Section.TLabel").pack(anchor="w")
    ttk.Label(
        panel,
        wraplength=340,
        justify="left",
        text=(
            f"{path.name} doesn’t match the SHA-256 of the tested recording. "
            "Timing and volume may differ. KI Builder will still check the duration and size."
        ),
    ).pack(anchor="w", pady=(9, 18))
    approved = False

    def accept():
        nonlocal approved
        approved = True
        dialog.destroy()

    ttk.Button(panel, text="Use anyway", command=accept).pack(side="right")
    cancel = ttk.Button(panel, text="Cancel", command=dialog.destroy)
    cancel.pack(side="right", padx=8)
    dialog.bind("<Escape>", lambda _: dialog.destroy())
    dialog.tk.call("tk::PlaceWindow", dialog, "widget", root)
    dialog.deiconify()
    dialog.wait_visibility()
    dialog.grab_set()
    cancel.focus_set()
    root.wait_window(dialog)
    return approved


def confirm_quit(root):
    dialog = tk.Toplevel(root)
    dialog.withdraw()
    dialog.title("KI Builder")
    dialog.transient(root)
    dialog.resizable(False, False)
    panel = ttk.Frame(dialog, padding=20)
    panel.pack()
    ttk.Label(panel, text="Quit KI Builder?", font=("TkDefaultFont", 16, "bold")).pack(anchor="w")
    stop = tk.BooleanVar(dialog, value=True)
    ttk.Checkbutton(panel, text="Quit Docker too", variable=stop).pack(anchor="w", pady=(12, 20))
    choice = None

    def accept():
        nonlocal choice
        choice = stop.get()
        dialog.destroy()

    quit_button = ttk.Button(panel, text="Quit", style="Build.TButton", command=accept)
    quit_button.pack(side="right")
    ttk.Button(panel, text="Cancel", command=dialog.destroy).pack(side="right", padx=(0, 8))
    dialog.bind("<Escape>", lambda _: dialog.destroy())
    dialog.bind("<Return>", lambda _: accept())
    dialog.tk.call("tk::PlaceWindow", dialog, "widget", root)
    dialog.deiconify()
    dialog.wait_visibility()
    dialog.grab_set()
    quit_button.focus_set()
    root.wait_window(dialog)
    return choice


class Window:
    def __init__(self, root, start_docker=True):
        self.root = root
        self.events = Queue()
        self.job = None
        self.started_at = None
        self.starting = start_docker
        self.checking_release = start_docker and builder_source.FROZEN
        self.release = None
        self.closing = False
        self.session = DockerSession(docker_path(), lambda *event: self.events.put(event))
        self.files = [None] * len(FIELDS)
        self.narration_2025 = tk.BooleanVar(value=True)
        self.voices = {}
        self.controls = []
        self.labels = []
        root.title("KI Builder")
        root.protocol("WM_DELETE_WINDOW", self.close)
        if sys.platform == "darwin":
            root.createcommand("tk::mac::Quit", self.close)
        root.columnconfigure(0, weight=1)
        root.rowconfigure(0, weight=1)
        apply_theme(root)
        view = ttk.Frame(root, padding=(24, 18))
        view.grid(sticky="nsew")
        view.columnconfigure(1, weight=1)
        view.rowconfigure(11, weight=1)
        ttk.Label(view, text="Killer Instinct", font=("TkDefaultFont", 23, "bold")).grid(
            row=0, column=0, columnspan=3, sticky="w"
        )
        ttk.Label(
            view,
            text=f"KI Builder {BUILDER_VERSION}",
            style="Section.TLabel",
        ).grid(row=0, column=1, columnspan=3, sticky="e")
        ttk.Label(view, text="Build for").grid(row=1, column=0, sticky="w", pady=14)
        self.target = ttk.Combobox(view, values=list(TARGETS), state="readonly", width=38)
        self.target.current(0)
        self.target.grid(row=1, column=1, columnspan=3, sticky="ew", padx=(10, 0))
        self.target.bind("<<ComboboxSelected>>", lambda _: self.refresh())
        tip = audio_tooltip(root)
        ttk.Label(view, text="ARCADE FILES    /    v1.5d", style="Section.TLabel").grid(
            row=2, column=0, columnspan=4, sticky="w", pady=(9, 4)
        )
        self.features = ttk.Button(
            view, style="Section.TButton", command=self.toggle_features, cursor="hand2"
        )
        self.features.grid(row=5, column=0, columnspan=4, sticky="w", pady=(9, 4))
        self.voice_enabled = {slot: tk.BooleanVar(value=False) for slot in VOICE_SLOTS}
        voice_checks = []
        caption_width = 0
        for i, (name, hint, _) in enumerate(FIELDS):
            row = (3, 4, 6, 7)[i]
            caption = ttk.Frame(view)
            caption.grid(row=row, column=0, sticky="w")
            if i < 2:
                ttk.Label(caption, text=name).pack(side="left")
            else:
                slot = VOICE_SLOTS[i - 2]
                check = ttk.Checkbutton(
                    caption,
                    text=f"Include Alt. {name} Announcer",
                    variable=self.voice_enabled[slot],
                    command=lambda i=i: self.toggle_voice(i),
                )
                check.pack(side="left")
                voice_checks.append(check)
                audio_help(caption, announcer_help(slot), tip)
                caption_width = max(
                    caption_width, sum(w.winfo_reqwidth() for w in caption.winfo_children()) + 6
                )
            label = ttk.Label(view, text=hint, style="Hint.TLabel", width=33)
            label.grid(row=row, column=1, sticky="ew", padx=10)
            self.labels.append(label)
            for col, title, action in [
                (2, "Choose…", self.pick),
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
        self.controls.extend(voice_checks)
        narration = ttk.Frame(view)
        narration.grid(row=8, column=0, columnspan=4, sticky="w", pady=(7, 0))
        self.year_checkbox = ttk.Checkbutton(
            narration, text="Change Ultra 64 Release Year", variable=self.narration_2025
        )
        self.year_checkbox.pack(side="left")
        self.controls.append(self.year_checkbox)
        audio_help(
            narration,
            "Changes the spoken year in the Ultra 64 announcement to 2025. "
            "Uncheck to keep the original 1995 recording.",
            tip,
        )
        # Keep the file columns aligned and the window width stable when folded.
        view.columnconfigure(0, minsize=caption_width)
        self.feature_widgets = [widget for row in (6, 7, 8) for widget in view.grid_slaves(row=row)]
        self.include_menu = tk.BooleanVar(value=False)
        self.menu_row = ttk.Frame(view)
        self.menu_row.grid(row=9, column=0, columnspan=4, sticky="w", pady=(7, 0))
        menu_check = ttk.Checkbutton(
            self.menu_row,
            text="Include patched SummerCart64 menu (v0.4.0)",
            variable=self.include_menu,
        )
        menu_check.pack(side="left")
        self.controls.append(menu_check)
        audio_help(
            self.menu_row,
            (
                "Fixes a compatibility issue that can prevent Killer Instinct from launching "
                "on SummerCart64. KI Builder downloads and patches menu v0.4.0 for you.",
                "If your current menu works, you can skip this option.",
                "Power off the N64 and back up the SD card’s sc64menu.n64. From the output "
                "folder, copy Killer-Instinct.z64 and sc64menu.n64 to the top level of the "
                "card, replacing the old menu.",
            ),
            tip,
        )
        self.set_features_visible(False)
        actions = ttk.Frame(view)
        actions.grid(row=10, column=0, columnspan=4, pady=(12, 0))
        self.start = ttk.Button(actions, style="Build.TButton", command=self.build)
        self.release_note = ttk.Label(actions, style="Hint.TLabel")
        self.start.grid(row=0, column=0, padx=(0, 8))
        self.stop = ttk.Button(actions, text="Cancel", command=self.cancel, state="disabled")
        self.stop.grid(row=0, column=1)
        self.open = ttk.Button(actions, text="Open output folder", command=self.open_output)
        self.build_details = ttk.Frame(view)
        self.build_details.columnconfigure(0, weight=1)
        self.build_details.rowconfigure(3, weight=1)
        meter = ttk.Frame(self.build_details)
        meter.grid(row=0, column=0, columnspan=2, sticky="ew", pady=(12, 7))
        self.estimate = ttk.Label(meter, style="Section.TLabel", text="0%", width=9)
        self.estimate.pack(side="left")
        self.elapsed = ttk.Label(meter, style="Hint.TLabel", text="Elapsed  00:00")
        self.elapsed.pack(side="right", padx=(12, 0))
        self.progress = ttk.Progressbar(meter, mode="determinate", length=1)
        self.progress.pack(fill="x", expand=True)
        self.status = ttk.Label(self.build_details, wraplength=590)
        self.status.grid(row=1, column=0, columnspan=2, sticky="w")
        ttk.Label(self.build_details, text="BUILD LOG", style="Section.TLabel").grid(
            row=2, column=0, sticky="w", pady=(8, 4)
        )
        self.log = tk.Text(
            self.build_details,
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
        self.log.grid(row=3, column=0, sticky="nsew")
        scroll = ttk.Scrollbar(self.build_details, command=self.log.yview)
        scroll.grid(row=3, column=1, sticky="nse")
        self.log.configure(yscrollcommand=scroll.set)
        for i, candidates in enumerate([["kinst.zip"], ["kinst.chd", "kinst.raw"]]):
            for name in candidates:
                path = ROOT / "roms" / name
                if path.is_file():
                    self.files[i] = path
                    break
        self.refresh()
        root.after(100, self.poll)
        if self.checking_release:
            Thread(target=self.check_release, daemon=True).start()
        if start_docker:
            Thread(target=self.start_session, daemon=True).start()

    def toggle_features(self):
        self.set_features_visible(not self.features_visible)

    def set_features_visible(self, visible):
        self.features_visible = visible
        self.features.configure(text=("▼" if visible else "▶") + "  OPTIONAL FEATURES")
        for widget in self.feature_widgets:
            if visible:
                widget.grid()
            else:
                widget.grid_remove()

        self.refresh_menu()

    def refresh_menu(self):
        summer = TARGETS[self.target.get()][0] == "summercart"
        if not summer:
            self.include_menu.set(False)
        if self.features_visible and summer:
            self.menu_row.grid()
        else:
            self.menu_row.grid_remove()

    def check_release(self):
        selection = game_releases.select(
            ROOT, builder_source.RELEASE, pinned="--pinned" in sys.argv[1:]
        )
        self.events.put(("release", selection))

    def start_session(self):
        self.session.start()
        self.events.put(("initialized", ""))

    def toggle_voice(self, index):
        slot = VOICE_SLOTS[index - 2]
        if self.voice_enabled[slot].get() and slot not in self.voices:
            self.voice_enabled[slot].set(False)
            self.pick(index)
        else:
            self.refresh()

    def pick(self, index):
        name, _, patterns = FIELDS[index]
        types = [(name, patterns)]
        if index < 2:
            types.append(("All files", "*"))
        chosen = filedialog.askopenfilename(parent=self.root, title=name, filetypes=types)
        if chosen:
            path = Path(chosen)
            if index >= 2:
                slot = VOICE_SLOTS[index - 2]
                try:
                    digest = announcer.inspect_clip(slot, path)
                except (OSError, ValueError) as exc:
                    messagebox.showerror("Invalid announcer clip", str(exc), parent=self.root)
                    return
                if digest != announcer.REFERENCES[slot]["source"]["sha256"]:
                    if not confirm_custom(self.root, slot, path):
                        return
                self.voices[slot] = (path, digest)
                self.voice_enabled[slot].set(True)
            self.files[index] = path
            self.refresh()

    def clear(self, index):
        if index >= 2:
            slot = VOICE_SLOTS[index - 2]
            self.voices.pop(slot, None)
            self.voice_enabled[slot].set(False)
        self.files[index] = None
        self.refresh()

    def refresh(self):
        self.refresh_menu()
        for i, path in enumerate(self.files):
            label = path.name if path else FIELDS[i][1]
            included = i < 2 or self.voice_enabled[VOICE_SLOTS[i - 2]].get()
            side = 16
            self.labels[i].configure(
                text=label if len(label) <= 2 * side + 1 else label[:side] + "…" + label[-side:],
                foreground=TEXT if path and included else MUTED,
            )
            self.controls[i * 2 + 1].configure(state="normal" if path else "disabled")
        self.open.configure(state="normal" if (ROOT / "output").is_dir() else "disabled")
        version = self.release["version"] if self.release else builder_source.VERSION
        ready = all(self.files[:2]) and not self.starting and not self.checking_release
        self.start.configure(
            text="Checking releases…"
            if self.checking_release
            else f"Build Killer Instinct v{version}",
            state="normal" if ready else "disabled",
        )
        message = (
            "Ready to build. The first build can take several minutes."
            if ready
            else "Choose both arcade files to continue."
        )
        if self.starting:
            message = "Checking Docker in the background…"
        self.status.configure(text=message, foreground=TEXT)

    def open_output(self, rom=None):
        folder = str(rom.parent if rom else ROOT / "output")
        if sys.platform == "win32":
            command = ["explorer.exe", "/select,", str(rom)] if rom else ["explorer.exe", folder]
        else:
            command = ["open", "-R", str(rom)] if rom else ["open", folder]
        try:
            subprocess.Popen(command, env=docker_setup.external_env())
        except OSError as exc:
            messagebox.showwarning(
                "Could not open output folder", f"{folder}\n\n{exc}", parent=self.root
            )

    def build(self):
        job = Build(
            self.target.get(),
            self.files[:2],
            self.session.send,
            self.session,
            voices={
                slot: clip for slot, clip in self.voices.items() if self.voice_enabled[slot].get()
            },
            narration_2025=self.narration_2025.get(),
            include_menu=self.include_menu.get(),
            release=self.release,
        )
        existing = [p.name for p in (job.output, job.menu_output) if p and p.exists()]
        if existing and not messagebox.askyesno(
            "Replace output?", f"Replace {' and '.join(existing)} after a successful build?"
        ):
            return
        self.job = job
        self.open.grid_remove()
        self.status.configure(text="Checking Docker and Compose…", foreground=TEXT)
        self.build_details.grid(row=11, column=0, columnspan=4, sticky="nsew")
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")
        for widget in self.controls + [self.start, self.target]:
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
            stop = confirm_quit(self.root)
            if stop is None:
                self.closing = False
            elif stop:
                self.root.withdraw()
                Thread(target=self.finish_session, daemon=True).start()
            else:
                self.root.destroy()

    def finish_session(self):
        self.session.finish(requested=True)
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
            elif kind == "release":
                self.release, note = value
                self.checking_release = False
                if note:
                    self.release_note.configure(text=note)
                    self.release_note.grid(row=2, column=0, columnspan=2, pady=(6, 0))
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
                job = self.job
                self.job = None
                if kind == "ready":
                    self.progress.configure(value=100)
                    self.estimate.configure(text="100%")
                self.stop.configure(state="disabled")
                self.target.configure(state="readonly")
                for control in self.controls:
                    control.configure(state="normal")
                self.refresh()
                if kind == "ready":
                    self.open.grid(row=1, column=0, columnspan=2, pady=(8, 0))
                    self.open_output(Path(value))
                    value = f"Ready!  {Path(value).name}"
                    if job.menu_output:
                        value += f" and {MENU_NAME}"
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
                guide.configure(text="Waiting…")
                check()
                return
            description.configure(text="Installation could not start. Try again.")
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
    ttk.Label(panel, text="Killer Instinct Builder", font=("TkDefaultFont", 20, "bold")).pack(
        anchor="w", pady=(0, 8)
    )
    info = ttk.Frame(panel)
    info.pack(anchor="w", pady=(0, 22))
    description = ttk.Label(
        info,
        style="Hint.TLabel",
        wraplength=300,
        text="Before we start, KI Builder requires Docker Desktop."
        if package
        else "Before we start, KI Builder requires Docker and Compose.",
    )
    description.pack(side="left")
    tip = tk.Label(
        panel,
        bg=PANEL,
        fg=TEXT,
        font=("TkDefaultFont", 10),
        justify="left",
        padx=8,
        pady=5,
        highlightbackground=MUTED,
        highlightthickness=1,
        text="Docker runs the tools needed to build your ROM in an isolated environment on your computer. "
        "This one-time setup makes future Killer Instinct updates much easier.",
    )

    def show_info(event):
        tip.configure(wraplength=panel.winfo_width() - 40)
        tip.place(x=panel.winfo_width() // 2, y=info.winfo_y() - 4, anchor="s", bordermode="ignore")
        tip.lift()

    help_icon(info, "i", tip, show_info)
    actions = ttk.Frame(panel)
    actions.pack(fill="x")
    guide = ttk.Button(
        actions,
        text="Install Docker" if package else "Open installation guide",
        style="Build.TButton",
        command=install,
    )
    guide.pack(side="right")
    quit_button = ttk.Button(actions, text="Quit", command=quit_setup, padding=(16, 9))
    quit_button.pack(side="right", padx=(0, 8))
    guide.bind("<Return>", lambda _: guide.invoke())
    guide.focus_set()

    def escape(event):
        if tip.winfo_ismapped():
            tip.place_forget()
        else:
            quit_setup()

    root.bind("<Escape>", escape)
    root.tk.call("tk::PlaceWindow", root, "center")


def main():
    if sys.platform not in ("darwin", "win32"):
        sys.exit("KI Builder requires macOS or Windows.")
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
