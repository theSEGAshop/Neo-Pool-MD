#!/usr/bin/env python3
"""Neo-Pool Link - the PC side of the Neo-Pool MD link adapter (Python 3.8+, standard library only).

  python npl_link.py                 the window: Relay / Adapter / Help
  python npl_link.py relay [port]    the relay server only, in this console window
  python npl_link.py uf2 out.uf2 --ssid NAME --password PW --server HOST [--port 4646] [--room ROOM]
                         [--name NAME] [--firmware npl_adapter.uf2]
                                     write a ready-to-flash UF2 (firmware + settings) without the window

The relay: both link adapters connect to it and give the same room code; it passes their frames between
them (adapter/pico/main.c describes the protocol). Run it on a PC the other player's adapter can reach:
the window tries to open the port on your router (UPnP) and shows the address to give them.

The adapter: the firmware (npl_adapter.uf2, built by the GitHub workflow) plus one 256-byte block with the
settings (adapter/pico/config.h), copied onto the Pico 2 W when it shows up as a drive (hold BOOTSEL while
plugging it in). The settings are remembered in npl_link_settings.json next to this file, on this PC only.
"""
import asyncio, json, os, random, re, socket, string, struct, sys, threading, time, urllib.request
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
SETTINGS = os.path.join(HERE, "npl_link_settings.json")
DEFAULT_PORT = 4646
DEFAULT_FIRMWARE = os.path.join(HERE, "npl_adapter.uf2")
DEFAULT_RELEASE = "https://api.github.com/repos/thesegashop/neopool-md/releases/latest"

# ------------------------------------------------------------------------------------------ settings block
CONFIG_MAGIC = 0x414C504E          # "NPLA"
CONFIG_VERSION = 1
FLASH_BASE = 0x10000000
CONFIG_ADDR = FLASH_BASE + 4 * 1024 * 1024 - 4096   # the last 4 KB sector of the Pico 2 W's 4 MB flash
# config.h: magic u32, version u8, pad[3], ssid[33], pass[65], server[64], port u16, room[17], name[17], sum u32
CONFIG_FMT = "<IB3s33s65s64sH17s17s"
CONFIG_PAD = 2                                      # C pads the 206 bytes above to 208 for the u32 sum
CONFIG_SIZE = struct.calcsize(CONFIG_FMT) + CONFIG_PAD + 4   # = 212, sizeof(npl_config_t)


def _cstr(s, n):
    b = s.encode("utf-8")[: n - 1]
    return b + b"\0" * (n - len(b))


def config_block(ssid, password, server, port, room, name):
    body = struct.pack(CONFIG_FMT, CONFIG_MAGIC, CONFIG_VERSION, b"\0\0\0", _cstr(ssid, 33), _cstr(password, 65),
                       _cstr(server, 64), int(port), _cstr(room, 17), _cstr(name, 17))
    body += b"\0" * CONFIG_PAD                        # to the u32 sum's 4-byte boundary
    s = sum(body) & 0xFFFFFFFF
    blob = body + struct.pack("<I", s)
    assert len(blob) == CONFIG_SIZE
    return blob + b"\xff" * (256 - len(blob))        # one flash page


# -------------------------------------------------------------------------------------------------- UF2
UF2_MAGIC0, UF2_MAGIC1, UF2_END = 0x0A324655, 0x9E5D5157, 0x0AB16F30
UF2_FLAG_FAMILY = 0x00002000
RP2350_ARM_S = 0xE48BFF59


def uf2_blocks(data):
    if len(data) % 512:
        raise ValueError("not a UF2 file (size is not a multiple of 512)")
    out = []
    for off in range(0, len(data), 512):
        b = data[off:off + 512]
        m0, m1, flags, addr, size, no, num, fam = struct.unpack("<8I", b[:32])
        end, = struct.unpack("<I", b[508:512])
        if m0 != UF2_MAGIC0 or m1 != UF2_MAGIC1 or end != UF2_END:
            raise ValueError("not a UF2 file (bad block at %d)" % off)
        out.append({"flags": flags, "addr": addr, "size": size, "no": no, "num": num, "fam": fam, "data": b[32:32 + size]})
    return out


def uf2_pack(blocks):
    out = bytearray()
    for b in blocks:
        payload = b["data"] + b"\0" * (476 - len(b["data"]))
        out += struct.pack("<8I", UF2_MAGIC0, UF2_MAGIC1, b["flags"], b["addr"], len(b["data"]), b["no"], b["num"], b["fam"])
        out += payload + struct.pack("<I", UF2_END)
    return bytes(out)


def build_uf2(firmware, cfg_page):
    """The firmware's blocks plus the settings page (replacing any settings page already in it), the
    firmware family's blocks numbered again. Blocks of other families (RP2350's 'absolute' block) stay."""
    blocks = uf2_blocks(firmware)
    fams = {b["fam"] for b in blocks if b["flags"] & UF2_FLAG_FAMILY}
    if RP2350_ARM_S not in fams:
        raise ValueError("this UF2 is not for the Pico 2 / RP2350 (Arm): use npl_adapter.uf2 from the build")
    main = [b for b in blocks if b["fam"] == RP2350_ARM_S and not (CONFIG_ADDR <= b["addr"] < CONFIG_ADDR + 4096)]
    if not main:
        raise ValueError("the UF2 has no firmware in it")
    if max(b["addr"] + b["size"] for b in main) > CONFIG_ADDR:
        raise ValueError("the firmware is too big: it reaches the settings sector")
    main.append({"flags": UF2_FLAG_FAMILY, "addr": CONFIG_ADDR, "size": 256, "no": 0, "num": 0, "fam": RP2350_ARM_S, "data": cfg_page})
    for i, b in enumerate(main):
        b["no"], b["num"] = i, len(main)
    others = [b for b in blocks if b["fam"] != RP2350_ARM_S]
    return uf2_pack(others + main)


def find_pico_drives():
    """Drives that are a Pico 2 in BOOTSEL mode (INFO_UF2.TXT naming the RP2350)."""
    roots = []
    if os.name == "nt":
        roots = ["%s:\\" % c for c in string.ascii_uppercase[3:]]
    else:
        for base in ("/media", "/run/media", "/Volumes", "/mnt"):
            if os.path.isdir(base):
                for d, subs, _ in os.walk(base):
                    roots += [os.path.join(d, s) for s in subs]
                    if d.count(os.sep) - base.count(os.sep) >= 1:
                        subs[:] = []
    found = []
    for r in roots:
        try:
            with open(os.path.join(r, "INFO_UF2.TXT"), "r", errors="replace") as f:
                if "RP2350" in f.read():
                    found.append(r)
        except OSError:
            pass
    return found


def download_firmware(url=DEFAULT_RELEASE, dest=DEFAULT_FIRMWARE):
    """The newest npl_adapter.uf2 from the GitHub releases (url: the API's releases/latest, or a direct
    link to a .uf2)."""
    req = urllib.request.Request(url, headers={"User-Agent": "npl-link", "Accept": "application/vnd.github+json"})
    with urllib.request.urlopen(req, timeout=20) as r:
        data = r.read()
    if not data.startswith(struct.pack("<II", UF2_MAGIC0, UF2_MAGIC1)):
        rel = json.loads(data.decode("utf-8"))
        asset = next((a for a in rel.get("assets", []) if a.get("name", "").endswith(".uf2")), None)
        if not asset:
            raise ValueError("the latest release has no .uf2 file")
        req = urllib.request.Request(asset["browser_download_url"], headers={"User-Agent": "npl-link"})
        with urllib.request.urlopen(req, timeout=60) as r:
            data = r.read()
    uf2_blocks(data)                                 # check it
    with open(dest, "wb") as f:
        f.write(data)
    return dest


# ------------------------------------------------------------------------------------------------- relay
class Relay:
    """Rooms of two adapters. Frames: [length, 2 bytes big-endian][body]. First from an adapter:
    'J' room '\\0' name. To an adapter: 'W' alone, 'P' the other is here, 'G' it has gone, 'K' keepalive,
    'F' the room is full. 'S' and 'D' frames go to the other adapter of the room as they are."""

    KEEPALIVE = 3.0
    TIMEOUT = 12.0

    def __init__(self, port=DEFAULT_PORT, log=print):
        self.port, self.log = port, log
        self.rooms = {}                              # room -> [client, ...]
        self.loop = None
        self.server = None
        self.frames = 0

    @staticmethod
    def frame(body):
        return struct.pack(">H", len(body)) + body

    async def _send(self, c, body):
        try:
            c["w"].write(self.frame(body))
            await c["w"].drain()
        except (ConnectionError, OSError):
            pass

    async def _read(self, r):
        hdr = await asyncio.wait_for(r.readexactly(2), self.TIMEOUT)
        n, = struct.unpack(">H", hdr)
        if n > 600:
            raise ValueError("frame too long")
        return await asyncio.wait_for(r.readexactly(n), self.TIMEOUT) if n else b""

    async def _client(self, r, w):
        peer = w.get_extra_info("peername")
        c = {"r": r, "w": w, "room": None, "name": "?", "addr": "%s:%s" % (peer[0], peer[1]) if peer else "?"}
        try:
            j = await self._read(r)
            if not j or j[:1] != b"J":
                return
            room, _, name = j[1:].partition(b"\0")
            c["room"] = room.decode("utf-8", "replace")[:16] or "-"
            c["name"] = name.decode("utf-8", "replace")[:16] or "adapter"
            members = self.rooms.setdefault(c["room"], [])
            if len(members) >= 2:
                await self._send(c, b"F")
                self.log("room %s is full: %s (%s) turned away" % (c["room"], c["name"], c["addr"]))
                c["room"] = None
                return
            members.append(c)
            self.log("%s (%s) joined room %s (%d/2)" % (c["name"], c["addr"], c["room"], len(members)))
            if len(members) == 2:
                for m in members:
                    await self._send(m, b"P")
            else:
                await self._send(c, b"W")
            while True:
                body = await self._read(r)
                if body[:1] in (b"S", b"D"):
                    for m in self.rooms.get(c["room"], []):
                        if m is not c:
                            await self._send(m, body)
                            self.frames += 1
        except (asyncio.IncompleteReadError, asyncio.TimeoutError, ConnectionError, OSError, ValueError):
            pass
        finally:
            members = self.rooms.get(c["room"]) if c["room"] else None
            if members and c in members:
                members.remove(c)
                self.log("%s left room %s" % (c["name"], c["room"]))
                for m in members:
                    await self._send(m, b"G")
                if not members:
                    self.rooms.pop(c["room"], None)
            try:
                w.close()
            except Exception:
                pass

    async def _keepalive(self):
        while True:
            await asyncio.sleep(self.KEEPALIVE)
            for members in list(self.rooms.values()):
                for m in list(members):
                    await self._send(m, b"K")

    async def run(self):
        self.server = await asyncio.start_server(self._client, "0.0.0.0", self.port)
        self.log("relay listening on port %d" % self.port)
        ka = asyncio.ensure_future(self._keepalive())
        try:
            async with self.server:
                await self.server.serve_forever()
        finally:
            ka.cancel()

    def start_thread(self):
        """Runs in a background thread (the window); stop() ends it."""
        def go():
            self.loop = asyncio.new_event_loop()
            asyncio.set_event_loop(self.loop)
            try:
                self.loop.run_until_complete(self.run())
            except (asyncio.CancelledError, OSError) as e:
                if isinstance(e, OSError):
                    self.log("relay could not start: %s" % e)
            finally:
                self.loop.close()
        t = threading.Thread(target=go, daemon=True)
        t.start()
        return t

    def stop(self):
        """From another thread (the window): closes the server and every connection."""
        loop = self.loop
        if not loop or loop.is_closed():
            return
        def halt():
            if self.server:
                self.server.close()
            for task in asyncio.all_tasks(loop):
                task.cancel()
        loop.call_soon_threadsafe(halt)


# -------------------------------------------------------------------------------- UPnP (the router's port)
def local_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.0.2.1", 9))                   # no packet is sent: this only picks the route
        return s.getsockname()[0]
    finally:
        s.close()


def upnp_open_port(port, log=print, timeout=3.0):
    """Asks the router (UPnP IGD) to send TCP `port` to this PC. Returns the router's public IP, or None."""
    msg = ("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n"
           "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n").encode()
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    s.settimeout(timeout)
    locations = []
    try:
        s.sendto(msg, ("239.255.255.250", 1900))
        end = time.time() + timeout
        while time.time() < end:
            try:
                data, _ = s.recvfrom(4096)
            except socket.timeout:
                break
            m = re.search(rb"(?im)^location:\s*(\S+)", data)
            if m and m.group(1).decode() not in locations:
                locations.append(m.group(1).decode())
    finally:
        s.close()
    if not locations:
        log("UPnP: no router answered (UPnP may be off on it)")
        return None
    for loc in locations:
        try:
            with urllib.request.urlopen(loc, timeout=timeout) as r:
                xml = r.read()
            root = ET.fromstring(xml)
            ns = {"d": "urn:schemas-upnp-org:device-1-0"}
            for svc in root.iter("{urn:schemas-upnp-org:device-1-0}service"):
                st = svc.findtext("d:serviceType", default="", namespaces=ns)
                if "WANIPConnection" not in st and "WANPPPConnection" not in st:
                    continue
                ctl = svc.findtext("d:controlURL", default="", namespaces=ns)
                base = re.match(r"(https?://[^/]+)", loc).group(1)
                url = ctl if ctl.startswith("http") else base + ("" if ctl.startswith("/") else "/") + ctl
                ip = local_ip()
                args = ("<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort><NewProtocol>TCP</NewProtocol>"
                        "<NewInternalPort>%d</NewInternalPort><NewInternalClient>%s</NewInternalClient><NewEnabled>1</NewEnabled>"
                        "<NewPortMappingDescription>Neo-Pool link relay</NewPortMappingDescription><NewLeaseDuration>0</NewLeaseDuration>") % (port, port, ip)
                _soap(url, st, "AddPortMapping", args, timeout)
                out = _soap(url, st, "GetExternalIPAddress", "", timeout)
                m = re.search(rb"<NewExternalIPAddress>([^<]*)<", out)
                pub = m.group(1).decode() if m else None
                log("UPnP: the router now sends port %d to this PC (%s); public address %s" % (port, ip, pub or "unknown"))
                return pub
        except Exception as e:                       # routers vary: try the next one
            log("UPnP: %s" % e)
    log("UPnP: the router did not accept the port mapping")
    return None


def _soap(url, st, action, args, timeout):
    body = ('<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" '
            's:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body><u:%s xmlns:u="%s">%s</u:%s>'
            '</s:Body></s:Envelope>') % (action, st, args, action)
    req = urllib.request.Request(url, data=body.encode(), headers={
        "Content-Type": 'text/xml; charset="utf-8"', "SOAPAction": '"%s#%s"' % (st, action)})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def random_room():
    return "".join(random.choice("ABCDEFGHJKLMNPQRSTUVWXYZ23456789") for _ in range(6))


def load_settings():
    try:
        with open(SETTINGS) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_settings(d):
    try:
        with open(SETTINGS, "w") as f:
            json.dump(d, f, indent=2)
    except OSError:
        pass


# ---------------------------------------------------------------------------------------------- window
HELP = """NEO-POOL LINK ADAPTER (Raspberry Pi Pico 2 W)

WIRING - through a 4-channel (or 8-channel) bidirectional level shifter (BSS138 type):
  console port 2 (DB9)          shifter            Pico 2 W
  pin 1  D0  ------------------ HV1 / LV1 -------- GP2  (pin 4)
  pin 2  D1  ------------------ HV2 / LV2 -------- GP3  (pin 5)
  pin 3  D2  ------------------ HV3 / LV3 -------- GP4  (pin 6)
  pin 4  D3  ------------------ HV4 / LV4 -------- GP5  (pin 7)
  pin 9  TR  ------------------ HV5 / LV5 -------- GP6  (pin 9)   the console's strobe (read)
  pin 7  TH  ------------------ HV6 / LV6 -------- GP7  (pin 10)  our strobe
  pin 5  +5V ------------------ HV (reference only)
                                LV --------------- 3V3(OUT) (pin 36)
  pin 8  GND ------------------ GND -------------- GND  (pin 3 or 8)
Power the Pico from USB (a phone charger is fine). Do NOT connect the console's +5V to the Pico's VBUS/VSYS.
Pins 6 (TL) is not used.

LED:  off = no Wi-Fi   slow blink = reaching the relay   one blink a second = waiting for the other adapter
      double blink = both adapters there, waiting for the consoles   on = linked   fast flicker = no settings

PLAYING: plug the adapter into port 2 (consoles off), switch on, Options > LINK PLAY, one console HOST and the
other JOIN - the same as with the link cable. Both adapters must use the same relay and the same room.

RELAY: one PC runs the relay (Relay tab). If it is at your home, your router has to pass the port to this PC:
"Open the port on my router" asks it (UPnP). Give the other player the public address and port shown.
"""


def run_window():
    import tkinter as tk
    from tkinter import ttk, filedialog, messagebox
    st = load_settings()
    win = tk.Tk()
    win.title("Neo-Pool Link")
    win.geometry("720x560")
    nb = ttk.Notebook(win)
    nb.pack(fill="both", expand=True)
    logq = []

    def log(msg):
        logq.append(time.strftime("%H:%M:%S ") + msg)

    # --- relay tab
    rt = ttk.Frame(nb, padding=10); nb.add(rt, text="Relay")
    port_v = tk.StringVar(value=str(st.get("relay_port", DEFAULT_PORT)))
    pub_v = tk.StringVar(value="")
    relay = {"r": None}
    row = ttk.Frame(rt); row.pack(fill="x")
    ttk.Label(row, text="Port").pack(side="left")
    ttk.Entry(row, textvariable=port_v, width=7).pack(side="left", padx=5)

    def start_relay():
        if relay["r"]:
            return
        relay["r"] = Relay(int(port_v.get() or DEFAULT_PORT), log)
        relay["r"].start_thread()
        st["relay_port"] = int(port_v.get() or DEFAULT_PORT); save_settings(st)
        start_b.config(state="disabled"); stop_b.config(state="normal")

    def stop_relay():
        if relay["r"]:
            relay["r"].stop(); relay["r"] = None; log("relay stopped")
        start_b.config(state="normal"); stop_b.config(state="disabled")

    def upnp():
        def go():
            pub = upnp_open_port(int(port_v.get() or DEFAULT_PORT), log)
            if pub:
                pub_v.set("Give the other player:  %s  port %s" % (pub, port_v.get()))
        threading.Thread(target=go, daemon=True).start()

    start_b = ttk.Button(row, text="Start relay", command=start_relay); start_b.pack(side="left", padx=5)
    stop_b = ttk.Button(row, text="Stop", command=stop_relay, state="disabled"); stop_b.pack(side="left")
    ttk.Button(row, text="Open the port on my router (UPnP)", command=upnp).pack(side="left", padx=10)
    ttk.Label(rt, textvariable=pub_v, font=("TkDefaultFont", 11, "bold")).pack(anchor="w", pady=6)
    try:
        here_ip = local_ip()
    except OSError:
        here_ip = "not connected"
    ttk.Label(rt, text="This PC on your network: %s" % here_ip).pack(anchor="w")
    logbox = tk.Text(rt, height=20, state="disabled"); logbox.pack(fill="both", expand=True, pady=6)

    # --- adapter tab
    at = ttk.Frame(nb, padding=10); nb.add(at, text="Adapter")
    fields = [("Wi-Fi name", "ssid", ""), ("Wi-Fi password", "password", ""), ("Relay server (IP or name)", "server", ""),
              ("Relay port", "port", str(DEFAULT_PORT)), ("Room code (the same on both adapters)", "room", random_room()),
              ("Adapter name", "name", "ADAPTER"), ("Firmware (.uf2)", "firmware", DEFAULT_FIRMWARE)]
    vars_ = {}
    for i, (label, key, dflt) in enumerate(fields):
        ttk.Label(at, text=label).grid(row=i, column=0, sticky="w", pady=3)
        v = tk.StringVar(value=str(st.get("adapter", {}).get(key, dflt)))
        e = ttk.Entry(at, textvariable=v, width=44, show="*" if key == "password" else "")
        e.grid(row=i, column=1, sticky="we", pady=3)
        vars_[key] = v
    ttk.Button(at, text="New room code", command=lambda: vars_["room"].set(random_room())).grid(row=4, column=2, padx=5)
    ttk.Button(at, text="Browse...", command=lambda: vars_["firmware"].set(
        filedialog.askopenfilename(filetypes=[("UF2", "*.uf2")]) or vars_["firmware"].get())).grid(row=6, column=2, padx=5)
    status = tk.StringVar(value="")
    ttk.Label(at, textvariable=status, wraplength=640).grid(row=9, column=0, columnspan=3, sticky="w", pady=10)

    def values():
        d = {k: v.get().strip() for k, v in vars_.items()}
        st["adapter"] = {k: d[k] for k in d}; save_settings(st)
        if not d["ssid"] or not d["server"] or not d["room"]:
            raise ValueError("fill in the Wi-Fi name, the relay server and the room code")
        return d

    def make():
        d = values()
        if not os.path.exists(d["firmware"]):
            raise ValueError("no firmware file: press 'Get the latest firmware' first")
        with open(d["firmware"], "rb") as f:
            fw = f.read()
        return build_uf2(fw, config_block(d["ssid"], d["password"], d["server"], int(d["port"] or DEFAULT_PORT), d["room"], d["name"]))

    def get_fw():
        def go():
            try:
                status.set("Downloading the latest firmware..."); p = download_firmware(dest=vars_["firmware"].get() or DEFAULT_FIRMWARE)
                status.set("Firmware saved: %s" % p)
            except Exception as e:
                status.set("Download failed: %s" % e)
        threading.Thread(target=go, daemon=True).start()

    def save_file():
        try:
            data = make()
        except Exception as e:
            messagebox.showerror("Neo-Pool Link", str(e)); return
        p = filedialog.asksaveasfilename(defaultextension=".uf2", initialfile="npl_adapter_%s.uf2" % vars_["name"].get().strip())
        if p:
            with open(p, "wb") as f:
                f.write(data)
            status.set("Saved %s - drag it onto the Pico's drive (hold BOOTSEL while plugging it in)." % p)

    waiting = {"on": False}

    def write_pico():
        try:
            data = make()
        except Exception as e:
            messagebox.showerror("Neo-Pool Link", str(e)); return
        waiting["on"] = True
        status.set("Waiting for the Pico: hold its BOOTSEL button while you plug it into this PC...")

        def poll():
            if not waiting["on"]:
                return
            drives = find_pico_drives()
            if not drives:
                win.after(500, poll); return
            waiting["on"] = False
            try:
                with open(os.path.join(drives[0], "npl_adapter.uf2"), "wb") as f:
                    f.write(data)
                status.set("Done: written to %s. The Pico restarts by itself with the new settings." % drives[0])
            except OSError as e:
                status.set("Could not write to %s: %s" % (drives[0], e))
        poll()

    btns = ttk.Frame(at); btns.grid(row=8, column=0, columnspan=3, sticky="w", pady=8)
    ttk.Button(btns, text="Get the latest firmware", command=get_fw).pack(side="left")
    ttk.Button(btns, text="Write to the Pico", command=write_pico).pack(side="left", padx=8)
    ttk.Button(btns, text="Save as a .uf2 file", command=save_file).pack(side="left")
    at.columnconfigure(1, weight=1)

    # --- help tab
    ht = ttk.Frame(nb, padding=10); nb.add(ht, text="Help")
    hb = tk.Text(ht, wrap="none", font=("Courier New", 9)); hb.insert("1.0", HELP); hb.config(state="disabled")
    hb.pack(fill="both", expand=True)

    def pump():
        if logq:
            logbox.config(state="normal")
            while logq:
                logbox.insert("end", logq.pop(0) + "\n")
            logbox.see("end"); logbox.config(state="disabled")
        win.after(200, pump)
    pump()
    win.mainloop()


def main(argv):
    if len(argv) > 1 and argv[1] == "relay":
        port = int(argv[2]) if len(argv) > 2 else DEFAULT_PORT
        asyncio.run(Relay(port).run())
    elif len(argv) > 1 and argv[1] == "uf2":
        import argparse
        p = argparse.ArgumentParser(prog="npl_link.py uf2")
        p.add_argument("out"); p.add_argument("--ssid", required=True); p.add_argument("--password", default="")
        p.add_argument("--server", required=True); p.add_argument("--port", type=int, default=DEFAULT_PORT)
        p.add_argument("--room", default=None); p.add_argument("--name", default="ADAPTER")
        p.add_argument("--firmware", default=DEFAULT_FIRMWARE)
        a = p.parse_args(argv[2:])
        room = a.room or random_room()
        with open(a.firmware, "rb") as f:
            fw = f.read()
        data = build_uf2(fw, config_block(a.ssid, a.password, a.server, a.port, room, a.name))
        with open(a.out, "wb") as f:
            f.write(data)
        print("wrote %s (room %s)" % (a.out, room))
    else:
        run_window()


if __name__ == "__main__":
    main(sys.argv)
