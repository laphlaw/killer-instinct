"""Modal Windows workflow. Only the Tk thread confirms writes or touches widgets."""

from hashlib import sha256
from pathlib import Path
from queue import Empty, Queue
from threading import Thread
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import joey


class JoeyWindow:
    def __init__(self, parent, output):
        self.output = output
        self.events = Queue()
        self.busy = False
        window = self.window = tk.Toplevel(parent)
        window.title("Joey N64 • Conker reproduction cartridge")
        window.transient(parent)
        window.protocol("WM_DELETE_WINDOW", self.close)
        panel = ttk.Frame(window, padding=20)
        panel.pack(fill="both", expand=True)
        ttk.Label(panel, text="Flash an existing KI ROM", style="Section.TLabel").pack(anchor="w")
        ttk.Label(
            panel,
            wraplength=490,
            text=(
                "Insert your Conker reproduction cartridge into Joey and connect it to your PC. "
                "Then select your KI ROM to flash."
            ),
        ).pack(anchor="w", pady=6)
        self.erase = tk.BooleanVar(window, False)
        erase = ttk.Checkbutton(
            panel, text="Erase all EEPROM saves after verification", variable=self.erase
        )
        erase.pack(anchor="w", pady=(0, 6))
        flash = ttk.Button(
            panel, text="Flash existing ROM…", style="Build.TButton", command=self.select
        )
        flash.pack(anchor="w")
        ttk.Label(
            panel,
            wraplength=490,
            style="Hint.TLabel",
            text="Review the cartridge before writing. Keep Joey connected through verification and ejection.",
        ).pack(anchor="w", pady=6)
        self.controls = (erase, flash)
        self.status = ttk.Label(panel, text="Ready", wraplength=490)
        self.status.pack(anchor="w", pady=(12, 4))
        self.progress = ttk.Progressbar(panel, mode="determinate", maximum=100)
        self.progress.pack(fill="x")
        self.log = tk.Text(
            panel,
            width=65,
            height=8,
            state="disabled",
            wrap="word",
            background="#090f18",
            foreground="#afbed2",
            borderwidth=0,
            padx=8,
            pady=6,
        )
        self.log.pack(fill="both", expand=True, pady=(14, 0))
        window.grab_set()

    def close(self):
        if not self.busy:
            self.window.destroy()
        else:
            self.window.bell()

    def choose(self, title):
        return filedialog.askopenfilename(
            parent=self.window,
            title=title,
            initialdir=self.output,
            filetypes=[("Nintendo 64 ROM", "*.z64")],
        )

    def select(self):
        path = self.choose("Choose your KI ROM")
        if path:
            self.source = Path(path)
            self.run(joey.plan, self.source, self.report)

    def confirm(self, cart, data):
        digest = sha256(data).hexdigest()
        erase = self.erase.get()
        if messagebox.askyesno(
            "Overwrite this cartridge?",
            f"{self.source.name}\n{joey.warning(cart, erase)}\n\n"
            f"Final Joey SHA-256\n{digest}\n\n"
            "Only continue with a rewritable Conker reproduction cart.",
            icon="warning",
            default="no",
            parent=self.window,
        ):
            self.run(joey.flash, cart, data, digest, erase, self.report, self.transfer)
        else:
            self.status.configure(text="Cancelled. Nothing written.")

    def transfer(self, stage, done, total):
        self.events.put(("progress", (stage, done, total)))

    def report(self, text):
        self.events.put(("log", text))

    def run(self, operation, *args):
        self.progress.configure(value=0)
        self.busy = True
        for control in self.controls:
            control.configure(state="disabled")

        def worker():
            try:
                result = operation(*args)
                self.events.put(("confirm" if operation is joey.plan else "done", result))
            except Exception as error:
                self.events.put(("error", str(error)))

        self.report("Checking Joey…" if operation is joey.plan else "Starting…")
        Thread(target=worker).start()
        self.window.after(100, self.poll)

    def poll(self):
        while True:
            try:
                event, value = self.events.get_nowait()
            except Empty:
                self.window.after(100, self.poll)
                return
            if event == "progress":
                stage, done, total = value
                percent = done * 100 // total
                self.progress.configure(value=percent)
                self.status.configure(
                    text=f"{stage}  •  {percent}%  •  {done / 2**20:.1f} of {total / 2**20:g} MiB"
                )
                continue
            if event == "log":
                self.status.configure(text=value)
                self.log.configure(state="normal")
                self.log.insert("end", value + "\n")
                self.log.see("end")
                self.log.configure(state="disabled")
                continue
            self.busy = False
            for control in self.controls:
                control.configure(state="normal")
            if event == "confirm":
                self.confirm(*value)
            elif event == "error":
                self.status.configure(text="Stopped. Check the error before disconnecting.")
                self.progress.configure(value=0)
                messagebox.showerror("Joey stopped", value, parent=self.window)
            else:
                self.erase.set(False)
            return
