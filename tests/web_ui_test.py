"""web_ui_test.py - the browser page (adapter/web/neopool_link.html) in headless Chrome, two players in
"This browser" mode, with a test message server (WebSockets routed by Playwright) and a stand-in emulator
(tests/web_mock_emu.js) in place of the WebAssembly one. Checks: both see each other, switch the game on,
challenge and pair securely (both show "Pairing secure" and the same check code); the room reaches both emulators; the browser adapters carry messages both ways; keys
reach the game; the save memory is kept and restored; ending the pairing takes both out of the room.

    python3 tests/web_ui_test.py [chrome-path]       (needs: pip install playwright; a Chrome or Chromium)
Screenshots go to /tmp/web_ui_*.png.
"""
import asyncio, http.server, os, shutil, sys, tempfile, threading
from playwright.async_api import async_playwright

HERE = os.path.dirname(os.path.abspath(__file__))
CHROME = sys.argv[1] if len(sys.argv) > 1 else None

def topic_match(f, t):
    f, t = f.split("/"), t.split("/")
    for i, p in enumerate(f):
        if p == "#": return True
        if i >= len(t) or (p != "+" and p != t[i]): return False
    return len(f) == len(t)

class Broker:
    def __init__(self): self.clients = []; self.retained = {}
    def attach(self, ws):
        c = {"ws": ws, "buf": b"", "subs": [], "will": None}
        self.clients.append(c)
        ws.on_message(lambda m: self.feed(c, m if isinstance(m, bytes) else m.encode("latin1")))
        ws.on_close(lambda *a: self.drop(c, False))
    def drop(self, c, clean):
        if c in self.clients:
            self.clients.remove(c)
            if not clean and c["will"]: self.publish(*c["will"])
    def feed(self, c, d):
        c["buf"] += d
        while True:
            b = c["buf"]
            if len(b) < 2: return
            mul, ln, i = 1, 0, 1
            while True:
                if i >= len(b): return
                x = b[i]; i += 1; ln += (x & 127) * mul; mul *= 128
                if not x & 128: break
            if len(b) < i + ln: return
            t, fl, body = b[0] >> 4, b[0] & 15, b[i:i+ln]; c["buf"] = b[i+ln:]
            self.packet(c, t, fl, body)
    def s(self, b, at):
        n = (b[at] << 8) | b[at+1]; return b[at+2:at+2+n], at+2+n
    def packet(self, c, t, fl, b):
        if t == 1:
            f = b[7]; at = 10; _, at = self.s(b, at)
            if f & 4:
                wt, at = self.s(b, at); wp, at = self.s(b, at); c["will"] = (wt.decode(), wp, bool(f & 0x20))
            self.send(c, bytes([0x20, 2, 0, 0]))
        elif t == 3:
            tp, at = self.s(b, 0)
            if (fl >> 1) & 3: at += 2
            self.publish(tp.decode(), b[at:], bool(fl & 1))
        elif t == 8:
            at = 2
            while at < len(b):
                f, at = self.s(b, at); at += 1; f = f.decode()
                c["subs"].append(f)
                for tp, p in list(self.retained.items()):
                    if topic_match(f, tp): self.deliver(c, tp, p, True)
        elif t == 10:
            f, _ = self.s(b, 2); f = f.decode(); c["subs"] = [x for x in c["subs"] if x != f]
        elif t == 12: self.send(c, bytes([0xD0, 0]))
        elif t == 14: c["will"] = None; self.drop(c, True)
    def publish(self, tp, p, retain):
        if retain:
            if p: self.retained[tp] = p
            else: self.retained.pop(tp, None)
        for c in list(self.clients):
            if any(topic_match(f, tp) for f in c["subs"]): self.deliver(c, tp, p, False)
    def deliver(self, c, tp, p, r):
        t = tp.encode(); body = bytes([len(t) >> 8, len(t) & 255]) + t + p
        n = len(body); ln = b""
        while True:
            d = n % 128; n //= 128; ln += bytes([d | 128 if n else d])
            if not n: break
        self.send(c, bytes([0x30 | (1 if r else 0)]) + ln + body)
    def send(self, c, data):
        try: c["ws"].send(data)
        except Exception: pass


def serve(folder):
    class H(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **k): super().__init__(*a, directory=folder, **k)
        def log_message(self, *a): pass
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv

passed = failed = 0
def check(ok, what):
    global passed, failed
    if ok: passed += 1
    else: failed += 1; print("FAIL:", what)

async def main():
    site = tempfile.mkdtemp()
    shutil.copy(os.path.join(HERE, "../adapter/web/neopool_link.html"), os.path.join(site, "index.html"))
    shutil.copy(os.path.join(HERE, "web_mock_emu.js"), os.path.join(site, "npl_emu.js"))
    open(os.path.join(site, "neopool.bin"), "wb").write(bytes(range(256)) * 64)
    srv = serve(site)
    url = "http://127.0.0.1:%d/index.html" % srv.server_port
    br = Broker()
    async with async_playwright() as p:
        b = await p.chromium.launch(executable_path=CHROME) if CHROME else await p.chromium.launch()
        pages, errs = [], []
        for name, vaid in (("ACE", "a0a0a0a0"), ("BOB", "b0b0b0b0")):
            ctx = await b.new_context(viewport={"width": 1280, "height": 1100})
            await ctx.route_web_socket("**/*", lambda ws: br.attach(ws))
            await ctx.add_init_script("if (!sessionStorage.getItem('init')) { sessionStorage.setItem('init', 1);"
                "localStorage.setItem('npl.vaid','%s'); localStorage.setItem('npl.name','%s'); localStorage.setItem('npl.playon','web');"
                "localStorage.setItem('npl.sram', btoa('Neo')); }" % (vaid, name))
            pg = await ctx.new_page()
            pg.on("pageerror", lambda e: errs.append(str(e)))
            await pg.goto(url)
            pages.append(pg)
        A, B = pages
        await A.wait_for_selector(".ball:has-text('BOB')"); await B.wait_for_selector(".ball:has-text('ACE')")
        check(await A.is_visible("#screenSec") and not await A.is_visible("#mdSetup"), "browser mode shows the game screen, not the Pico setup")
        check("browser" in await A.inner_text(".ball:has-text('BOB')"), "other players show where they play")
        await A.screenshot(path="/tmp/web_ui_start.png", full_page=True)
        for pg in pages: await pg.click("#bPower")
        await A.wait_for_function("window.__mock && window.__mock.frames > 30")
        await B.wait_for_function("window.__mock && window.__mock.frames > 30")
        check(await A.evaluate("window.__mock.sram") == ord("N"), "the save memory comes back from the browser")
        await A.click(".ball:has-text('BOB')")
        await B.wait_for_selector("text=ACE wants a game")
        await B.click("text=Play ACE")
        await A.wait_for_selector("text=Paired with BOB"); await B.wait_for_selector("text=Paired with ACE")
        await A.wait_for_function("window.__mock.rooms.some(r => r.startsWith('in:'))")
        await B.wait_for_function("window.__mock.rooms.some(r => r.startsWith('in:'))")
        check(True, "both emulators are told the room")
        await A.wait_for_function("window.__mock.got.length >= 2", timeout=10000)
        await B.wait_for_function("window.__mock.got.length >= 2", timeout=10000)
        ga = await A.evaluate("window.__mock.got"); gb = await B.evaluate("window.__mock.got")
        check(ga[0].startswith("b0b0b0b0:hello") and gb[0].startswith("a0a0a0a0:hello"), "the browser adapters carry messages both ways, from the right sender")
        check(not any(g.startswith("a0a0a0a0") for g in ga), "a browser doesn't get its own messages back")
        await A.wait_for_function("document.getElementById('vLed').className.includes('on')", timeout=5000)
        check("Linked" in await A.inner_text("#vText"), "the adapter light shows linked")
        await A.wait_for_selector("text=Pairing secure", timeout=8000); await B.wait_for_selector("text=Pairing secure", timeout=8000)
        check(True, "both pages show the pairing secure (each browser adapter confirmed its sealed room key)")
        await A.click("text=Verify with your opponent"); await B.click("text=Verify with your opponent")
        ca = await A.inner_text(".verify .code"); cb = await B.inner_text(".verify .code")
        check(ca == cb and len(ca.split()) == 3, "both pages show the same check code (%s)" % ca)
        await A.click("text=Yes, it matches")
        await A.wait_for_selector("text=checked with BOB")
        await A.wait_for_selector("text=Checked: your codes match")
        check(await A.locator("text=Yes, it matches").count() == 0, "confirming the code marks the pairing checked, says so, and the buttons go")
        await A.wait_for_timeout(1200)
        check(await A.locator("details.verify[open]").count() == 1, "the verify section stays open through later redraws")
        await A.keyboard.down("ArrowRight"); await A.keyboard.down("KeyZ"); await A.wait_for_timeout(100)
        check(await A.evaluate("window.__mock.pad") == 0x48, "keys reach the game (right + A)")
        await A.keyboard.up("ArrowRight"); await A.keyboard.up("KeyZ")
        await A.screenshot(path="/tmp/web_ui_paired.png", full_page=True)
        await A.wait_for_timeout(5200)
        check(await A.evaluate("localStorage.getItem('npl.sram') !== btoa('Neo')"), "the save memory is kept in the browser")
        await B.click("text=End the pairing")
        await A.wait_for_function("window.__mock.rooms[window.__mock.rooms.length - 1] === 'out'")
        check(True, "ending the pairing takes the emulators out of the room")
        await A.click("label:has(#pMd)")
        check(await A.is_visible("#mdSetup") and not await A.is_visible("#screenSec"), "Mega Drive mode brings the Pico setup back")
        await A.screenshot(path="/tmp/web_ui_md.png", full_page=True)
        check(not errs, "no script errors: %s" % errs)
        await b.close()
    srv.shutdown()
    print("web_ui_test: %d passed, %d failed" % (passed, failed))
    sys.exit(1 if failed else 0)

asyncio.run(main())
