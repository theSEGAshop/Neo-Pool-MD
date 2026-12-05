"""web_ota_ui_test.py - "Update over Wi-Fi" on the browser page (adapter/web/neopool_link.html) in headless
Chrome, against the adapter's own C (adapter/npl_ota.c, run as tests/ota_check serve) through a test message
server: the page loads the firmware file next to it, sends it, the adapter checks it and "restarts" into the new
build, and the page says it's updated. Then the same with an adapter that rolls back, and one that is paired.

    python3 tests/web_ota_ui_test.py <npl_adapter.uf2 with the layout> [chrome-path]
        (needs: pip install playwright; a Chrome or Chromium; gcc, for tests/ota_check)
The file is the firmware build's npl_adapter_ab.uf2 (adapter/pico/make_ab_uf2.py). Screenshots: /tmp/web_ota_*.png
"""
import asyncio, os, re, shutil, subprocess, sys, tempfile
from playwright.async_api import async_playwright
from playwright._impl import _network

# Some Playwright versions fail (KeyError 'code') when a page closes a routed WebSocket without a close code, as the
# page does after each update: read the code and reason if they are there.
def _close_page(self, event):
    if self._on_page_close: self._on_page_close(event.get("code"), event.get("reason"))
    else: self._channel.send_may_fail("closeServer", None, event)
_network.WebSocketRoute._channel_close_page = _close_page

HERE = os.path.dirname(os.path.abspath(__file__))
FW = sys.argv[1]
CHROME = sys.argv[2] if len(sys.argv) > 2 else None
src = open(os.path.join(HERE, "web_ui_test.py")).read()
exec(src[:src.index("async def main():")])           # its Broker, serve() and check()
CHROME = sys.argv[2] if len(sys.argv) > 2 else None   # (that file reads its own arguments)

AID, KEY = "c0ffee00", "00112233445566778899aabbccddeeff"
CHECK = os.path.join(HERE, "ota_check")
subprocess.check_call(["gcc", "-O2", "-I" + os.path.join(HERE, "../adapter"), "-o", CHECK, os.path.join(HERE, "ota_check.c"),
                       os.path.join(HERE, "../adapter/npl_ota.c"), os.path.join(HERE, "../adapter/npl_sec.c")])
data = open(FW, "rb").read()
m = re.search(rb"NPL-BUILD:([^\x00]{1,23})\x00", data)
NEW = m.group(1).decode()
pos = data.find(bytes.fromhex("d3deffff4201"))
TYPE = data[pos + 6] | data[pos + 7] << 8                   # the firmware's own image type

class Adapter:
    """an adapter on the test server: the C receiver, published the way the firmware does"""
    def __init__(self, br, build, mode="-", on_restart=None):
        self.br, self.mode, self.on_restart = br, mode, on_restart
        self.c = {"ws": self, "buf": b"", "subs": ["neopoolmd/v1/adapter/%s/fw" % AID], "will": None}
        br.clients.append(self.c)
        self.boot(build, 0)
    def boot(self, build, last):
        self.p = subprocess.Popen([CHECK, "serve", KEY, AID, hex(TYPE), build, self.mode, str(last)], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True)
        self.restarting = False
        self.br.publish("neopoolmd/v1/adapter/%s/status" % AID, b"1", True)
        self.cmd("in 4801", True)
    def cmd(self, line, retain=False):
        self.p.stdin.write(line + "\n"); self.p.stdin.flush()
        out = []
        while True:
            l = self.p.stdout.readline().strip()
            if l == "ok": break
            out.append(l)
        for l in out:
            if l.startswith("out "):
                _, r, h = l.split(" ")
                b = bytes.fromhex(h)
                self.br.publish("neopoolmd/v1/adapter/%s/fwst" % AID, b, r == "1" or retain)
                if b[10] == 2 and not self.restarting:
                    self.restarting = True
                    if self.on_restart: asyncio.get_event_loop().call_later(0.3, self.on_restart)
        return out
    def send(self, pkt):                              # the broker delivering to us: an MQTT PUBLISH
        if pkt[0] >> 4 != 3: return
        i, mul, n = 1, 1, 0
        while True:
            d = pkt[i]; i += 1; n += (d & 127) * mul; mul *= 128
            if not d & 128: break
        tl = pkt[i] << 8 | pkt[i + 1]
        self.cmd("in " + pkt[i + 2 + tl:].hex())
    def restart(self, build, last):
        self.p.stdin.close(); self.p.wait()
        self.br.publish("neopoolmd/v1/adapter/%s/status" % AID, b"0", True)
        self.boot(build, last)
    def stop(self):
        self.p.stdin.close(); self.p.wait()
        if self.c in self.br.clients: self.br.clients.remove(self.c)

async def page_for(b, url, br):
    ctx = await b.new_context(viewport={"width": 1280, "height": 1300})
    await ctx.route_web_socket("**/*", lambda ws: br.attach(ws))
    await ctx.add_init_script("localStorage.setItem('npl.aid','%s'); localStorage.setItem('npl.akey.%s','%s');"
                              "localStorage.setItem('npl.name','ANN'); localStorage.setItem('npl.playon','md');" % (AID, AID, KEY))
    pg = await ctx.new_page()
    errs = []
    pg.on("pageerror", lambda e: errs.append(str(e)))
    await pg.goto(url)
    await pg.click("#otaBox summary")
    return pg, errs

async def main():
    site = tempfile.mkdtemp()
    shutil.copy(os.path.join(HERE, "../adapter/web/neopool_link.html"), os.path.join(site, "index.html"))
    shutil.copy(os.path.join(HERE, "../adapter/web/npl_items.js"), site)
    shutil.copy(FW, os.path.join(site, "npl_adapter.uf2"))
    srv = serve(site)
    url = "http://127.0.0.1:%d/index.html" % srv.server_port
    async with async_playwright() as p:
        b = await p.chromium.launch(executable_path=CHROME) if CHROME else await p.chromium.launch()

        # 1. an update that works
        br = Broker()
        ad = Adapter(br, "old0001")
        def restarted():
            out = ad.cmd("flash %d" % 0)                                   # (the slot is checked by tests/web_ota_test.mjs)
            ad.restart(NEW, 10)
        ad.on_restart = restarted
        pg, errs = await page_for(b, url, br)
        check(await pg.is_visible("#bOta"), "the Wi-Fi update button is there for a Pico 2 W")
        await pg.click("#bOta")
        await pg.wait_for_selector("#otaNote:has-text('Sending build')", timeout=15000)
        await pg.screenshot(path="/tmp/web_ota_sending.png", full_page=True)
        await pg.wait_for_selector("#otaNote:has-text('Updated')", timeout=60000)
        note = await pg.inner_text("#otaNote")
        check(("now runs build " + NEW) in note and "was old0001" in note, "the page says the adapter was updated, from which build to which: " + note)
        await pg.screenshot(path="/tmp/web_ota_done.png", full_page=True)
        await pg.click("#bOta")
        await pg.wait_for_selector("#otaNote:has-text('already runs build')", timeout=15000)
        check(await pg.inner_text("#bOta") == "Send it anyway", "updating again to the same build offers to send it anyway")
        check(not errs, "no errors on the page: %s" % errs)
        ad.stop(); await pg.context.close()

        # 2. the new copy doesn't approve itself: rolled back
        br = Broker()
        ad = Adapter(br, "old0001")
        ad.on_restart = lambda: ad.restart("old0001", 11)
        pg, errs = await page_for(b, url, br)
        await pg.click("#bOta")
        await pg.wait_for_selector("#otaNote.err", timeout=60000)
        check("went back to its old firmware" in await pg.inner_text("#otaNote"), "a rolled-back update is explained")
        ad.stop(); await pg.context.close()

        # 3. a Pico W: no Wi-Fi updates offered
        br = Broker()
        pg, errs = await page_for(b, url, br)
        await pg.select_option("#fBoard", "picow")
        check(not await pg.is_visible("#otaBox"), "no Wi-Fi update for an original Pico W")
        await pg.context.close()

        # 4. an adapter that is linked
        br = Broker()
        ad = Adapter(br, "old0001", "busy")
        pg, errs = await page_for(b, url, br)
        await pg.click("#bOta")
        await pg.wait_for_selector("#otaNote.err", timeout=30000)
        check("paired or its Mega Drive is on LINK PLAY" in await pg.inner_text("#otaNote"), "a paired or linked adapter: says what to do")
        await pg.screenshot(path="/tmp/web_ota_busy.png", full_page=True)
        ad.stop(); await pg.context.close()
        await b.close()
    srv.shutdown()
    print("web_ota_ui_test: %d passed, %d failed" % (passed, failed))
    sys.exit(1 if failed else 0)

asyncio.run(main())
