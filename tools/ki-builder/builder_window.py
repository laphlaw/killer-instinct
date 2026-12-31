"""File picker and live build log for the N64 cartridge targets."""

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
import asset_folder
from builder import Build, MENU_NAME, ROOT, TARGETS, docker_path
import builder_source
import game_releases
import mac_tools
from builder_version import WINDOW_TITLE
import docker_setup
from docker_session import DockerSession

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
    style.layout("Method.TRadiobutton", style.layout("TButton"))
    style.configure("Method.TRadiobutton", background=PANEL, padding=(16, 7), anchor="center")
    style.map(
        "Method.TRadiobutton",
        background=[("selected", ACCENT), ("active", "#31445f")],
        foreground=[("disabled", MUTED), ("selected", BG)],
    )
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
    return (
        f"Include the KI 2013 {announcer.SLOTS[slot]} recording as an in-game announcer option.",
        f"The file it’s looking for is {announcer.REFERENCES[slot]['source']['name']}",
        "This box is checked automatically when the recording is found. "
        "If it’s disabled, add the recording to your asset folder and select the folder again.",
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
        # Covering the icon triggers Leave and Enter repeatedly on macOS.
        right = x + icon.winfo_width() + 6
        height = bottom + 12
        if y < height + 5 and right + width + 10 <= root.winfo_width():
            top = min(y - height // 2, root.winfo_height() - height - 6)
            tip.place(x=right, y=max(6, top), anchor="nw")
        else:
            left = min(x, root.winfo_width() - width - 10)
            tip.place(x=max(8, left), y=y - 5, anchor="sw")
        # Canvas.lift raises drawing items rather than the widget.
        tk.Misc.lift(tip)

    help_icon(parent, "?", tip, show)


def show_shutdown(root):
    overlay = ttk.Frame(root, takefocus=True)
    overlay.place(x=0, y=0, relwidth=1, relheight=1)
    overlay.lift()
    overlay.focus_set()
    overlay.grab_set()
    overlay.bind("<KeyPress>", lambda _: "break")

    center = ttk.Frame(overlay)
    center.place(relx=0.5, rely=0.5, anchor="center")
    spinner = tk.Canvas(center, width=40, height=40, bg=BG, highlightthickness=0)
    spinner.pack()
    spinner.create_oval(4, 4, 36, 36, outline=PANEL, width=4)
    arc = spinner.create_arc(4, 4, 36, 36, style="arc", extent=100, outline=ACCENT, width=4)
    ttk.Label(
        center, text="Closing Docker and KI Builder…", font=("TkDefaultFont", 13, "bold")
    ).pack(pady=(12, 0))

    def rotate():
        spinner.itemconfigure(arc, start=-(monotonic() * 360 % 360))
        spinner.after(33, rotate)

    rotate()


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


def last_method():
    try:
        if (ROOT / "build/method.txt").read_text().strip() == "docker":
            return "docker"
    except (OSError, ValueError):
        pass
    return "native"


class Window:
    def __init__(self, root, check_releases=True):
        self.root = root
        self.events = Queue()
        self.job = None
        self.started_at = None
        self.checking_release = check_releases and builder_source.FROZEN
        self.release = None
        self.closing = False
        self.session = None
        self.selection = None
        self.scanning = False
        self.narration_2025 = tk.BooleanVar(value=True)
        self.controls = []
        root.title(WINDOW_TITLE)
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
        self.method = tk.StringVar(value=last_method())
        ttk.Label(view, text="Build method").grid(row=0, column=0, sticky="w")
        methods = ttk.Frame(view)
        methods.grid(row=0, column=1, columnspan=3, sticky="ew", padx=(10, 0))
        for name in ("native", "docker"):
            button = ttk.Radiobutton(
                methods,
                text=name.title(),
                value=name,
                variable=self.method,
                command=self.change_method,
                style="Method.TRadiobutton",
            )
            button.pack(side="left", fill="x", expand=True, padx=(0, 3))
            self.controls.append(button)
        self.method_hint = ttk.Label(view, style="Hint.TLabel", wraplength=580)
        self.method_hint.grid(row=3, column=0, columnspan=4, sticky="w", pady=(9, 0))
        ttk.Label(view, text="Build for").grid(row=1, column=0, sticky="w", pady=(7, 14))
        self.target = ttk.Combobox(view, values=list(TARGETS), state="readonly", width=38)
        self.target.current(0)
        self.target.grid(row=1, column=1, columnspan=3, sticky="ew", padx=(10, 0))
        self.target.bind("<<ComboboxSelected>>", lambda _: self.refresh())
        tip = audio_tooltip(root)
        assets = ttk.Frame(view)
        assets.grid(row=2, column=0, sticky="w")
        ttk.Label(assets, text="Asset folder").pack(side="left")
        audio_help(
            assets,
            (
                "Choose one folder containing your arcade files, soundtracks and announcer "
                "recordings. Subfolders and ZIP files are scanned automatically.",
                "Required for N64: KI v1.5d ROMs and hard disk.",
                "KI 2013 announcer recordings are optional. KI2 stages and remastered "
                "soundtracks are exclusive to desktop builds.",
            ),
            tip,
        )
        self.folder_label = ttk.Label(view, style="Hint.TLabel", width=33)
        self.folder_label.bind(
            "<Configure>",
            lambda event: self.folder_label.configure(wraplength=max(1, event.width - 4)),
        )
        self.folder_label.grid(row=2, column=1, sticky="ew", padx=10)
        self.folder_button = ttk.Button(view, text="Choose folder…", command=self.pick_folder)
        self.folder_button.grid(row=2, column=2, columnspan=2, sticky="ew", padx=(5, 0), pady=3)
        self.features = ttk.Button(
            view, style="Section.TButton", command=self.toggle_features, cursor="hand2"
        )
        self.features.grid(row=5, column=0, columnspan=4, sticky="w", pady=(9, 4))
        self.controls.append(self.folder_button)
        self.voice_enabled = {}
        self.voice_checks = {}
        caption_width = 0
        for row, (slot, name) in enumerate(announcer.SLOTS.items(), 6):
            caption = ttk.Frame(view)
            caption.grid(row=row, column=0, sticky="w", pady=(7, 0))
            self.voice_enabled[slot] = tk.BooleanVar(value=False)
            check = ttk.Checkbutton(
                caption,
                text=f"Include Alt. {name} Announcer",
                variable=self.voice_enabled[slot],
            )
            check.pack(side="left")
            self.voice_checks[slot] = check
            self.controls.append(check)
            audio_help(caption, announcer_help(slot), tip)
            caption_width = max(
                caption_width, sum(w.winfo_reqwidth() for w in caption.winfo_children()) + 6
            )
        narration = ttk.Frame(view)
        narration.grid(row=8, column=0, columnspan=4, sticky="w", pady=(7, 0))
        self.year_checkbox = ttk.Checkbutton(
            narration, text="Change Ultra 64 Release Year", variable=self.narration_2025
        )
        self.year_checkbox.pack(side="left")
        self.controls.append(self.year_checkbox)
        audio_help(
            narration,
            "Use 2025 for the spoken year in the Ultra 64 intro. "
            "Uncheck this box to keep the original 1995 recording.",
            tip,
        )
        # Keep the file columns aligned and the window width stable when folded.
        view.columnconfigure(0, minsize=caption_width)
        self.feature_widgets = [widget for row in (6, 7, 8) for widget in view.grid_slaves(row=row)]
        self.include_menu = tk.BooleanVar(value=False)
        self.menu_row = ttk.Frame(view)
        self.menu_row.grid(row=9, column=0, columnspan=4, sticky="w", pady=(7, 0))
        self.menu_check = ttk.Checkbutton(
            self.menu_row,
            text="Include patched SummerCart64 menu (v0.4.0)",
            variable=self.include_menu,
        )
        self.menu_check.pack(side="left")
        self.controls.append(self.menu_check)
        audio_help(
            self.menu_row,
            (
                "If Killer Instinct won’t launch on SummerCart64, select this option to "
                "download menu v0.4.0 and apply the launch fix automatically.",
                "Power off the N64 and back up sc64menu.n64 on your SD card.",
                "Copy Killer-Instinct.z64 and sc64menu.n64 from the output folder to the "
                "top level of the SD card. Replace the old menu file when prompted.",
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
        if sys.platform == "win32":
            from joey_window import JoeyWindow

            joey_button = ttk.Button(
                actions, text="Joey N64…", command=lambda: JoeyWindow(root, ROOT / "output")
            )
            joey_button.grid(row=0, column=2, padx=(8, 0))
            self.controls.append(joey_button)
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
        self.refresh()
        root.after(100, self.poll)
        if self.checking_release:
            Thread(target=self.check_release, daemon=True).start()

    def toggle_features(self):
        self.set_features_visible(not self.features_visible)

    def change_method(self):
        try:
            (ROOT / "build").mkdir(parents=True, exist_ok=True)
            (ROOT / "build/method.txt").write_text(self.method.get())
        except OSError:
            pass  # A read-only preference directory shouldn't block a build.
        self.refresh()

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
        self.menu_check.configure(state="normal" if summer else "disabled")
        if self.features_visible and summer:
            self.menu_row.grid()
        else:
            self.menu_row.grid_remove()

    def check_release(self):
        selection = game_releases.select(
            ROOT, builder_source.RELEASE, pinned="--pinned" in sys.argv[1:]
        )
        self.events.put(("release", selection))

    def pick_folder(self):
        chosen = filedialog.askdirectory(parent=self.root, title="Choose KI assets", mustexist=True)
        if not chosen:
            return
        self.scanning = True
        self.refresh()
        Thread(target=self.scan_folder, args=(Path(chosen),), daemon=True).start()

    def scan_folder(self, folder):
        try:
            selection = asset_folder.Selection(folder)
        except Exception as exc:
            # Always release the UI after a worker failure, including ZIP decoder errors.
            self.events.put(("folder-error", str(exc)))
        else:
            self.events.put(("folder", selection))

    def finish_scan(self, selection):
        self.scanning = False
        if self.selection:
            self.selection.close()
        self.selection = selection
        for slot, enabled in self.voice_enabled.items():
            enabled.set(selection is not None and slot in selection.voices)
        if selection:
            self.set_features_visible(True)
        for control in self.controls:
            control.configure(state="normal")
        self.refresh()

    def refresh(self):
        self.refresh_menu()
        if self.method.get() == "docker":
            hint = "Uses Docker Compose. You can set up Docker when you start the build."
        elif sys.platform == "darwin":
            hint = "Builds on your Mac without Docker. First use needs Homebrew and Apple’s command line tools."
        else:
            hint = "Downloads and reuses build tools on this computer. No Docker required."
        self.method_hint.configure(text=hint)
        for slot, check in self.voice_checks.items():
            available = self.selection is not None and slot in self.selection.voices
            check.configure(state="normal" if available else "disabled")
        self.folder_label.configure(
            text=str(self.selection.folder) if self.selection else "No folder selected",
            foreground=TEXT if self.selection else MUTED,
        )
        if self.scanning:
            self.folder_label.configure(text="Searching for KI files…")
            for control in self.controls + [self.start]:
                control.configure(state="disabled")
            return
        self.open.configure(state="normal" if (ROOT / "output").is_dir() else "disabled")
        version = self.release["version"] if self.release else builder_source.VERSION
        ready = self.selection is not None and not self.checking_release
        self.start.configure(
            text="Checking releases…"
            if self.checking_release
            else f"Build Killer Instinct v{version}",
            state="normal" if ready else "disabled",
        )
        message = (
            "Ready to build. The first build can take several minutes."
            if ready
            else "Choose an asset folder to continue."
        )
        self.status.configure(text=message, foreground=TEXT)

    def open_output(self, rom=None):
        folder = str(rom.parent if rom else ROOT / "output")
        if sys.platform == "win32":
            command = ["explorer.exe", "/select,", str(rom)] if rom else ["explorer.exe", folder]
        elif sys.platform == "linux":
            command = ["xdg-open", folder]
        else:
            command = ["open", "-R", str(rom)] if rom else ["open", folder]
        try:
            subprocess.Popen(command, env=docker_setup.external_env())
        except OSError as exc:
            messagebox.showwarning(
                "Could not open output folder", f"{folder}\n\n{exc}", parent=self.root
            )

    def build(self):
        if self.job or self.scanning or self.checking_release or self.selection is None:
            return
        method = self.method.get()
        mac_install = []
        if method == "native" and sys.platform == "darwin":
            try:
                mac_install = mac_tools.install_command()
            except ValueError as exc:
                messagebox.showerror("Mac build tools", str(exc), parent=self.root)
                return
            if mac_install and not messagebox.askyesno(
                "Install Mac build tools?",
                "Install these packages with Homebrew before building?\n\n" + " ".join(mac_install),
                parent=self.root,
            ):
                return
        if method == "docker" and not self.session:
            docker = docker_path()
            if not docker:
                dialog = tk.Toplevel(self.root)
                dialog.transient(self.root)
                install_prompt(dialog, self.build)
                dialog.grab_set()
                return
            self.session = DockerSession(docker, lambda *event: self.events.put(event))
        job = Build(
            self.target.get(),
            self.selection.arcade,
            lambda *event: self.events.put(event),
            self.session if method == "docker" else None,
            method=method,
            mac_install=mac_install,
            voices={
                slot: clip
                for slot, clip in self.selection.voices.items()
                if self.voice_enabled[slot].get()
            },
            narration_2025=self.narration_2025.get(),
            include_menu=self.include_menu.get(),
            release=self.release,
        )
        self.job = job
        self.open.grid_remove()
        self.status.configure(text=f"Preparing {method.title()} build…", foreground=TEXT)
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
        elif self.session is None or sys.platform == "linux":
            self.root.destroy()
        elif not self.closing:
            self.closing = True
            stop = confirm_quit(self.root)
            if stop is None:
                self.closing = False
            elif stop:
                show_shutdown(self.root)
                Thread(target=self.finish_session, daemon=True).start()
            else:
                self.root.destroy()

    def finish_session(self):
        try:
            self.session.finish(requested=True)
        finally:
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
            if kind in ("folder", "folder-error"):
                self.finish_scan(value if kind == "folder" else None)
                if kind == "folder-error":
                    messagebox.showerror("Cannot load asset folder", value, parent=self.root)
            elif kind == "docker-focus":
                if self.job and not self.job.cancel.is_set() and self.root.state() == "normal":
                    self.root.lift()
                    self.root.focus_force()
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


def install_prompt(root, resume):
    package = docker_setup.installer()
    cancel = Event()
    events = Queue()

    def fetch():
        try:
            path = docker_setup.download(
                package,
                ROOT / "build/installers",
                cancel,
                lambda sizes: events.put(("progress", sizes)),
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
            root.destroy()
            resume()
        else:
            root.after(2000, check)

    def poll():
        while not events.empty():
            kind, value = events.get_nowait()
            if kind == "progress":
                received, total = value
                size = f"{received / 1_000_000:,.1f} MB"
                if total:
                    if str(meter["mode"]) != "determinate":
                        meter.stop()
                        meter.configure(mode="determinate")
                    meter.configure(value=100 * received / total)
                    size += f" of {total / 1_000_000:,.1f} MB  ({100 * received // total}%)"
                elif str(meter["mode"]) == "determinate":
                    meter.configure(mode="indeterminate")
                    meter.start()
                description.configure(text=f"Downloading Docker Desktop…\n{size}")
                continue
            meter.stop()
            meter.pack_forget()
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
                    text="Complete any Docker Desktop setup prompts. Setup will resume automatically."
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
        meter.configure(mode="indeterminate", value=0)
        meter.pack(before=actions, fill="x", pady=(0, 18))
        meter.start()
        Thread(target=fetch, daemon=True).start()
        root.after(150, poll)

    def quit_setup():
        if quit_button.instate(["disabled"]):
            return
        cancel.set()
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", quit_setup)
    root.title(WINDOW_TITLE)
    root.resizable(False, False)
    root.configure(bg=BG)
    panel = ttk.Frame(root, padding=(28, 24))
    panel.pack()
    ttk.Label(panel, text="Killer Instinct Builder", font=("TkDefaultFont", 20, "bold")).pack(
        anchor="w", pady=(0, 8)
    )
    description = ttk.Label(
        panel,
        style="Hint.TLabel",
        wraplength=300,
        text="Set up Docker for this build, or go back and choose Native.",
    )
    description.pack(anchor="w", pady=(0, 14))
    meter = ttk.Progressbar(panel, length=300, maximum=100)
    actions = ttk.Frame(panel)
    actions.pack(fill="x")
    guide = ttk.Button(
        actions,
        text="Install Docker" if package else "Open installation guide",
        style="Build.TButton",
        command=install,
    )
    guide.pack(side="right")
    quit_button = ttk.Button(actions, text="Back", command=quit_setup, padding=(16, 9))
    quit_button.pack(side="right", padx=(0, 8))
    guide.bind("<Return>", lambda _: guide.invoke())
    guide.focus_set()

    root.bind("<Escape>", lambda _: quit_setup())
    root.tk.call("tk::PlaceWindow", root, "center")


def main():
    if sys.platform not in ("darwin", "win32", "linux"):
        sys.exit("KI Builder requires macOS, Windows or Linux.")
    root = tk.Tk()
    check_package = sys.argv[1:] in (["--check-package"], ["--check-package", "--offline"])
    if check_package:
        root.withdraw()
    window = Window(root, check_releases=not check_package)
    if check_package:
        import tempfile

        import native_source
        from builder_source import RELEASE, checkout

        root.update()
        assert window.target.get() in TARGETS
        for method in ("docker", "native"):
            window.method.set(method)
            window.refresh()
            assert window.menu_check.instate(["!disabled"])
        root.destroy()
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            offline = "--offline" in sys.argv
            source = checkout(
                ROOT if offline else work, work, RELEASE, lambda *_: None, Event(), offline=offline
            )
            assert (source / "compose.yaml").is_file()
            native_source.prepare(source, RELEASE)
            assert (source / ".ki-native.zip").is_file()
        return
    root.mainloop()
