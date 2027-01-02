#!/usr/bin/env python3
"""
V-LD3 Radar - desktop control app (USB cable or Wi-Fi).

Install:   pip install pyserial customtkinter
Run:       python vld3_app.py            (or: python vld3_app.py --port COM5 --baud 460800)

The baud rate must match HOST_BAUD in config.h (460800). For a V-LD3 Radar board using its native USB port
enable Tools > "USB CDC On Boot" in the Arduino IDE. Close the Arduino Serial Monitor first:
only one program can use the COM port.
"""
import argparse
import base64
import select
import socket
import time
import json
import math
import os
import queue
import sys
import importlib.util
import re
import subprocess
import threading
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial is missing. Install it with:  pip install pyserial")
try:
    import customtkinter as ctk
except ImportError:
    sys.exit("customtkinter is missing. Install it with:  pip install customtkinter")

DEFAULT_BAUD = 460800
MAX_RANGE, FIT_RANGE = 50.0, 20.0
MIN_LINE_LEN, ROAD_W_DEF, ROAD_W_MIN, ROAD_W_MAX, MIN_ZONE = 1.0, 3.0, 1.0, 12.0, 0.5
SETTINGS = os.path.join(os.path.expanduser('~'), '.vld3_app.json')

# palette
BG, SIDE, CARD, CARD2, LINE = '#0d1117', '#010409', '#161b22', '#0d1117', '#30363d'
TXT, MUT, ACC, ACC_H = '#e6edf3', '#8b949e', '#2f81f7', '#1f6feb'
GREEN, YELLOW, RED, ORANGE, PINK = '#3fb950', '#e3b341', '#f85149', '#f0883e', '#db61a2'
BTN, BTN_H = '#21262d', '#30363d'
CV_BG = '#0a0e14'
COL = {'Object': '#58a6ff'}

# light theme: each dark colour and its light partner
LIGHT = dict(p.split(':') for p in (
    '#010409:#c9ced6 #0a0e14:#e3e6ea #0d1117:#d5d9df #161b22:#e0e3e7 #30363d:#b4bbc4 #21262d:#cdd2d9 '
    '#1f2a3a:#c6d9ea #10233a:#c6d9ea #10261a:#c7e0cd #111c2b:#d0dae6 #12281c:#c7e0cd #12301c:#c7e0cd '
    '#1c2430:#c2c8d0 #3a2f0b:#e9e0ad #3a4452:#afb7c1 #3d1418:#e9d0ce #3d3410:#e6d797 #3d4b5e:#7d8690 '
    '#484f58:#7d8690 #4d5a6b:#4c555f #5a1b21:#e8bab7 #8b949e:#47505a #e6edf3:#1f2328 #c9d1d9:#24292f '
    '#9fb3c8:#3a424b #a5d6ff:#0a3069 #79c0ff:#0757b5 #3fb950:#12662b #e3b341:#754e00 #f85149:#b01b25 '
    '#ff7b72:#b01b25').split())
THEME = {'light': False}


def tc_(color):
    """Colour for plain tkinter/ttk widgets in the current theme."""
    return LIGHT.get(color, color) if THEME['light'] and isinstance(color, str) else color


def _unchanged(widget, kw):
    try:
        return all(k in ('text', 'text_color', 'fg_color', 'border_color') and widget.cget(k) == v
                   for k, v in kw.items())
    except ValueError:
        return False


def _themed(cls):
    """Turn each dark colour given to a CTk widget into a (light, dark) pair, which CTk switches itself."""
    def pair(kw):
        for k, v in kw.items():
            if k.endswith('color') and isinstance(v, str) and v in LIGHT:
                kw[k] = (LIGHT[v], v)
    init, conf = cls.__init__, cls.configure

    def new_init(self, *a, **kw):
        pair(kw)
        init(self, *a, **kw)

    def new_conf(self, *a, **kw):
        pair(kw)
        if cls.__name__ in ('CTkLabel', 'CTkFrame') and kw and not a and _unchanged(self, kw):
            return None                       # redrawing a CTk widget is slow: skip if nothing changes
        return conf(self, *a, **kw)
    cls.__init__, cls.configure = new_init, new_conf


for _n in ('CTk', 'CTkFrame', 'CTkScrollableFrame', 'CTkLabel', 'CTkButton', 'CTkEntry', 'CTkTextbox', 'CTkCheckBox',
           'CTkComboBox', 'CTkOptionMenu', 'CTkSwitch', 'CTkSlider', 'CTkProgressBar', 'CTkSegmentedButton'):
    _themed(getattr(ctk, _n))


class ThemedCanvas(tk.Canvas):
    def _create(self, item_type, args, kw):
        for k in ('fill', 'outline'):
            if k in kw:
                kw[k] = tc_(kw[k])
        return super()._create(item_type, args, kw)
CLS = {1: 'Object', -1: 'Object', 0: 'Object'}
FONT = 'Segoe UI'

# speed (km/h)
MS_TO_KMH = 3.6
MIN_SPEED_MS = 0.15      # below this a target counts as standing still (radar noise)
SPEED_SMOOTH = 0.5       # 0..1: higher = follows the radar faster, lower = steadier number


# ----------------------------------------------------------------- protocol helpers
def resource_path(name):
    """Path of a file shipped with the app: next to this script, or inside the exe when packaged."""
    base = getattr(sys, '_MEIPASS', os.path.dirname(os.path.abspath(__file__)))
    return os.path.join(base, name)


def esc(s):
    return s.replace('\\', '\\\\').replace('\r', '').replace('\n', '\\n')


def unesc(s):
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == '\\' and i + 1 < len(s) and s[i + 1] in 'n\\':
            out.append('\n' if s[i + 1] == 'n' else '\\')
            i += 2
            continue
        out.append(c)
        i += 1
    return ''.join(out)


AP_IP = '192.168.4.1'                                          # the ESP32's address on its own access point
DEVICE = 'V-LD3'                                               # the ESP32's network name (MDNS_NAME in config.h)


class WsPort:
    """WebSocket to the ESP32 (ws://host/ws) that behaves like a serial port, so Link can use either one."""

    def __init__(self, host):
        host = host.strip().split('://')[-1].split('/')[0]
        name, _, port = host.partition(':')
        full = name if '.' in name else name + '.local'        # "V-LD3" means V-LD3.local
        try:
            self.sock = socket.create_connection((full, int(port or 80)), timeout=4)
        except OSError:
            if name.lower() != DEVICE.lower():
                raise
            self.sock = socket.create_connection((AP_IP, int(port or 80)), timeout=4)   # name not found: try the access point
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(('GET /ws HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                           'Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n' % (host, key)).encode())
        head = b''
        while b'\r\n\r\n' not in head:
            d = self.sock.recv(1024)
            if not d:
                raise OSError('The ESP32 closed the connection')
            head += d
        head, self.raw = head.split(b'\r\n\r\n', 1)
        if b' 101 ' not in head.split(b'\r\n')[0]:
            raise OSError('No radar WebSocket at this address')
        self.out, self.text, self.msg = b'', b'', b''
        self.lock = threading.Lock()
        self.seen = time.monotonic()
        self.in_waiting = 4096

    def _frame(self, op, data):                                # client frames must be masked
        n, mask = len(data), os.urandom(4)
        head = bytes([0x80 | op])
        head += bytes([0x80 | n]) if n < 126 else bytes([0xFE]) + n.to_bytes(2, 'big')
        with self.lock:
            self.sock.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def _parse(self):
        while len(self.raw) >= 2:
            b0, n, i = self.raw[0], self.raw[1] & 0x7F, 2
            if n > 125:
                i = 4 if n == 126 else 10
                if len(self.raw) < i:
                    return
                n = int.from_bytes(self.raw[2:i], 'big')
            if len(self.raw) < i + n:
                return
            data, self.raw = self.raw[i:i + n], self.raw[i + n:]
            op = b0 & 0x0F
            if op == 8:
                raise OSError('The ESP32 closed the connection')
            if op == 9:
                self._frame(10, data)
            elif op in (0, 1):
                self.msg += data
                if b0 & 0x80:                                  # message complete: hand it on as one line
                    self.text += self.msg.rstrip(b'\n') + b'\n'
                    self.msg = b''

    def read(self, n):
        self._parse()
        if not self.text and select.select([self.sock], [], [], 0.05)[0]:
            d = self.sock.recv(4096)
            if not d:
                raise OSError('The ESP32 closed the connection')
            self.raw += d
            self.seen = time.monotonic()
            self._parse()
        if time.monotonic() - self.seen > 8:                   # the ESP32 sends at least one frame a second
            raise OSError('No data from the ESP32 over Wi-Fi')
        d, self.text = self.text[:n], self.text[n:]
        return d

    def write(self, data):
        self.out += data

    def flush(self):                                           # one command = one WebSocket message
        data, self.out = self.out.rstrip(b'\n'), b''
        self._frame(1, data)

    def close(self):
        self.sock.close()


class Link:
    """Serial link: a reader thread turns incoming bytes into lines and puts them in a queue."""

    def __init__(self, inbox):
        self.ser, self.inbox, self.nid, self.stop = None, inbox, 0, False
        self.rx_bytes, self.preview = 0, ''
        self.wlock = threading.Lock()

    def open(self, port, baud, dtr=False):
        s = serial.Serial()
        s.port, s.baudrate, s.timeout, s.write_timeout = port, baud, 0.05, 3
        s.dtr = dtr            # False = do not reset the ESP32 when the port opens
        s.rts = False
        s.open()
        self.ser, self.stop = s, False
        self.rx_bytes, self.preview = 0, ''
        threading.Thread(target=self._read, daemon=True).start()

    def open_wifi(self, host):
        self.ser, self.stop = WsPort(host), False
        self.rx_bytes, self.preview = 0, ''
        threading.Thread(target=self._read, daemon=True).start()

    def close(self):
        self.stop = True
        try:
            if self.ser:
                self.ser.close()
        except Exception:
            pass
        self.ser = None

    def _read(self):
        buf = b''
        ser = self.ser
        try:
            while not self.stop:
                d = ser.read(ser.in_waiting or 1)
                if not d:
                    continue
                buf += d
                self.rx_bytes += len(d)
                if len(self.preview) < 80:
                    self.preview += d.decode('ascii', 'replace')
                while b'\n' in buf:
                    line, buf = buf.split(b'\n', 1)
                    self.inbox.put(('line', line.decode('utf-8', 'replace').rstrip('\r')))
        except Exception as e:
            if not self.stop and ser is self.ser:
                self.inbox.put(('lost', str(e)))

    def send(self, cmd, arg=''):
        self.nid += 1
        data = ('%d %s' % (self.nid, cmd) + (' ' + esc(arg) if arg != '' else '') + '\n').encode('utf-8')
        with self.wlock:
            for i in range(0, len(data), 512):                 # chunks: the ESP32 RX buffer is 16 kB
                self.ser.write(data[i:i + 512])
                if len(data) > 2000:
                    threading.Event().wait(0.004)
            self.ser.flush()
        return self.nid


# ----------------------------------------------------------------- road / zone geometry
class Road:
    def __init__(self, i):
        self.id, self.name, self.hidden = i, 'Road %d' % i, False
        self.clear()

    def clear(self):
        self.a = self.b = None
        self.w = ROAD_W_DEF
        self.reset_zone()

    def reset_zone(self):
        self.s0, self.s1, self.u0, self.u1 = 0.1, 0.9, -0.8, 0.8

    @property
    def placed(self):
        return self.a is not None


def rframe(a, b, w):
    dx, dy = b[0] - a[0], b[1] - a[1]
    L = math.hypot(dx, dy) or 1e-6
    return L, (dx / L, dy / L), (-dy / L, dx / L), w / 2


def rpt(a, fr, s, u):
    L, d, n, h = fr
    return (a[0] + d[0] * s * L + n[0] * u * h, a[1] + d[1] * s * L + n[1] * u * h)


def road_poly(a, b, w):
    fr = rframe(a, b, w)
    return [rpt(a, fr, 0, 1), rpt(a, fr, 1, 1), rpt(a, fr, 1, -1), rpt(a, fr, 0, -1)]


def zone_quad(r):
    fr = rframe(r.a, r.b, r.w)
    return [rpt(r.a, fr, r.s0, r.u1), rpt(r.a, fr, r.s1, r.u1), rpt(r.a, fr, r.s1, r.u0), rpt(r.a, fr, r.s0, r.u0)]


def in_view(p):
    return p[1] >= 0 and math.hypot(p[0], p[1]) <= MAX_RANGE


def geom_ok(a, b, w):
    return math.hypot(b[0] - a[0], b[1] - a[1]) >= MIN_LINE_LEN and w >= ROAD_W_MIN and all(in_view(p) for p in road_poly(a, b, w))


def point_in_poly(pts, x, y):
    if len(pts) < 3:
        return False
    inside, j = False, len(pts) - 1
    for i in range(len(pts)):
        xi, yi, xj, yj = pts[i][0], pts[i][1], pts[j][0], pts[j][1]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


def clamp_translation(points, dx, dy):
    def ok(f):
        return all(p[1] + dy * f >= 0 and math.hypot(p[0] + dx * f, p[1] + dy * f) <= MAX_RANGE for p in points)
    if ok(1):
        return dx, dy
    lo, hi = 0.0, 1.0
    for _ in range(30):
        m = (lo + hi) / 2
        if ok(m):
            lo = m
        else:
            hi = m
    return dx * lo, dy * lo


def rnd(p):
    return (round(p[0], 2), round(p[1], 2))


# ----------------------------------------------------------------- the application
class App:
    def __init__(self, root, port=None, baud=DEFAULT_BAUD):
        self.root = root
        root.title('V-LD3 Radar')
        root.geometry('1380x860')
        root.minsize(1100, 700)
        root.configure(fg_color=BG)
        root.after(300, self.set_icon)       # customtkinter sets its own icon after ~200 ms, so set ours after that
        self.set = self.load_settings()
        self.inbox = queue.Queue()
        self.link = Link(self.inbox)
        self.connected = self.connecting = False
        self.hello_n = 0
        self.pending = {}
        self.last = None
        self.spd = {}            # smoothed speed (m/s) per target id
        self.count_unk = False
        self.roads = [Road(1), Road(2)]
        self.sel = 1
        self.flip = False
        self.draw_mode = False
        self.line = None
        self.drag = None
        self.sc, self.cx, self.cy, self.cw, self.ch = 10.0, 0.0, 0.0, 0, 0
        self.push_job = None
        self.vis = {k: tk.BooleanVar(value=True) for k in COL}
        self.f_h1 = ctk.CTkFont(family=FONT, size=22, weight='bold')
        self.f_h2 = ctk.CTkFont(family=FONT, size=13, weight='bold')
        self.f_cap = ctk.CTkFont(family=FONT, size=11, weight='bold')
        self.f_big = ctk.CTkFont(family=FONT, size=22, weight='bold')
        self.f_tile = ctk.CTkFont(family=FONT, size=18, weight='bold')
        self.f_txt = ctk.CTkFont(family=FONT, size=13)
        self.f_sm = ctk.CTkFont(family=FONT, size=11)
        self.f_mono = ctk.CTkFont(family='Consolas', size=12)
        self.build_ui()
        self.refresh_ports()
        if port:
            self.mode_var.set('USB')
            self.set_mode()
            self.port_var.set(port)
        if baud != DEFAULT_BAUD or 'baud' not in self.set:
            self.baud_var.set(str(baud))
        root.protocol('WM_DELETE_WINDOW', self.on_close)
        root.after(20, self.poll)
        root.after(2000, self.keepalive)
        root.after(3000, self.status_tick)
        if port:
            root.after(300, self.toggle_connect)

    # ------------------------------------------------------------- settings
    def set_icon(self):
        try:
            self.root.iconbitmap(resource_path('icon.ico'))
        except Exception:
            pass                              # no icon file, or not Windows: keep the default

    def load_settings(self):
        try:
            with open(SETTINGS, 'r') as f:
                return json.load(f)
        except Exception:
            return {}

    def save_settings(self):
        try:
            with open(SETTINGS, 'w') as f:
                json.dump({'light': THEME['light'], 'port': self.port_var.get().split(' - ')[0].strip(), 'baud': self.baud_var.get(),
                           'mode': self.mode_var.get(), 'host': self.host_var.get().strip()}, f)
        except Exception:
            pass

    # ------------------------------------------------------------- theme
    def style_table(self):
        ts = ttk.Style()
        ts.theme_use('default')
        ts.configure('R.Treeview', background=tc_(CARD2), fieldbackground=tc_(CARD2), foreground=tc_(TXT),
                     rowheight=24, borderwidth=0, font=(FONT, 10))
        ts.configure('R.Treeview.Heading', background=tc_(CARD), foreground=tc_(MUT), relief='flat',
                     font=(FONT, 9, 'bold'), borderwidth=0)
        ts.map('R.Treeview', background=[('selected', tc_('#1f2a3a'))], foreground=[('selected', tc_(TXT))])
        ts.map('R.Treeview.Heading', background=[('active', tc_(CARD))])

    def toggle_theme(self):
        THEME['light'] = bool(self.light_var.get())
        ctk.set_appearance_mode('light' if THEME['light'] else 'dark')
        self.style_table()
        self.cv.configure(bg=tc_(CV_BG))
        self.draw()
        self.save_settings()

    # ------------------------------------------------------------- small UI helpers
    def card(self, parent, title=None, **kw):
        f = ctk.CTkFrame(parent, fg_color=CARD, corner_radius=12, border_width=1, border_color=LINE, **kw)
        if title:
            ctk.CTkLabel(f, text=title.upper(), font=self.f_cap, text_color=MUT).pack(anchor='w', padx=14, pady=(12, 2))
        return f

    def btn(self, parent, text, cmd, kind='default', width=None, **kw):
        colors = {'default': (BTN, BTN_H, TXT), 'primary': (ACC, ACC_H, '#ffffff'),
                  'danger': ('#3d1418', '#5a1b21', '#ff7b72'), 'ghost': ('transparent', BTN, TXT)}
        fg, hv, tc = colors[kind]
        return ctk.CTkButton(parent, text=text, command=cmd, fg_color=fg, hover_color=hv, text_color=tc,
                             text_color_disabled='#484f58', corner_radius=8, height=kw.pop('height', 32), font=self.f_txt,
                             width=width or 100, **kw)

    def chip(self, parent, text=''):
        return ctk.CTkLabel(parent, text=text, font=self.f_sm, corner_radius=12, height=26, fg_color=BTN, text_color=TXT)

    def set_chip(self, lbl, text, kind='off'):
        c = {'off': (BTN, MUT), 'ok': ('#12301c', GREEN), 'warn': ('#3a2f0b', YELLOW), 'bad': ('#3d1418', '#ff7b72'),
             'info': ('#10233a', '#79c0ff')}[kind]
        lbl.configure(text='  %s  ' % text, fg_color=c[0], text_color=c[1])

    # ------------------------------------------------------------- layout
    def build_ui(self):
        r = self.root
        r.grid_columnconfigure(1, weight=1)
        r.grid_rowconfigure(0, weight=1)

        side = ctk.CTkFrame(r, width=200, corner_radius=0, fg_color=SIDE)
        side.grid(row=0, column=0, sticky='nsew')
        side.grid_propagate(False)
        ctk.CTkLabel(side, text='V-LD3 Radar', font=self.f_h1, text_color=TXT).pack(anchor='w', padx=22, pady=(26, 0))
        ctk.CTkLabel(side, text='Radar control', font=self.f_sm, text_color=MUT).pack(anchor='w', padx=22, pady=(0, 24))
        self.nav = {}
        for key, label in (('radar', '\u25ce   Radar'), ('config', '\u2699   Config'), ('device', '\u25a4   Device & log'), ('flash', '\u26a1   Flash firmware'), ('wifi', '\u25c9   Wi-Fi')):
            b = ctk.CTkButton(side, text=label, anchor='w', height=40, corner_radius=8, fg_color='transparent',
                              hover_color=BTN, text_color=MUT, font=self.f_txt, command=lambda k=key: self.show(k))
            b.pack(fill='x', padx=12, pady=2)
            self.nav[key] = b
        ctk.CTkLabel(side, text='USB or Wi-Fi link\nDeveloped by Leffyz15', font=self.f_sm, text_color='#484f58', justify='left').pack(
            side='bottom', anchor='w', padx=22, pady=18)
        THEME['light'] = bool(self.set.get('light'))
        ctk.set_appearance_mode('light' if THEME['light'] else 'dark')
        self.light_var = tk.BooleanVar(value=THEME['light'])
        ctk.CTkSwitch(side, text='Light mode', variable=self.light_var, command=self.toggle_theme, font=self.f_sm,
                      text_color=MUT, progress_color=ACC).pack(side='bottom', anchor='w', padx=22)

        main = ctk.CTkFrame(r, fg_color=BG, corner_radius=0)
        main.grid(row=0, column=1, sticky='nsew')
        main.grid_columnconfigure(0, weight=1)
        main.grid_rowconfigure(1, weight=1)

        top = ctk.CTkFrame(main, fg_color=CARD, corner_radius=12, border_width=1, border_color=LINE)
        top.grid(row=0, column=0, sticky='ew', padx=16, pady=(14, 8))
        self.port_var = tk.StringVar(value=self.set.get('port', ''))
        self.baud_var = tk.StringVar(value=str(self.set.get('baud', DEFAULT_BAUD)))
        self.mode_var = tk.StringVar(value=self.set.get('mode', 'USB'))
        saved = self.set.get('host', DEVICE)
        self.host_var = tk.StringVar(value=DEVICE if saved == AP_IP else saved)
        ctk.CTkSegmentedButton(top, values=['USB', 'Wi-Fi'], variable=self.mode_var, command=self.set_mode, height=32,
                               font=self.f_txt).pack(side='left', padx=(14, 0), pady=10)
        self.port_lbl = ctk.CTkLabel(top, text='Port', font=self.f_sm, text_color=MUT)
        self.port_lbl.pack(side='left', padx=(12, 6), pady=10)
        self.port_cb = ctk.CTkComboBox(top, variable=self.port_var, width=240, height=32, font=self.f_txt, values=[''],
                                       fg_color=CARD2, border_color=LINE, button_color=BTN, button_hover_color=BTN_H,
                                       dropdown_fg_color=CARD, dropdown_font=self.f_txt)
        self.port_cb.pack(side='left')
        self.btn(top, '\u27f3', self.refresh_ports, 'default', width=36).pack(side='left', padx=6)
        ctk.CTkLabel(top, text='Baud', font=self.f_sm, text_color=MUT).pack(side='left', padx=(8, 6))
        self.baud_entry = ctk.CTkEntry(top, textvariable=self.baud_var, width=84, height=32, font=self.f_txt, fg_color=CARD2,
                                       border_color=LINE)
        self.baud_entry.pack(side='left')
        self.conn_btn = self.btn(top, 'Connect', self.toggle_connect, 'primary', width=110)
        self.conn_btn.pack(side='left', padx=(12, 6))
        self.disc_btn = self.btn(top, 'Disconnect', self.disconnect, 'danger', width=110)
        self.disc_btn.pack(side='left')
        self.disc_btn.configure(state='disabled')
        if self.mode_var.get() == 'Wi-Fi':
            self.set_mode()
        self.fault_lbl = self.chip(top)
        self.state_lbl = self.chip(top)
        self.conn_lbl = self.chip(top)
        for w in (self.conn_lbl, self.state_lbl, self.fault_lbl):
            w.pack(side='right', padx=(0, 10))
        self.fault_lbl.pack_forget()
        self.set_chip(self.conn_lbl, 'offline')
        self.set_chip(self.state_lbl, 'radar: -')

        self.pages = {}
        host = ctk.CTkFrame(main, fg_color=BG, corner_radius=0)
        host.grid(row=1, column=0, sticky='nsew', padx=16, pady=(0, 14))
        for k in ('radar', 'config', 'device', 'flash', 'wifi'):
            self.pages[k] = ctk.CTkFrame(host, fg_color=BG, corner_radius=0)
        self.build_radar(self.pages['radar'])
        self.build_cfg(self.pages['config'])
        self.build_dev(self.pages['device'])
        self.build_flash(self.pages['flash'])
        self.build_wifi(self.pages['wifi'])
        self.show('radar')

    def show(self, key):
        for k, p in self.pages.items():
            p.pack_forget()
            self.nav[k].configure(fg_color='#1f2a3a' if k == key else 'transparent', text_color=TXT if k == key else MUT)
        self.pages[key].pack(fill='both', expand=True)

    # ------------------------------------------------------------- radar page
    def build_radar(self, page):
        page.grid_columnconfigure(0, weight=1)
        page.grid_rowconfigure(0, weight=1)
        left = ctk.CTkFrame(page, fg_color=BG, corner_radius=0)
        left.grid(row=0, column=0, sticky='nsew', padx=(0, 10))
        right = ctk.CTkFrame(page, fg_color=BG, corner_radius=0, width=340)
        right.grid(row=0, column=1, sticky='ns')

        stats = ctk.CTkFrame(left, fg_color=BG, corner_radius=0)
        stats.pack(fill='x', pady=(0, 10))
        self.tile = {}
        for i, (k, cap) in enumerate((('det', 'DETECTION'), ('dir', 'DIRECTION'), ('ang', 'ANGLE'), ('spd', 'SPEED'))):
            stats.grid_columnconfigure(i, weight=1, uniform='s')
            f = self.card(stats)
            f.grid(row=0, column=i, sticky='ew', padx=(0 if i == 0 else 5, 0 if i == 3 else 5))
            ctk.CTkLabel(f, text=cap, font=self.f_cap, text_color=MUT).pack(pady=(10, 0))
            v = ctk.CTkLabel(f, text='-', font=self.f_tile, text_color=TXT)
            v.pack(pady=(0, 10))
            self.tile[k] = (f, v)
        self.set_tile_det(False, 'NO OBJECT')

        cvc = self.card(left)
        cvc.pack(fill='both', expand=True)
        self.cv = ThemedCanvas(cvc, bg=tc_(CV_BG), highlightthickness=0, height=380)
        self.cv.pack(fill='both', expand=True, padx=2, pady=(2, 0))
        self.cv.bind('<Configure>', self.on_resize)
        self.cv.bind('<ButtonPress-1>', self.on_press)
        self.cv.bind('<B1-Motion>', self.on_move)
        self.cv.bind('<ButtonRelease-1>', self.on_release)
        self.cv.bind('<Motion>', self.on_hover)
        self.cv.bind('<MouseWheel>', lambda e: self.on_wheel(e, 1 if e.delta > 0 else -1))
        self.cv.bind('<Button-4>', lambda e: self.on_wheel(e, 1))
        self.cv.bind('<Button-5>', lambda e: self.on_wheel(e, -1))
        self.cv.bind('<Double-Button-1>', lambda e: (self.fit_view(), self.draw()))
        self.root.bind('<Escape>', self.on_escape)

        bar = ctk.CTkFrame(cvc, fg_color='transparent')
        bar.pack(fill='x', padx=10, pady=8)
        for k, c in COL.items():
            ctk.CTkCheckBox(bar, text=k, variable=self.vis[k], command=self.draw, font=self.f_sm, text_color=c,
                            fg_color=c, hover_color=c, border_color=c, checkbox_width=16, checkbox_height=16,
                            width=90).pack(side='left', padx=(0, 6))
        self.btn(bar, '+', lambda: self.zoom_btn(1.4), 'default', width=32, height=28).pack(side='right')
        self.btn(bar, '\u2212', lambda: self.zoom_btn(1 / 1.4), 'default', width=32, height=28).pack(side='right', padx=4)
        self.btn(bar, 'Fit', lambda: (self.fit_view(), self.draw()), 'default', width=44, height=28).pack(side='right', padx=(0, 4))
        self.info_lbl = ctk.CTkLabel(bar, text='', font=self.f_sm, text_color=MUT)
        self.info_lbl.pack(side='right', padx=10)

        tc = self.card(left, 'Targets')
        tc.pack(fill='x', pady=(10, 0))
        self.style_table()
        cols = ('id', 'x', 'y', 'dist', 'kmh', 'v', 'cls')
        heads = {'id': 'ID', 'x': 'X (m)', 'y': 'Y (m)', 'dist': 'Dist (m)', 'kmh': 'Speed (km/h)', 'v': 'Radial (m/s)',
                 'cls': 'Class'}
        self.tree = ttk.Treeview(tc, columns=cols, show='headings', height=5, style='R.Treeview')
        for c, w in zip(cols, (45, 60, 60, 70, 95, 95, 120)):
            self.tree.heading(c, text=heads[c])
            self.tree.column(c, width=w, anchor='center')
        for k, c in COL.items():
            self.tree.tag_configure(k, foreground=c)
        self.tree.pack(fill='x', padx=12, pady=(2, 12))

        # right column
        zc = self.card(right, 'Roads & zones')
        zc.pack(fill='x', pady=(0, 10))
        self.zrows = {}
        for r in self.roads:
            f = ctk.CTkFrame(zc, fg_color=CARD2, corner_radius=8, border_width=2, border_color=LINE)
            f.pack(fill='x', padx=12, pady=3)
            f.grid_columnconfigure(0, weight=1)
            l = ctk.CTkLabel(f, text='%s  \u2192  Zone %d' % (r.name, r.id), font=self.f_txt, text_color=TXT)
            l.grid(row=0, column=0, sticky='w', padx=10, pady=8)
            stl = ctk.CTkLabel(f, text='', font=self.f_sm, text_color=MUT)
            stl.grid(row=0, column=1, padx=4)
            add = self.btn(f, '+ Add', self.add_road, 'primary', width=56, height=26)
            add.grid(row=0, column=2, padx=2)
            hide = self.btn(f, 'Hide', lambda r=r: self.toggle_hidden(r), 'default', width=52, height=26)
            hide.grid(row=0, column=3, padx=(2, 8))
            for w in (f, l, stl):
                w.bind('<Button-1>', lambda e, r=r: self.select(r.id))
            self.zrows[r.id] = dict(frame=f, st=stl, add=add, hide=hide)
        g = ctk.CTkFrame(zc, fg_color='transparent')
        g.pack(fill='x', padx=12, pady=(8, 0))
        g.grid_columnconfigure((0, 1), weight=1, uniform='b')
        self.b_draw = self.btn(g, 'Draw road', self.on_draw_btn, 'primary', width=10)
        self.b_draw.grid(row=0, column=0, sticky='ew', padx=(0, 3), pady=3)
        self.b_zreset = self.btn(g, 'Reset zone', self.reset_zone, 'default', width=10)
        self.b_zreset.grid(row=0, column=1, sticky='ew', padx=(3, 0), pady=3)
        self.b_del = self.btn(g, 'Delete road', self.delete_road, 'default', width=10)
        self.b_del.grid(row=1, column=0, sticky='ew', padx=(0, 3), pady=3)
        self.b_all = self.btn(g, 'Clear all', self.clear_all, 'danger', width=10)
        self.b_all.grid(row=1, column=1, sticky='ew', padx=(3, 0), pady=3)
        wr = ctk.CTkFrame(zc, fg_color='transparent')
        wr.pack(fill='x', padx=12, pady=(8, 0))
        self.w_lbl = ctk.CTkLabel(wr, text='Road width', font=self.f_sm, text_color=MUT)
        self.w_lbl.pack(side='left')
        self.w_val = ctk.CTkLabel(wr, text='-', font=self.f_sm, text_color=TXT, width=50)
        self.w_val.pack(side='right')
        self.w_scale = ctk.CTkSlider(wr, from_=ROAD_W_MIN, to=ROAD_W_MAX, number_of_steps=int((ROAD_W_MAX - ROAD_W_MIN) / 0.5),
                                     command=self.on_width, progress_color=ACC, button_color=ACC, button_hover_color=ACC_H)
        self.w_scale.set(ROAD_W_DEF)
        self.w_scale.pack(side='left', fill='x', expand=True, padx=10)
        self.flip_sw = ctk.CTkSwitch(zc, text='Mirror left / right', command=self.on_flip, font=self.f_sm, progress_color=ACC)
        self.flip_sw.pack(anchor='w', padx=14, pady=(10, 0))
        self.hint = ctk.CTkLabel(zc, text='', font=self.f_sm, text_color=MUT, wraplength=290, justify='left', anchor='w')
        self.hint.pack(fill='x', padx=14, pady=(8, 12))

        rc = self.card(right, 'Relays')
        rc.pack(fill='x', pady=(0, 10))
        self.leds, self.rtxt = [], []
        for n in ('Relay 1  \u00b7  Zone 1', 'Relay 2  \u00b7  Zone 2', 'Relay 3  \u00b7  Fault'):
            f = ctk.CTkFrame(rc, fg_color='transparent')
            f.pack(fill='x', padx=14, pady=3)
            led = ctk.CTkLabel(f, text='', width=12, height=12, corner_radius=6, fg_color='#3a4452')
            led.pack(side='left', padx=(0, 10))
            ctk.CTkLabel(f, text=n, font=self.f_txt, text_color=TXT).pack(side='left')
            t = ctk.CTkLabel(f, text='-', font=self.f_h2, text_color=MUT)
            t.pack(side='right')
            self.leds.append(led)
            self.rtxt.append(t)
        self.why_lbl = ctk.CTkLabel(rc, text='', font=self.f_sm, text_color='#ff7b72', wraplength=290, justify='left', anchor='w')
        self.why_lbl.pack(fill='x', padx=14, pady=(4, 12))

        cc = self.card(right, 'Radar control')
        cc.pack(fill='x')
        g2 = ctk.CTkFrame(cc, fg_color='transparent')
        g2.pack(fill='x', padx=12, pady=(4, 12))
        g2.grid_columnconfigure((0, 1), weight=1, uniform='c')
        self.btn(g2, 'Send config', lambda: self.req('apply'), 'primary', width=10).grid(row=0, column=0, sticky='ew', padx=(0, 3), pady=3)
        self.btn(g2, 'Reset radar', lambda: self.req('reset', err=lambda m: messagebox.showwarning('Reset', m)), 'default',
                 width=10).grid(row=0, column=1, sticky='ew', padx=(3, 0), pady=3)
        self.update_rows()
        self.update_buttons()
        self.refresh_hint()

    # ------------------------------------------------------------- config page
    def build_cfg(self, page):
        c = self.card(page, 'Radar config file (stored on the ESP32)')
        c.pack(fill='both', expand=True)
        bf = ctk.CTkFrame(c, fg_color='transparent')
        bf.pack(fill='x', padx=12, pady=(6, 6))
        self.btn(bf, 'Load from ESP32', self.cfg_load, 'default', width=130).pack(side='left', padx=(0, 6))
        self.btn(bf, 'Import file\u2026', self.cfg_import, 'default', width=110).pack(side='left', padx=(0, 6))
        self.btn(bf, 'Export file\u2026', self.cfg_export, 'default', width=110).pack(side='left', padx=(0, 6))
        self.btn(bf, 'Restore default', self.cfg_default, 'default', width=120).pack(side='left', padx=(0, 6))
        self.btn(bf, 'Save to ESP32', self.cfg_save, 'primary', width=130).pack(side='right')
        self.cfg_send = tk.BooleanVar(value=True)
        ctk.CTkCheckBox(bf, text='Send to radar after saving', variable=self.cfg_send, font=self.f_sm, fg_color=ACC,
                        hover_color=ACC_H, checkbox_width=18, checkbox_height=18).pack(side='right', padx=14)
        self.cfg_info = ctk.CTkLabel(c, text='Not loaded yet. Connect, then press "Load from ESP32".', font=self.f_sm, text_color=MUT)
        self.cfg_info.pack(anchor='w', padx=14, pady=(0, 6))
        self.cfg_text = ctk.CTkTextbox(c, font=self.f_mono, fg_color=CARD2, text_color='#a5d6ff', border_width=1,
                                       border_color=LINE, corner_radius=8, wrap='none')
        self.cfg_text.pack(fill='both', expand=True, padx=12, pady=(0, 12))

    # ------------------------------------------------------------- device page
    def build_dev(self, page):
        c = self.card(page, 'Device')
        c.pack(fill='both', expand=True)
        g = ctk.CTkFrame(c, fg_color='transparent')
        g.pack(fill='x', padx=14, pady=(4, 6))
        self.kv = {}
        for i, k in enumerate(('Firmware build', 'Chip', 'Radar state', 'Radar baud', 'Frames received', 'Uptime', 'Free heap')):
            ctk.CTkLabel(g, text=k, font=self.f_sm, text_color=MUT, width=130, anchor='w').grid(row=i, column=0, sticky='w', pady=2)
            v = ctk.CTkLabel(g, text='-', font=self.f_txt, text_color=TXT, anchor='w')
            v.grid(row=i, column=1, sticky='w', pady=2)
            self.kv[k] = v
        self.btn(c, 'Restart ESP32', lambda: self.req('restart', cb=lambda p: self.log('Restarting ESP32...')), 'default',
                 width=130).pack(anchor='w', padx=14, pady=(2, 8))
        ctk.CTkLabel(c, text='LOG', font=self.f_cap, text_color=MUT).pack(anchor='w', padx=14)
        self.log_t = ctk.CTkTextbox(c, font=self.f_mono, fg_color=CARD2, text_color='#9fb3c8', border_width=1,
                                    border_color=LINE, corner_radius=8, state='disabled')
        self.log_t.pack(fill='both', expand=True, padx=12, pady=(4, 12))

    # ------------------------------------------------------------- Wi-Fi page
    def build_wifi(self, page):
        def entry(parent, label, secret=False):
            ctk.CTkLabel(parent, text=label, font=self.f_sm, text_color=MUT).pack(anchor='w', padx=14)
            e = ctk.CTkEntry(parent, height=32, width=360, font=self.f_txt, fg_color=CARD2, border_color=LINE,
                             show='*' if secret else '')
            e.pack(anchor='w', padx=14, pady=(0, 8))
            return e

        a = self.card(page, 'Access point (the ESP32\'s own network)')
        a.pack(fill='x', pady=(0, 10))
        self.ap_info = ctk.CTkLabel(a, text='Not connected', font=self.f_txt, text_color=TXT)
        self.ap_info.pack(anchor='w', padx=14, pady=(0, 8))
        self.ap_name = entry(a, 'Network name')
        self.ap_pass = entry(a, 'New password (8 to 63 characters)', True)
        self.btn(a, 'Save access point', lambda: self.wifi_save('wifi.ap', self.ap_name, self.ap_pass), 'primary',
                 width=160).pack(anchor='w', padx=14, pady=(2, 12))

        s = self.card(page, 'Router (2.4 GHz)')
        s.pack(fill='x')
        self.sta_info = ctk.CTkLabel(s, text='-', font=self.f_txt, text_color=TXT)
        self.sta_info.pack(anchor='w', padx=14, pady=(0, 8))
        ctk.CTkLabel(s, text='Network name', font=self.f_sm, text_color=MUT).pack(anchor='w', padx=14)
        self.sta_name = ctk.CTkComboBox(s, width=360, height=32, font=self.f_txt, values=[''], fg_color=CARD2,
                                        border_color=LINE, button_color=BTN)
        self.sta_name.set('')
        self.sta_name.pack(anchor='w', padx=14, pady=(0, 8))
        self.sta_pass = entry(s, 'Password', True)
        row = ctk.CTkFrame(s, fg_color='transparent')
        row.pack(anchor='w', padx=14, pady=(2, 8))
        self.btn(row, 'Connect to router', lambda: self.wifi_save('wifi.sta', self.sta_name, self.sta_pass), 'primary',
                 width=160).pack(side='left', padx=(0, 6))
        self.btn(row, 'Scan networks', lambda: self.req('wifi.scan', cb=lambda _: self.wifi_msg.configure(text='Scanning...')),
                 width=130).pack(side='left', padx=(0, 6))
        self.btn(row, 'Forget router', lambda: self.req('wifi.forget', cb=lambda m: self.wifi_msg.configure(text=m)), 'danger',
                 width=130).pack(side='left')
        self.wifi_msg = ctk.CTkLabel(s, text='', font=self.f_sm, text_color=MUT)
        self.wifi_msg.pack(anchor='w', padx=14, pady=(0, 10))

    def wifi_save(self, cmd, name, password):
        if not self.connected:
            messagebox.showwarning('Wi-Fi', 'Connect to the ESP32 first.')
            return
        self.req(cmd, name.get() + '\n' + password.get(), cb=lambda m: self.wifi_msg.configure(text=m),
                 err=lambda m: messagebox.showerror('Wi-Fi', m))

    def wifi_load(self, fill=False):
        def got(p):
            w = json.loads(p)
            self.ap_info.configure(text='"%s"  at  http://%s' % (w['ap'], w['apip']))
            if w['up']:
                text = 'Connected to %s  at  http://%s  (%d dBm)' % (w['sta'], w['ip'], w['rssi'])
            else:
                text = 'Not connected to %s. Retrying.' % w['sta'] if w['sta'] else 'No router set up.'
            self.sta_info.configure(text=text)
            if fill:
                self.ap_name.delete(0, 'end')
                self.ap_name.insert(0, w['ap'])
                self.sta_name.set(w['sta'])
        self.req('wifi.get', cb=got)

    # ------------------------------------------------------------- connection
    # ------------------------------------------------------------- flash page (esptool)
    def build_flash(self, page):
        self.fwq = queue.Queue()
        self.fw_proc = None
        self.fw_hint = ''
        c = self.card(page, 'Flash ESP32 firmware over USB')
        c.pack(fill='both', expand=True)
        ctk.CTkLabel(c, text='Writes a compiled firmware to the ESP32 with esptool (pip install esptool). In the Arduino IDE use '
                     'Sketch > Export Compiled Binary, then pick the file ending in .ino.merged.bin (flashes everything, address 0x0) '
                     'or .ino.bin (app only, address 0x10000). The port selected at the top is used; the app disconnects first.',
                     font=self.f_sm, text_color=MUT, wraplength=880, justify='left', anchor='w').pack(fill='x', padx=14, pady=(0, 8))
        row = ctk.CTkFrame(c, fg_color='transparent')
        row.pack(fill='x', padx=12, pady=4)
        self.fw_path = tk.StringVar()
        ctk.CTkEntry(row, textvariable=self.fw_path, height=32, font=self.f_txt, fg_color=CARD2, border_color=LINE,
                     placeholder_text='Firmware .bin file').pack(side='left', fill='x', expand=True)
        self.btn(row, 'Browse\u2026', self.fw_browse, 'default', width=90).pack(side='left', padx=(8, 0))
        opt = ctk.CTkFrame(c, fg_color='transparent')
        opt.pack(fill='x', padx=12, pady=4)
        ctk.CTkLabel(opt, text='Address', font=self.f_sm, text_color=MUT).pack(side='left', padx=(2, 6))
        self.fw_addr = tk.StringVar(value='0x0')
        ctk.CTkEntry(opt, textvariable=self.fw_addr, width=90, height=30, font=self.f_txt, fg_color=CARD2, border_color=LINE).pack(side='left')
        ctk.CTkLabel(opt, text='Flash speed', font=self.f_sm, text_color=MUT).pack(side='left', padx=(16, 6))
        self.fw_baud = tk.StringVar(value='921600')
        ctk.CTkOptionMenu(opt, values=['115200', '230400', '460800', '921600', '1500000'], variable=self.fw_baud, width=110,
                          height=30, fg_color=BTN, button_color=BTN_H, button_hover_color=BTN_H, font=self.f_txt).pack(side='left')
        self.fw_recon = tk.BooleanVar(value=True)
        ctk.CTkCheckBox(opt, text='Reconnect afterwards', variable=self.fw_recon, font=self.f_sm, fg_color=ACC, hover_color=ACC_H,
                        checkbox_width=18, checkbox_height=18).pack(side='left', padx=(18, 0))
        br = ctk.CTkFrame(c, fg_color='transparent')
        br.pack(fill='x', padx=12, pady=6)
        self.fw_go = self.btn(br, '\u26a1  Flash firmware', self.fw_start, 'primary', width=170)
        self.fw_go.pack(side='left')
        self.fw_stop = self.btn(br, 'Cancel', self.fw_cancel, 'danger', width=90)
        self.fw_stop.pack(side='left', padx=8)
        self.fw_stop.configure(state='disabled')
        self.fw_bar = ctk.CTkProgressBar(c, progress_color=ACC, fg_color=BTN, height=10)
        self.fw_bar.set(0)
        self.fw_bar.pack(fill='x', padx=14, pady=(8, 2))
        self.fw_status = ctk.CTkLabel(c, text='Ready.', font=self.f_txt, text_color=MUT, anchor='w')
        self.fw_status.pack(fill='x', padx=14)
        self.fw_log = ctk.CTkTextbox(c, font=self.f_mono, fg_color=CARD2, text_color='#9fb3c8', border_width=1, border_color=LINE,
                                     corner_radius=8, state='disabled')    # not packed: the flashing log is hidden
        self.root.after(100, self.fw_poll)

    def esptool_cmd(self):
        """Command that runs esptool: the python module normally, or this program itself (--esptool) when packaged as an exe."""
        if getattr(sys, 'frozen', False):
            return [sys.executable, '--esptool']
        return [sys.executable, '-m', 'esptool']

    def esptool_ok(self):
        return getattr(sys, 'frozen', False) or importlib.util.find_spec('esptool') is not None

    def fw_browse(self):
        f = filedialog.askopenfilename(filetypes=[('Firmware binary', '*.bin'), ('All files', '*.*')])
        if f:
            self.fw_set_file(f)

    def fw_set_file(self, f):
        self.fw_path.set(f)
        n = os.path.basename(f).lower()
        if n.endswith('.merged.bin') or n.endswith('.bootloader.bin'):
            self.fw_addr.set('0x0')
        elif n.endswith('.partitions.bin'):
            self.fw_addr.set('0x8000')
        else:
            self.fw_addr.set('0x10000')

    def fw_msg(self, text, color=MUT):
        self.fw_status.configure(text=text, text_color=color)

    def fw_out(self, line):
        t = self.fw_log
        t.configure(state='normal')
        t.insert('end', line + '\n')
        t.see('end')
        t.configure(state='disabled')

    def fw_busy(self, busy):
        self.fw_go.configure(state='disabled' if busy else 'normal')
        self.fw_stop.configure(state='normal' if busy else 'disabled')
        if busy:
            self.conn_btn.configure(state='disabled')
        elif not (self.connected or self.connecting):
            self.conn_btn.configure(state='normal')

    def fw_start(self):
        if self.fw_proc:
            return
        if not self.esptool_ok():
            messagebox.showerror('Flash', 'esptool is not installed.\nInstall it with:\n\npip install esptool')
            return
        port = self.port_var.get().split(' - ')[0].strip()
        if not port:
            messagebox.showerror('Flash', 'Select the COM port at the top first.')
            return
        path, addr = self.fw_path.get().strip(), self.fw_addr.get().strip()
        base = self.esptool_cmd() + ['--chip', 'auto', '--port', port, '--baud', self.fw_baud.get()]
        if not os.path.isfile(path):
            messagebox.showerror('Flash', 'Choose a firmware .bin file first.')
            return
        if not re.fullmatch(r'0x[0-9a-fA-F]+|\d+', addr):
            messagebox.showerror('Flash', 'The address must look like 0x0 or 0x10000.')
            return
        self.fw_note = ''
        cmds = [base + ['write_flash', addr, path]]
        self.disconnect()
        self.fw_run(cmds, flash=True)

    def fw_run(self, cmds, flash=True):
        self.fw_busy(True)
        self.fw_hint = ''
        self.fw_bar.set(0)
        self.fw_log.configure(state='normal')
        self.fw_log.delete('1.0', 'end')
        self.fw_log.configure(state='disabled')
        self.fw_msg('Working\u2026', TXT)
        self.fw_cancelled = False

        def work():
            ok = True
            for cmd in cmds:
                self.fwq.put(('out', '> ' + ' '.join(cmd[1:])))
                try:
                    flags = subprocess.CREATE_NO_WINDOW if os.name == 'nt' else 0
                    env = dict(os.environ, PYTHONUNBUFFERED='1')
                    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, creationflags=flags)
                except Exception as e:
                    self.fwq.put(('out', 'Cannot start: %s' % e))
                    ok = False
                    break
                self.fw_proc = proc
                buf = b''
                while True:
                    d = proc.stdout.read1(4096)
                    if not d:
                        break
                    buf += d
                    parts = re.split(b'[\r\n]', buf)
                    buf = parts.pop()
                    for p in parts:
                        if p.strip():
                            self.fwq.put(('out', p.decode('utf-8', 'replace')))
                if buf.strip():
                    self.fwq.put(('out', buf.decode('utf-8', 'replace')))
                if proc.wait() != 0:
                    ok = False
                    break
            self.fw_proc = None
            self.fwq.put(('done', (ok, flash)))
        threading.Thread(target=work, daemon=True).start()

    def fw_cancel(self):
        if self.fw_proc:
            self.fw_cancelled = True
            try:
                self.fw_proc.terminate()
            except Exception:
                pass

    def fw_poll(self):
        try:
            while True:
                kind, val = self.fwq.get_nowait()
                if kind == 'out':
                    m = re.search(r'(\d+(?:\.\d+)?)\s*%', val)
                    if m and 'Writing at' in val:
                        pct = float(m.group(1))
                        self.fw_bar.set(min(1.0, pct / 100.0))
                        self.fw_msg('Writing\u2026 %d%%' % pct, TXT)
                        continue
                    if any(s in val for s in ('Failed to connect', 'Wrong boot mode', 'No serial data received')):
                        self.fw_hint = 'Could not enter download mode. Hold BOOT, tap RESET, release BOOT, then press Flash again.'
                    self.fw_out(val)
                else:
                    ok, flash = val
                    self.fw_busy(False)
                    if self.fw_cancelled:
                        self.fw_msg('Cancelled.', YELLOW)
                    elif ok:
                        self.fw_bar.set(1.0)
                        self.fw_msg(getattr(self, 'fw_note', '') or ('Done.' + (' The ESP32 is restarting.' if flash else '')), GREEN)
                        if flash and self.fw_recon.get():
                            self.root.after(3500, self.fw_reconnect)
                    else:
                        self.fw_msg(self.fw_hint or 'Failed. Check the cable and COM port, then try again.', RED)
        except queue.Empty:
            pass
        self.root.after(100, self.fw_poll)

    def fw_reconnect(self):
        self.refresh_ports()
        if not self.connected and not self.connecting:
            self.toggle_connect()

    def set_mode(self, _=None):
        if self.connected or self.connecting:
            self.disconnect()
        if self.mode_var.get() == 'Wi-Fi':
            self.port_lbl.configure(text='Device')
            self.port_cb.configure(variable=self.host_var, values=[DEVICE, AP_IP])
            self.baud_entry.configure(state='disabled')
        else:
            self.port_lbl.configure(text='Port')
            self.port_cb.configure(variable=self.port_var)
            self.baud_entry.configure(state='normal')
            self.refresh_ports()

    def refresh_ports(self):
        ps = ['%s - %s' % (p.device, p.description) for p in list_ports.comports()]
        self.port_cb.configure(values=[DEVICE, AP_IP] if self.mode_var.get() == 'Wi-Fi' else ps or [''])
        cur = self.port_var.get().split(' - ')[0]
        match = next((p for p in ps if p.split(' - ')[0] == cur), None)
        if match:
            self.port_var.set(match)
        elif ps and not self.port_var.get():
            self.port_var.set(ps[0])

    def log(self, m):
        t = self.log_t
        t.configure(state='normal')
        t.insert('end', m + '\n')
        if int(t.index('end-1c').split('.')[0]) > 600:
            t.delete('1.0', '100.0')
        t.see('end')
        t.configure(state='disabled')

    def toggle_connect(self):
        if self.connected or self.connecting:
            self.disconnect()
            return
        port = self.port_var.get().split(' - ')[0].strip()
        try:
            if self.mode_var.get() == 'Wi-Fi':
                self.link.open_wifi(self.host_var.get())
            else:
                self.link.open(port, int(self.baud_var.get()))
        except Exception as e:
            if self.mode_var.get() == 'Wi-Fi':
                messagebox.showerror('Connect', 'Cannot reach the ESP32 at %s:\n%s\n\nCheck that this computer is on the '
                                     'ESP32 access point or the same router.' % (self.host_var.get(), e))
            else:
                messagebox.showerror('Connect', 'Cannot open %s:\n%s\n\nIs the Arduino Serial Monitor still open?' % (port, e))
            return
        self.save_settings()
        self.connecting, self.hello_n = True, 0
        self.conn_btn.configure(state='disabled')
        self.disc_btn.configure(state='normal')
        self.set_chip(self.conn_lbl, 'connecting\u2026', 'warn')
        self.try_hello()

    def try_hello(self):
        if not self.connecting:
            return
        self.hello_n += 1
        if self.hello_n == 6 and self.link.rx_bytes == 0 and self.mode_var.get() == 'USB':
            self.log('No answer yet: retrying with DTR on (native USB boards often need it)')
            self.retry_dtr()
        if self.hello_n > 12:
            self.disconnect()
            messagebox.showerror('Connect', self.diag_text() + '\n\nCheck the port and baud (HOST_BAUD in config.h) and that '
                                 'the sketch is flashed. On an S3 using its native USB port, enable "USB CDC On Boot".')
            return
        self.req('hello', cb=self.on_hello, force=True)
        self.root.after(1000, self.try_hello)

    def diag_text(self):
        n = self.link.rx_bytes
        if n == 0:
            return 'The ESP32 did not answer: no data at all was received on this port.'
        pv = ''.join(ch if 32 <= ord(ch) < 127 else '.' for ch in self.link.preview[:60])
        return 'The ESP32 did not answer, but %d bytes arrived: "%s"' % (n, pv)

    def retry_dtr(self):
        port = self.port_var.get().split(' - ')[0].strip()
        try:
            baud = int(self.baud_var.get())
            self.link.close()
            self.link.open(port, baud, dtr=True)
        except Exception as e:
            self.lost(str(e))

    def on_hello(self, payload):
        if self.connected:
            return
        self.connected, self.connecting = True, False
        self.set_chip(self.conn_lbl, 'connected', 'ok')
        self.draw()
        try:
            h = json.loads(payload)
            self.kv['Firmware build'].configure(text=h.get('build', '-'))
            self.kv['Chip'].configure(text=h.get('chip', '-'))
        except Exception:
            pass
        self.req('zones.get', cb=self.on_zones)
        self.req('status', cb=self.on_status)
        self.wifi_load(fill=True)
        self.cfg_load()

    def disconnect(self):
        if self.connected and self.link.ser:
            try:
                self.link.send('bye')
            except Exception:
                pass
        self.link.close()
        self.connected = self.connecting = False
        self.pending.clear()
        self.last = None
        self.conn_btn.configure(state='normal')
        self.disc_btn.configure(state='disabled')
        self.set_chip(self.conn_lbl, 'offline')
        self.set_chip(self.state_lbl, 'radar: -')
        self.fault_lbl.pack_forget()
        self.on_frame(None)

    def lost(self, why):
        self.log('Connection lost: %s' % why)
        self.disconnect()

    def on_close(self):
        self.save_settings()
        self.disconnect()
        self.root.destroy()

    def req(self, cmd, arg='', cb=None, err=None, force=False):
        if not self.link.ser or not (self.connected or force):
            return
        try:
            i = self.link.send(cmd, arg)
        except Exception as e:
            self.lost(str(e))
            return
        self.pending[i] = (cb, err)

    def keepalive(self):
        if self.connected:
            self.req('ping')           # the ESP32 stops streaming if it hears nothing for 6 s
        self.root.after(2000, self.keepalive)

    def status_tick(self):
        if self.connected:
            self.req('status', cb=self.on_status)
            self.wifi_load()
        self.root.after(3000, self.status_tick)

    # ------------------------------------------------------------- incoming data
    def poll(self):
        frame, n = None, 0
        try:
            while n < 400:
                kind, val = self.inbox.get_nowait()
                n += 1
                if kind == 'lost':
                    self.lost(val)
                    break
                if val.startswith('F '):
                    frame = val[2:]                       # only the newest frame is drawn
                elif val.startswith('S '):                # Wi-Fi scan result
                    names = [n for n in json.loads(val[2:]) if n]
                    self.sta_name.configure(values=names or [''])
                    self.wifi_msg.configure(text='%d networks found. Pick one from the list.' % len(names))
                elif val.startswith('L '):
                    self.log(val[2:])
                elif val.startswith('@'):
                    self.on_reply(val)
        except queue.Empty:
            pass
        if frame is not None:
            try:
                self.on_frame(json.loads(frame))
            except Exception:
                pass
        self.root.after(20, self.poll)

    def on_reply(self, line):
        p = line[1:].split(' ', 2)
        if len(p) < 2:
            return
        try:
            i = int(p[0])
        except ValueError:
            return
        cb, err = self.pending.pop(i, (None, None))
        payload = unesc(p[2]) if len(p) > 2 else ''
        if p[1] == 'ok':
            if cb:
                cb(payload)
        else:
            self.log('ESP32: %s' % payload)
            if err:
                err(payload)

    def on_status(self, payload):
        try:
            s = json.loads(payload)
        except Exception:
            return
        self.kv['Radar state'].configure(text=s['state'])
        self.kv['Radar baud'].configure(text=str(s['baud']))
        self.kv['Frames received'].configure(text=str(s['frames']))
        m = s['uptime'] // 60
        self.kv['Uptime'].configure(text='%d h %d min' % (m // 60, m % 60) if m >= 60 else '%d min' % m)
        self.kv['Free heap'].configure(text='%d kB' % (s['heap'] // 1024))

    # ------------------------------------------------------------- live frame
    def counts(self, t):
        return True    # every tracked target is an object

    def in_any(self, t):
        return any(r.placed and point_in_poly(zone_quad(r), t['x'], t['y']) for r in self.roads)

    def in_road(self, t):
        return any(r.placed and point_in_poly(road_poly(r.a, r.b, r.w), t['x'], t['y']) for r in self.roads)

    def speed_shown(self, t):
        """Speed is only reported for a counted target (an object) that is on a road."""
        return self.counts(t) and self.in_road(t)

    def zone_has_human(self, r):
        return bool(self.last) and r.placed and any(self.counts(t) and point_in_poly(zone_quad(r), t['x'], t['y']) for t in self.last['t'])

    def set_tile_det(self, on, text):
        f, v = self.tile['det']
        f.configure(fg_color='#10261a' if on else CARD, border_color='#238636' if on else LINE)
        v.configure(text=text, text_color=GREEN if on else TXT)

    def azimuth(self, t):
        return math.degrees(math.atan2(-t['x'] if self.flip else t['x'], t['y']))

    def on_frame(self, d):
        self.last = d
        if not d:
            self.tree.delete(*self.tree.get_children())
            self.set_tile_det(False, 'NO OBJECT')
            self.tile['dir'][1].configure(text='-')
            self.tile['ang'][1].configure(text='-')
            self.tile['spd'][1].configure(text='-')
            self.spd = {}
            self.info_lbl.configure(text='')
            self.render_relays(None)
            self.update_rows()
            self.draw()
            return
        self.count_unk = bool(d.get('cu'))
        self.update_speeds(d)
        kind = {'running': 'ok', 'configuring': 'warn', 'error': 'bad', 'stopped': 'warn'}.get(d['state'], 'off')
        self.set_chip(self.state_lbl, 'radar: ' + d['state'], kind)
        hz = [t for t in d['t'] if self.counts(t) and self.in_any(t)]
        stale = d['age'] > 2000
        live = bool(hz)                                    # same instant check as the zone colour (no hold time)
        self.set_tile_det(live, 'OBJECT DETECTED' if live else ('NO DATA' if stale and d['state'] == 'running' else 'NO OBJECT'))
        up = down = left = right = False
        for t in hz:
            if t['vy'] > 0.1:
                up = True
            elif t['vy'] < -0.1:
                down = True
            if self.azimuth(t) < 0:
                left = True
            else:
                right = True
        self.tile['dir'][1].configure(text='-' if not hz else 'Both' if up and down else 'Moving away' if up else 'Approaching' if down else 'Still')
        if not hz:
            ang = '-'
        elif left and right:
            ang = 'Left + Right'
        else:
            n = min(hz, key=lambda t: math.hypot(t['x'], t['y']))
            a = self.azimuth(n)
            ang = 'Center' if abs(a) < 5 else ('Left ' if a < 0 else 'Right ') + '%d\u00b0' % abs(a)
        self.tile['ang'][1].configure(text=ang)
        sp = [t for t in d['t'] if self.speed_shown(t)]
        self.tile['spd'][1].configure(text='%.1f km/h' % max(t['kmh'] for t in sp) if sp else '-')   # fastest person on a road
        self.info_lbl.configure(text='frame %s  \u00b7  %s points' % (d['f'], d['pts']))
        ids = [str(t['id']) for t in d['t']]
        gone = [i for i in self.tree.get_children() if i not in ids]
        if gone:
            self.tree.delete(*gone)
        for row, t in enumerate(d['t']):              # update rows in place instead of rebuilding the table
            name = CLS[t['cls']]
            values = (
                t['id'], '%.2f' % t['x'], '%.2f' % t['y'], '%.2f' % math.hypot(t['x'], t['y']),
                '%.1f' % t['kmh'] if self.speed_shown(t) else '-',
                '%.2f' % t['vr'],
                name + (' \u2022 in zone' if self.in_any(t) else ''))
            if self.tree.exists(ids[row]):
                self.tree.item(ids[row], tags=(name,), values=values)
                self.tree.move(ids[row], '', row)
            else:
                self.tree.insert('', 'end', iid=ids[row], tags=(name,), values=values)
        self.render_relays(d)
        self.update_rows()
        self.draw()

    def update_speeds(self, d):
        """Ground speed of every target in km/h, from its x/y velocity, lightly smoothed per target id."""
        seen = {}
        for t in d['t']:
            raw = math.hypot(t.get('vx', 0.0), t.get('vy', 0.0))
            old = self.spd.get(t['id'])
            v = raw if old is None else old + SPEED_SMOOTH * (raw - old)
            if v < MIN_SPEED_MS:
                v = 0.0                                    # standing still: no jitter on the display
            seen[t['id']] = v
            t['kmh'] = v * MS_TO_KMH
        self.spd = seen

    def render_relays(self, d):
        for i in range(3):
            if not d:
                self.leds[i].configure(fg_color='#3a4452')
                self.rtxt[i].configure(text='-', text_color=MUT)
                continue
            on = bool(d['rl'][i])
            if i < 2:
                self.leds[i].configure(fg_color=GREEN if on else '#3a4452')
                self.rtxt[i].configure(text='ON' if on else 'OFF', text_color=GREEN if on else MUT)
            else:
                self.leds[i].configure(fg_color=GREEN if on else RED)
                self.rtxt[i].configure(text='OK' if on else 'FAULT', text_color=GREEN if on else RED)
        fault = bool(d) and d['fault']
        self.why_lbl.configure(text=('Fault: ' + d['why']) if fault else '')
        if fault:
            self.set_chip(self.fault_lbl, 'FAULT: ' + d['why'], 'bad')
            self.fault_lbl.pack(side='right', padx=(0, 10), before=self.conn_lbl)
        else:
            self.fault_lbl.pack_forget()

    # ------------------------------------------------------------- canvas view
    def fit_scale(self, r):
        return max(1.0, min(self.cw / 2 - 24, self.ch - 36)) / r

    def fit_view(self):
        self.sc, self.cx, self.cy = self.fit_scale(FIT_RANGE), self.cw / 2, self.ch - 18

    def on_resize(self, e):
        if self.cw:
            k = e.width / self.cw
            self.sc *= k
            self.cx *= k
            self.cy = self.cy + (e.height - self.ch)
            self.cw, self.ch = e.width, e.height
        else:
            self.cw, self.ch = e.width, e.height
            self.fit_view()
        self.draw()

    def zoom_at(self, px, py, f):
        ns = min(self.fit_scale(1.5), max(self.fit_scale(MAX_RANGE) * 0.6, self.sc * f))
        k = ns / self.sc
        self.cx, self.cy, self.sc = px - (px - self.cx) * k, py - (py - self.cy) * k, ns

    def zoom_btn(self, f):
        self.zoom_at(self.cw / 2, self.ch / 2, f)
        self.draw()

    def on_wheel(self, e, direction):
        self.zoom_at(e.x, e.y, 1.15 if direction > 0 else 1 / 1.15)
        self.draw()

    def S(self, x, y):
        return self.cx + (-x if self.flip else x) * self.sc, self.cy - y * self.sc

    def raw(self, e):
        return (-1 if self.flip else 1) * (e.x - self.cx) / self.sc, (self.cy - e.y) / self.sc

    def clamped(self, e):
        xs, y = (e.x - self.cx) / self.sc, max(0.0, (self.cy - e.y) / self.sc)
        r = math.hypot(xs, y)
        if r > MAX_RANGE:
            xs, y = xs * MAX_RANGE / r, y * MAX_RANGE / r
        return (-xs if self.flip else xs, y)

    def poly_px(self, pts):
        out = []
        for p in pts:
            out.extend(self.S(*p))
        return out

    def draw_grid(self):
        """Range rings and angle spokes. They only change with zoom, pan, mirror or theme."""
        c = self.cv
        step = next((v for v in (0.5, 1, 2, 5, 10, 20) if v * self.sc >= 60), 20)
        r_ = step
        while r_ <= MAX_RANGE + 1e-6:
            pts = []
            for a in range(-90, 91, 3):
                ar = math.radians(a)
                pts += [self.cx + r_ * math.sin(ar) * self.sc, self.cy - r_ * math.cos(ar) * self.sc]
            c.create_line(pts, fill='#1c2430', width=1, tags='grid')
            c.create_text(self.cx + 6, self.cy - r_ * self.sc - 3, text='%g m' % r_, fill='#4d5a6b', anchor='sw',
                          font=(FONT, 8), tags='grid')
            r_ += step
        for a in range(-90, 91, 30):
            ar = math.radians(a)
            c.create_line(self.cx, self.cy, self.cx + MAX_RANGE * math.sin(ar) * self.sc,
                          self.cy - MAX_RANGE * math.cos(ar) * self.sc, fill='#1c2430', tags='grid')
            c.create_text(self.cx + FIT_RANGE * 1.04 * math.sin(ar) * self.sc, self.cy - FIT_RANGE * 1.04 * math.cos(ar) * self.sc - 8,
                          text='%d\u00b0' % (-a if self.flip else a), fill='#4d5a6b', font=(FONT, 8), tags='grid')

    def draw(self):
        c = self.cv
        if not self.cw:
            c.delete('all')
            return
        if not self.connected:                                 # no ESP32: show only the message, no graph
            c.delete('all')
            self.grid_view = None                              # redraw the grid on the next connect
            c.create_text(self.cw / 2, self.ch * 0.42, text='Connecting\u2026' if self.connecting else 'Not connected',
                          fill='#c9d1d9', font=(FONT, 18, 'bold'))
            c.create_text(self.cw / 2, self.ch * 0.42 + 28, fill='#6e7681', font=(FONT, 11),
                          text='Waiting for the ESP32 to answer.' if self.connecting else 'Pick the COM port at the top and press Connect.')
            return
        view = (self.sc, self.cx, self.cy, self.flip, THEME['light'])
        if view != getattr(self, 'grid_view', None):
            c.delete('all')
            self.draw_grid()
            self.grid_view = view
        else:
            c.delete('!grid')                              # keep the grid, redraw the rest
        for r in self.roads:                                   # roads
            if r.placed and not r.hidden:
                selr = r.id == self.sel
                c.create_polygon(self.poly_px(road_poly(r.a, r.b, r.w)), fill='#111c2b', outline='#58a6ff' if selr else '#3d4b5e',
                                 width=2 if selr else 1, dash=(7, 4))
        for r in self.roads:                                   # zones
            if r.placed and not r.hidden:
                human = self.zone_has_human(r)
                selr = r.id == self.sel
                c.create_polygon(self.poly_px(zone_quad(r)), fill='#3d3410' if human else '#12281c',
                                 outline=YELLOW if human else (GREEN if selr else '#2c6b44'), width=2.5 if selr or human else 1.5)
                q = zone_quad(r)
                px, py = self.S(sum(p[0] for p in q) / 4, sum(p[1] for p in q) / 4)
                c.create_text(px, py, text='ZONE %d' % r.id, fill=YELLOW if human else '#4f9a6c', font=(FONT, 9, 'bold'))
        if self.last:                                          # targets
            for t in self.last['t']:
                name = CLS[t['cls']]
                if not self.vis[name].get():
                    continue
                xp = -t['x'] if self.flip else t['x']
                if t['y'] < 0 or math.hypot(xp, t['y']) > MAX_RANGE:
                    continue
                px, py = self.S(t['x'], t['y'])
                col = COL[name]
                c.create_oval(px - 13, py - 13, px + 13, py + 13, outline=col, width=1, dash=(2, 3))
                c.create_oval(px - 7, py - 7, px + 7, py + 7, fill=col, outline='#ffffff' if self.in_any(t) else col, width=2)
                lbl = str(t['id']) + ('  %.0f km/h' % t['kmh'] if self.speed_shown(t) else '')
                c.create_text(px + 17, py - 1, text=lbl, fill='#c9d1d9', anchor='w', font=(FONT, 9, 'bold'))
        if self.line:                                          # road being drawn
            a, b = self.line
            if math.hypot(b[0] - a[0], b[1] - a[1]) > 0.05:
                c.create_polygon(self.poly_px(road_poly(a, b, ROAD_W_DEF)), fill='#111c2b', outline='')
            pa, pb = self.S(*a), self.S(*b)
            c.create_line(*pa, *pb, fill=ACC, width=2, dash=(6, 4))
            for p in (pa, pb):
                c.create_oval(p[0] - 6, p[1] - 6, p[0] + 6, p[1] + 6, fill=YELLOW, outline='#000')
        # the radar itself
        c.create_arc(self.cx - 16, self.cy - 16, self.cx + 16, self.cy + 16, start=0, extent=180, fill='#21262d', outline='#58a6ff', width=2)
        c.create_oval(self.cx - 3, self.cy - 3, self.cx + 3, self.cy + 3, fill='#58a6ff', outline='')
        sr = self.sel_road()                                   # handles of the selected road
        if sr and sr.placed and not sr.hidden:
            hp = self.road_handles(sr)
            L, d, n, h = rframe(sr.a, sr.b, sr.w)
            m = ((sr.a[0] + sr.b[0]) / 2, (sr.a[1] + sr.b[1]) / 2)
            roots = {'a': sr.a, 'b': sr.b, 'wl': (m[0] + n[0] * h, m[1] + n[1] * h), 'wr': (m[0] - n[0] * h, m[1] - n[1] * h)}
            for k in self.road_handle_keys(sr):
                rx, ry = self.S(*roots[k])
                hx, hy = self.S(*hp[k])
                c.create_line(rx, ry, hx, hy, fill=ACC, width=1.5)
                act = self.drag and self.drag.get('k') == k
                if k in ('a', 'b'):
                    c.create_oval(hx - 7, hy - 7, hx + 7, hy + 7, fill=ACC if act else CV_BG, outline=ACC, width=2)
                else:
                    c.create_rectangle(hx - 6, hy - 6, hx + 6, hy + 6, fill=ACC if act else CV_BG, outline=ACC, width=2)
            for i, p in enumerate(zone_quad(sr)):
                px, py = self.S(*p)
                act = self.drag and self.drag.get('zi') == i
                c.create_rectangle(px - 6, py - 6, px + 6, py + 6, fill=GREEN if act else '#ffffff', outline=GREEN, width=2)
        # overlay message
        msg = None
        if not self.connected:
            msg = 'Not connected' if not self.connecting else 'Connecting\u2026'
            sub = 'Pick the COM port at the top and press Connect.' if not self.connecting else 'Waiting for the ESP32 to answer.'
        elif not self.last:
            msg, sub = 'Waiting for radar data\u2026', 'The radar is starting or the config is being sent.'
        if msg:
            c.create_text(self.cw / 2, self.ch * 0.42, text=msg, fill='#c9d1d9', font=(FONT, 18, 'bold'))
            c.create_text(self.cw / 2, self.ch * 0.42 + 28, text=sub, fill='#6e7681', font=(FONT, 11))

    # ------------------------------------------------------------- road editing
    def sel_road(self):
        return next((r for r in self.roads if r.id == self.sel), None)

    def partner(self, r):
        return next((q for q in self.roads if q is not r and q.placed), None)

    def side_to(self, r, p):
        L, d, n, h = rframe(r.a, r.b, r.w)
        m = ((r.a[0] + r.b[0]) / 2, (r.a[1] + r.b[1]) / 2)
        q = ((p.a[0] + p.b[0]) / 2, (p.a[1] + p.b[1]) / 2)
        return 1 if (q[0] - m[0]) * n[0] + (q[1] - m[1]) * n[1] >= 0 else -1

    def snap_beside(self, a, b, w, pw, side):
        L, d, n, h = rframe(a, b, w)
        off = side * (w + pw) / 2
        return rnd((a[0] + n[0] * off, a[1] + n[1] * off)), rnd((b[0] + n[0] * off, b[1] + n[1] * off))

    def reshape(self, r, a, b, w):
        p = self.partner(r)
        side = self.side_to(r, p) if p else 0
        na, nb, nw = rnd(a), rnd(b), round(w, 2)
        if p:
            pa, pb = self.snap_beside(na, nb, nw, p.w, side)
            if not geom_ok(pa, pb, p.w):
                return False
        if not geom_ok(na, nb, nw):
            return False
        r.a, r.b, r.w = na, nb, nw
        if p:
            p.a, p.b = pa, pb
        return True

    def set_width(self, r, w):
        p = self.partner(r)
        L, d, n, h = rframe(r.a, r.b, r.w)
        sh = -self.side_to(r, p) * (w - r.w) / 2 if p else 0
        return self.reshape(r, (r.a[0] + n[0] * sh, r.a[1] + n[1] * sh), (r.b[0] + n[0] * sh, r.b[1] + n[1] * sh), w)

    def road_handle_keys(self, r):
        p = self.partner(r)
        s = self.side_to(r, p) if p else 0
        return ['a', 'b'] + (['wr'] if s == 1 else ['wl'] if s == -1 else ['wl', 'wr'])

    def road_handles(self, r):
        L, d, n, h = rframe(r.a, r.b, r.w)
        o = 18 / self.sc
        m = ((r.a[0] + r.b[0]) / 2, (r.a[1] + r.b[1]) / 2)
        return {'a': (r.a[0] - d[0] * o, r.a[1] - d[1] * o), 'b': (r.b[0] + d[0] * o, r.b[1] + d[1] * o),
                'wl': (m[0] + n[0] * (h + o), m[1] + n[1] * (h + o)), 'wr': (m[0] - n[0] * (h + o), m[1] - n[1] * (h + o))}

    def select(self, rid):
        self.sel = rid
        self.update_rows()
        self.update_buttons()
        self.draw()

    def deselect(self):
        self.sel = None
        self.update_rows()
        self.update_buttons()
        self.draw()

    def hit_zone_handle(self, e):
        r = self.sel_road()
        if not r or not r.placed or r.hidden:
            return -1
        for i, p in enumerate(zone_quad(r)):
            px, py = self.S(*p)
            if math.hypot(e.x - px, e.y - py) < 14:
                return i
        return -1

    def hit_road_handle(self, e):
        r = self.sel_road()
        if not r or not r.placed or r.hidden:
            return None
        hp = self.road_handles(r)
        for k in self.road_handle_keys(r):
            px, py = self.S(*hp[k])
            if math.hypot(e.x - px, e.y - py) <= 14:
                return k
        return None

    def road_at(self, e):
        x, y = self.raw(e)
        hit = [r for r in self.roads if r.placed and not r.hidden and point_in_poly(road_poly(r.a, r.b, r.w), x, y)]
        return next((r for r in hit if r.id == self.sel), hit[-1] if hit else None)

    def on_press(self, e):
        if not self.connected:                                 # the graph is hidden, so nothing to edit
            return
        self.cv.focus_set()
        zi = self.hit_zone_handle(e)
        if zi >= 0:
            r = self.sel_road()
            self.drag = dict(kind='zone', r=r, zi=zi, init=(r.s0, r.s1, r.u0, r.u1))
            return
        k = self.hit_road_handle(e)
        if k:
            r = self.sel_road()
            p = self.partner(r)
            self.drag = dict(kind='rh', r=r, k=k, p=p, init=(r.a, r.b, r.w), p0=self.raw(e))
            return
        road = None if self.draw_mode else self.road_at(e)
        if road:
            if road.id != self.sel:
                self.select(road.id)
            p = self.partner(road)
            self.drag = dict(kind='move', r=road, p=p, start=(e.x, e.y), a0=road.a, b0=road.b, pa0=p.a if p else None,
                             pb0=p.b if p else None, moved=False)
            return
        if self.draw_mode:
            a = self.clamped(e)
            self.line = (a, a)
            self.drag = dict(kind='line')
            return
        self.drag = dict(kind='pan', x=e.x, y=e.y, cx0=self.cx, cy0=self.cy, moved=False)

    def on_move(self, e):
        d = self.drag
        if not d:
            return
        k = d['kind']
        if k == 'zone':
            r = d['r']
            px, py = self.raw(e)
            L, dd, n, h = rframe(r.a, r.b, r.w)
            dx, dy = px - r.a[0], py - r.a[1]
            s = min(1, max(0, (dx * dd[0] + dy * dd[1]) / L))
            u = min(1, max(-1, (dx * n[0] + dy * n[1]) / h))
            ms, mu = MIN_ZONE / L, MIN_ZONE / h
            s0, s1, u0, u1 = d['init']
            i = d['zi']                                         # corners: 0=(s0,u1) 1=(s1,u1) 2=(s1,u0) 3=(s0,u0)
            if i in (0, 3):
                r.s0 = max(0, min(s, s1 - ms))
            if i in (1, 2):
                r.s1 = min(1, max(s, s0 + ms))
            if i in (0, 1):
                r.u1 = min(1, max(u, u0 + mu))
            if i in (2, 3):
                r.u0 = max(-1, min(u, u1 - mu))
            self.draw()
        elif k == 'rh':
            r, o, p0 = d['r'], d['init'], d['p0']
            px, py = self.raw(e)
            a, b, w = o
            if d['k'] in ('a', 'b'):
                src = o[0] if d['k'] == 'a' else o[1]
                moved = (src[0] + px - p0[0], src[1] + py - p0[1])
                if d['k'] == 'a':
                    a = moved
                else:
                    b = moved
            else:
                L, dd, n, h = rframe(o[0], o[1], o[2])
                proj = (px - p0[0]) * n[0] + (py - p0[1]) * n[1]
                sgn = 1 if d['k'] == 'wl' else -1
                if d['p']:
                    w = min(ROAD_W_MAX, max(ROAD_W_MIN, o[2] + sgn * proj))
                    sh = sgn * (w - o[2]) / 2
                    a, b = (a[0] + n[0] * sh, a[1] + n[1] * sh), (b[0] + n[0] * sh, b[1] + n[1] * sh)
                else:
                    w = min(ROAD_W_MAX, max(ROAD_W_MIN, o[2] + 2 * sgn * proj))
            if self.reshape(r, a, b, w):
                self.update_buttons()
                self.draw()
        elif k == 'line':
            self.line = (self.line[0], self.clamped(e))
            self.draw()
        elif k == 'move':
            dx, dy = e.x - d['start'][0], e.y - d['start'][1]
            if not d['moved'] and math.hypot(dx, dy) > 3:
                d['moved'] = True
            if d['moved']:
                r, p = d['r'], d['p']
                pts = road_poly(d['a0'], d['b0'], r.w) + (road_poly(d['pa0'], d['pb0'], p.w) if p else [])
                mx, my = clamp_translation(pts, dx / self.sc * (-1 if self.flip else 1), -dy / self.sc)
                r.a, r.b = rnd((d['a0'][0] + mx, d['a0'][1] + my)), rnd((d['b0'][0] + mx, d['b0'][1] + my))
                if p:
                    p.a, p.b = rnd((d['pa0'][0] + mx, d['pa0'][1] + my)), rnd((d['pb0'][0] + mx, d['pb0'][1] + my))
                self.draw()
        elif k == 'pan':
            dx, dy = e.x - d['x'], e.y - d['y']
            if not d['moved'] and math.hypot(dx, dy) > 4:
                d['moved'] = True
            if d['moved']:
                self.cx, self.cy = d['cx0'] + dx, d['cy0'] + dy
                self.draw()

    def on_release(self, e):
        d, self.drag = self.drag, None
        if not d:
            return
        k = d['kind']
        if k in ('zone', 'rh'):
            self.draw()
            self.push_zones()
        elif k == 'move':
            if d['moved']:
                self.push_zones()
        elif k == 'line':
            a, b = self.line
            self.line = None
            if math.hypot(b[0] - a[0], b[1] - a[1]) >= MIN_LINE_LEN:
                self.commit_road(a, b)
            else:
                self.refresh_hint('That line is too short. Drag at least %g m.' % MIN_LINE_LEN)
            self.draw()
        elif k == 'pan':
            if not d['moved'] and self.sel is not None:
                self.deselect()

    def on_hover(self, e):
        if self.drag:
            return
        cur = 'arrow'
        if self.hit_zone_handle(e) >= 0 or self.hit_road_handle(e):
            cur = 'hand2'
        elif self.road_at(e):
            cur = 'fleur'
        elif self.draw_mode:
            cur = 'crosshair'
        self.cv.config(cursor=cur)

    def on_escape(self, e):
        if self.line:
            self.line, self.drag = None, None
        elif self.draw_mode:
            self.draw_mode = False
        elif self.sel is not None:
            self.deselect()
            return
        self.update_buttons()
        self.refresh_hint()
        self.draw()

    def commit_road(self, a, b):
        free = next((r for r in self.roads if not r.placed), None)
        if not free or any(r.placed for r in self.roads):
            self.refresh_hint('A road is already drawn. Press + Add to add the second one beside it.')
            return
        w = ROAD_W_DEF
        while w >= ROAD_W_MIN - 1e-9 and not geom_ok(rnd(a), rnd(b), w):
            w -= 0.5
        if w < ROAD_W_MIN - 1e-9:
            self.refresh_hint('That road would reach outside the radar view. Draw it further from the edge.')
            return
        free.a, free.b, free.w = rnd(a), rnd(b), w
        free.reset_zone()
        free.hidden = False
        self.draw_mode = False
        self.select(free.id)
        self.push_zones()
        self.refresh_hint('%s created with its zone inside.' % free.name)

    def add_road(self):
        base = next((r for r in self.roads if r.placed), None)
        free = next((r for r in self.roads if not r.placed), None)
        if not base:
            self.refresh_hint('Draw the first road before adding another one.')
            return
        if not free:
            self.refresh_hint('Both roads are already added.')
            return
        nx = rframe(base.a, base.b, base.w)[2][0] * (-1 if self.flip else 1)
        pref = -1 if nx < -0.001 else 1
        for side in (pref, -pref):
            w = base.w
            while w >= ROAD_W_MIN - 1e-9:
                a, b = self.snap_beside(base.a, base.b, base.w, w, side)
                if geom_ok(a, b, w):
                    free.a, free.b, free.w, free.hidden = a, b, round(w, 2), False
                    free.reset_zone()
                    self.select(free.id)
                    self.push_zones()
                    self.refresh_hint('%s added beside %s. The two roads are joined and move together.' % (free.name, base.name))
                    return
                w -= 0.5
        self.refresh_hint('There is no room beside the road inside the radar view. Move it or make it narrower.')

    def on_draw_btn(self):
        if any(r.placed for r in self.roads):
            self.add_road()
            return
        self.draw_mode = not self.draw_mode
        self.update_buttons()
        self.refresh_hint()

    def reset_zone(self):
        r = self.sel_road()
        if r and r.placed:
            r.reset_zone()
            self.draw()
            self.push_zones()

    def delete_road(self):
        r = self.sel_road()
        if r and r.placed:
            r.clear()
            self.after_edit('%s and its zone deleted.' % r.name)

    def clear_all(self):
        for r in self.roads:
            r.clear()
        self.draw_mode, self.line = False, None
        self.after_edit('All roads cleared.')

    def after_edit(self, msg):
        self.update_rows()
        self.update_buttons()
        self.draw()
        self.push_zones()
        self.refresh_hint(msg)

    def toggle_hidden(self, r):
        r.hidden = not r.hidden
        self.update_rows()
        self.draw()

    def on_width(self, val):
        r = self.sel_road()
        if not r or not r.placed:
            return
        w = round(float(val) * 2) / 2
        if abs(w - r.w) < 1e-6:
            return
        if self.set_width(r, w):
            self.w_val.configure(text='%.1f m' % r.w)
            self.draw()
            self.push_zones()
        else:
            self.w_scale.set(r.w)

    def on_flip(self):
        self.flip = bool(self.flip_sw.get())
        self.draw()
        self.push_zones()

    def update_rows(self):
        for r in self.roads:
            z = self.zrows[r.id]
            on = bool(self.last) and r.placed and bool(self.last['z'][r.id - 1])
            other = any(q.placed for q in self.roads if q is not r)
            sel = r.id == self.sel
            z['frame'].configure(fg_color='#2b2608' if on else ('#10233a' if sel else CARD2), border_color=ACC if sel else LINE)
            if not r.placed:
                txt = 'not added' if other else 'not drawn'
            elif not self.last:
                txt = 'placed'
            else:
                txt = 'OBJECT' if on else 'clear'
            z['st'].configure(text=txt, text_color=YELLOW if on else MUT)
            if not r.placed and other:
                z['add'].grid()
            else:
                z['add'].grid_remove()
            if r.placed:
                z['hide'].grid()
                z['hide'].configure(text='Show' if r.hidden else 'Hide')
            else:
                z['hide'].grid_remove()

    def update_buttons(self):
        r = self.sel_road()
        has = bool(r and r.placed)
        n = sum(1 for q in self.roads if q.placed)
        self.b_draw.configure(text='+ Add road' if n else ('Cancel drawing' if self.draw_mode else 'Draw road'),
                              state='disabled' if n >= len(self.roads) else 'normal')
        self.b_zreset.configure(state='normal' if has else 'disabled')
        self.b_del.configure(text='Delete %s' % (r.name if r else 'road'), state='normal' if has else 'disabled')
        self.b_all.configure(state='normal' if n else 'disabled')
        self.w_scale.configure(state='normal' if has else 'disabled')
        both = all(q.placed for q in self.roads)
        self.w_lbl.configure(text=('Width \u00b7 ' + r.name) if has and both else 'Road width')
        if has:
            self.w_scale.set(r.w)
            self.w_val.configure(text='%.1f m' % r.w)
        else:
            self.w_val.configure(text='-')

    def refresh_hint(self, prefix=''):
        placed = [r for r in self.roads if r.placed]
        if not placed:
            t = 'Press Draw road, then drag ONE line on the radar view. A road with its zone inside appears.'
        elif len(placed) == 2:
            t = 'The two roads move together. Blue handles change length and width, white squares resize the zone. Select a road to use the width slider.'
        else:
            t = 'Drag the road to move it. Round handle = length/direction, square = width, white squares = zone size. Press + Add for the second road.'
        if self.draw_mode:
            t += ' Drawing is on: drag on empty space.'
        self.hint.configure(text=(prefix + '\n' if prefix else '') + t)

    # ------------------------------------------------------------- zones <-> ESP32
    def zones_text(self):
        t = 'flip %d\n' % int(self.flip)
        for r in self.roads:
            if r.placed:
                t += 'road %d %s\n' % (r.id, ' '.join(str(v) for v in (r.a[0], r.a[1], r.b[0], r.b[1], r.w)) +
                                       ' %.3f %.3f %.3f %.3f' % (r.s0, r.s1, r.u0, r.u1))
        for r in self.roads:
            q = ' '.join('%.2f %.2f' % rnd(p) for p in zone_quad(r)) if r.placed else ''
            t += ('poly %d %s' % (r.id, q)).strip() + '\n'
        return t

    def push_zones(self):
        if self.push_job:
            self.root.after_cancel(self.push_job)
        self.push_job = self.root.after(250, self._push)

    def _push(self):
        self.push_job = None
        if self.connected:
            self.req('zones.set', self.zones_text())

    def on_zones(self, payload):
        try:
            z = json.loads(payload)
        except Exception:
            return
        self.flip = bool(z.get('flip'))
        if self.flip:
            self.flip_sw.select()
        else:
            self.flip_sw.deselect()
        for r in self.roads:
            r.clear()
        for q in z.get('roads', []):
            v = q.get('v', [])
            r = next((x for x in self.roads if x.id == q['id']), None)
            if r and len(v) == 9:
                r.a, r.b, r.w = (v[0], v[1]), (v[2], v[3]), v[4]
                r.s0, r.s1, r.u0, r.u1 = v[5:9]
        pl = [r for r in self.roads if r.placed]
        if len(pl) == 2:                                        # two roads are always joined
            base, oth = pl
            s0 = self.side_to(base, oth)
            for s in (s0, -s0):
                a, b = self.snap_beside(base.a, base.b, base.w, oth.w, s)
                if geom_ok(a, b, oth.w):
                    oth.a, oth.b = a, b
                    break
            else:
                oth.clear()
        self.update_rows()
        self.update_buttons()
        self.refresh_hint()
        self.draw()

    # ------------------------------------------------------------- config tab
    def cfg_count(self, text):
        return sum(1 for s in text.splitlines() if s.strip() and not s.strip().startswith('%'))

    def cfg_get_text(self):
        return self.cfg_text.get('1.0', 'end')

    def cfg_set_text(self, text):
        self.cfg_text.delete('1.0', 'end')
        self.cfg_text.insert('1.0', text)

    def cfg_load(self):
        def got(p):
            self.cfg_set_text(p)
            self.cfg_info.configure(text='Config on the ESP32: %d commands' % self.cfg_count(p), text_color=MUT)
        self.req('cfg.get', cb=got)

    def cfg_save(self, text=None):
        text = (text if isinstance(text, str) else self.cfg_get_text()).replace('\r\n', '\n').strip() + '\n'
        if len(text) < 10 or len(text) > 12000:
            messagebox.showerror('Config', 'The config must be between 10 and 12000 characters (the ESP32 limit).')
            return
        if self.cfg_count(text) < 5 or 'sensorStart' not in text:
            if not messagebox.askyesno('Config', 'This does not look like a radar config (needs a sensorStart line). Save it anyway?'):
                return

        def saved(_):
            msg = 'Saved to the ESP32: %d commands' % self.cfg_count(text)
            if self.cfg_send.get():
                self.req('apply')
                msg += '  \u00b7  sending to the radar, see the Device log'
            self.cfg_info.configure(text=msg, text_color=GREEN)
        self.req('cfg.set', text, cb=saved, err=lambda m: messagebox.showerror('Config', m))

    def cfg_import(self):
        f = filedialog.askopenfilename(filetypes=[('Radar config', '*.cfg *.txt'), ('All files', '*.*')])
        if not f:
            return
        with open(f, 'r', encoding='utf-8', errors='replace') as fh:
            text = fh.read()
        self.cfg_set_text(text)
        self.cfg_save(text)

    def cfg_export(self):
        f = filedialog.asksaveasfilename(defaultextension='.cfg', initialfile='radar.cfg')
        if f:
            with open(f, 'w', encoding='utf-8') as fh:
                fh.write(self.cfg_get_text().rstrip('\n') + '\n')

    def cfg_default(self):
        if messagebox.askyesno('Config', 'Replace the stored config with the built-in default?'):
            def done(_):
                self.cfg_load()
                if self.cfg_send.get():
                    self.req('apply')
            self.req('cfg.default', cb=done)


def main():
    if len(sys.argv) > 1 and sys.argv[1] == '--esptool':      # used by the Flash page when this program is a packaged exe
        for name, fd in (('stdout', 1), ('stderr', 2)):
            if getattr(sys, name) is None:                    # windowed exe has no console: use the pipe the app gave us
                try:
                    setattr(sys, name, open(fd, 'w', encoding='utf-8', errors='replace', closefd=False))
                except OSError:
                    setattr(sys, name, open(os.devnull, 'w'))
        import esptool
        sys.argv = ['esptool'] + sys.argv[2:]
        esptool._main()
        return
    ap = argparse.ArgumentParser(description='V-LD3 Radar desktop app (USB cable)')
    ap.add_argument('--port', help='serial port, e.g. COM5 (connects automatically)')
    ap.add_argument('--baud', type=int, default=DEFAULT_BAUD)
    a = ap.parse_args()
    ctk.set_appearance_mode('dark')
    root = ctk.CTk()
    App(root, a.port, a.baud)
    root.mainloop()


if __name__ == '__main__':
    main()
