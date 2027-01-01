"""Tkinter interface for the builder."""
import os
import queue
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from . import __version__, ffmpeg
from .pipeline import BuildError, build, check_payload, default_payload_dir, verify
from .ps2disc import DiscError

TITLE = 'AoE2 Dreamcast Builder %s' % __version__
NOTICE = ('Bring Your Own Game: select the disc image of your own original copy of '
          'Age of Empires II (PS2, PAL SLES-50282). No game files are included.')


class App:
    def __init__(self, root, source=None):
        self.root, self.events = root, queue.Queue()
        self.source, self.output = tk.StringVar(), tk.StringVar()
        self.status, self.intros = tk.StringVar(value='Select your PS2 disc image.'), tk.BooleanVar(value=True)
        self.valid = False
        root.title(TITLE)
        root.minsize(620, 420)
        frame = ttk.Frame(root, padding=12)
        frame.pack(fill='both', expand=True)
        frame.columnconfigure(1, weight=1)
        ttk.Label(frame, text=NOTICE, wraplength=590, justify='left').grid(
            row=0, column=0, columnspan=3, sticky='w', pady=(0, 10))

        ttk.Label(frame, text='1. PS2 image (.iso/.bin):').grid(row=1, column=0, sticky='w')
        ttk.Entry(frame, textvariable=self.source).grid(row=1, column=1, sticky='ew', padx=6)
        self.browse = ttk.Button(frame, text='Browse...', command=self.pick_source)
        self.browse.grid(row=1, column=2)

        ttk.Label(frame, text='2. Output CDI:').grid(row=2, column=0, sticky='w', pady=6)
        ttk.Entry(frame, textvariable=self.output).grid(row=2, column=1, sticky='ew', padx=6)
        ttk.Button(frame, text='Save as...', command=self.pick_output).grid(row=2, column=2)

        ttk.Checkbutton(frame, text='Include intro movies (uses FFmpeg)',
                        variable=self.intros).grid(row=3, column=1, sticky='w')
        self.start = ttk.Button(frame, text='3. Build disc.cdi', command=self.start_build,
                                state='disabled')
        self.start.grid(row=4, column=0, columnspan=3, pady=8)
        self.bar = ttk.Progressbar(frame, maximum=1000)
        self.bar.grid(row=5, column=0, columnspan=3, sticky='ew')
        ttk.Label(frame, textvariable=self.status).grid(row=6, column=0, columnspan=3, sticky='w')
        self.log = tk.Text(frame, height=12, state='disabled')
        self.log.grid(row=7, column=0, columnspan=3, sticky='nsew', pady=(6, 0))
        frame.rowconfigure(7, weight=1)
        ttk.Label(frame, text='Developed by Javier Bule - github.com/javierbule/aoe2-dc-recomp',
                  foreground='gray').grid(row=8, column=0, columnspan=3, sticky='w', pady=(6, 0))

        try:
            check_payload(default_payload_dir())
        except BuildError as exc:
            self.write(str(exc))
        if source:
            self.set_source(source)
        root.after(100, self.poll)

    def write(self, text):
        self.log.configure(state='normal')
        self.log.insert('end', text + '\n')
        self.log.see('end')
        self.log.configure(state='disabled')

    def pick_source(self):
        path = filedialog.askopenfilename(
            title='Select your Age of Empires II PS2 disc image',
            filetypes=[('PS2 disc images', '*.iso *.ISO *.bin *.BIN'), ('All files', '*')])
        if path:
            self.set_source(path)

    def pick_output(self):
        path = filedialog.asksaveasfilename(title='Save Dreamcast image', initialfile='disc.cdi',
                                            defaultextension='.cdi',
                                            filetypes=[('DiscJuggler image', '*.cdi')])
        if path:
            self.output.set(path)

    def pick_ffmpeg(self):
        """The FFmpeg chosen by the person, if it will do, or None."""
        path = filedialog.askopenfilename(title='Select the FFmpeg program')
        if not path:
            return None
        try:
            return ffmpeg.check(path)
        except ffmpeg.FFmpegError as exc:
            self.write('ERROR: %s' % exc)
            messagebox.showerror(TITLE, str(exc))
            return None

    def set_source(self, path):
        self.source.set(path)
        if not self.output.get():
            self.output.set(os.path.join(os.path.dirname(os.path.abspath(path)), 'disc.cdi'))
        try:
            serial = verify(path)
        except (DiscError, OSError) as exc:
            self.valid = False
            self.status.set('Invalid image.')
            self.write('ERROR: %s' % exc)
            messagebox.showerror(TITLE, str(exc))
        else:
            self.valid = True
            self.status.set('Valid PS2 disc: %s. Ready to build.' % serial)
            self.write('Verified %s (%s)' % (os.path.basename(path), serial))
        self.start.configure(state='normal' if self.valid else 'disabled')

    def start_build(self):
        if not self.valid or not self.output.get():
            return
        output = self.output.get()
        if os.path.exists(output) and not messagebox.askyesno(TITLE, 'Overwrite %s?' % output):
            return
        intros, program = self.intros.get(), None
        if intros:
            program = ffmpeg.find(self.write)
        if intros and not program:
            self.write(ffmpeg.how_to_get())  # where the link can be copied
            answer = messagebox.askyesnocancel(
                TITLE, ffmpeg.how_to_get() + '\n\nDo you have it already in another folder?\n'
                'Yes: choose the program. No: build the disc without the intro movies. '
                'Cancel: build nothing now.')
            if answer is None:
                return
            intros = answer
            if answer:
                program = self.pick_ffmpeg()
                if not program:
                    return
        self.start.configure(state='disabled')
        self.browse.configure(state='disabled')
        self.bar['value'] = 0
        self.status.set('Building...')
        threading.Thread(target=self.worker, args=(self.source.get(), output, intros, program),
                         daemon=True).start()

    def worker(self, source, output, intros, program):
        try:
            build(source, output, intros=intros, ffmpeg=program,
                  log=lambda text: self.events.put(('log', text)),
                  progress=lambda fraction: self.events.put(('progress', fraction)))
            self.events.put(('done', output))
        except Exception as exc:  # noqa: BLE001 - reported to the user
            self.events.put(('error', str(exc)))

    def poll(self):
        try:
            while True:
                kind, value = self.events.get_nowait()
                if kind == 'log':
                    self.write(value)
                elif kind == 'progress':
                    self.bar['value'] = int(value * 1000)
                    self.status.set('Building... %d%%' % int(value * 100))
                else:
                    self.start.configure(state='normal')
                    self.browse.configure(state='normal')
                    if kind == 'done':
                        self.status.set('Finished: %s' % value)
                        messagebox.showinfo(TITLE, 'Created %s\n\nBurn it to a CD-R or copy it to '
                                            'your GDEMU SD card as disc.cdi.' % value)
                    else:
                        self.status.set('Build failed.')
                        self.write('ERROR: %s' % value)
                        messagebox.showerror(TITLE, value)
        except queue.Empty:
            pass
        self.root.after(100, self.poll)


def run(source=None):
    root = tk.Tk()
    App(root, source)
    root.mainloop()
    return 0
