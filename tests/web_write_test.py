"""web_write_test.py - "Write it to the Pico" in headless Chrome, with a pretend Pico (Web Serial) and a pretend
USB drive (the directory picker) in place of the real ones. Checks: the first click restarts the Pico (the
1200-baud open); a Pico that ignores that is restarted by typing BOOTSEL; the second click writes the adapter
file to the drive; cancelling the port goes straight to the drive; a busy port says so.
    python3 tests/web_write_test.py [chrome-path]       (needs: pip install playwright; a Chrome or Chromium)
"""
import asyncio, functools, http.server, os, sys, threading
from playwright.async_api import async_playwright

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(HERE, "..", "adapter", "web")
CHROME = sys.argv[1] if len(sys.argv) > 1 else None

# the pretend Pico and drive, put in the page before it loads. window.__pico.mode:
#   "baud"   restarts when opened at 1200 baud      "typed"  only restarts on BOOTSEL typed at 115200
#   "busy"   another program has the port           "cancel" the user cancels the port picker
FAKES = r"""
(() => {
  const log = window.__log = [];
  const pico = window.__pico = { mode: "baud", written: null };
  class Port extends EventTarget {
    getInfo() { return { usbVendorId: 0x2E8A, usbProductId: 0x0009 }; }
    open(o) {
      log.push("open " + o.baudRate);
      if (pico.mode === "busy") return Promise.reject(new DOMException("Failed to open serial port.", "NetworkError"));
      const me = this;
      if (o.baudRate === 1200 && pico.mode === "baud") setTimeout(() => me.dispatchEvent(new Event("disconnect")), 300);
      this.writable = { getWriter() { return {
        write(b) { const t = new TextDecoder().decode(b); log.push("typed " + JSON.stringify(t));
                   if (pico.mode === "typed" && t.includes("BOOTSEL")) setTimeout(() => me.dispatchEvent(new Event("disconnect")), 300);
                   return Promise.resolve(); },
        releaseLock() {} }; } };
      return Promise.resolve();
    }
    close() { log.push("close"); return Promise.resolve(); }
  }
  const serial = new EventTarget();
  serial.getPorts = () => Promise.resolve([]);
  serial.requestPort = (o) => { log.push("requestPort " + JSON.stringify(o)); log.push("note: " + document.getElementById("setupNote").textContent); return pico.mode === "cancel" ?
    Promise.reject(new DOMException("No port selected by the user.", "NotFoundError")) : Promise.resolve(new Port()); };
  Object.defineProperty(navigator, "serial", { value: serial });
  window.showDirectoryPicker = () => { log.push("drive picker"); return Promise.resolve({
    getFileHandle(name) { log.push("file " + name); return Promise.resolve({ createWritable() { const parts = []; return Promise.resolve({
      write(b) { parts.push(new Uint8Array(b)); return Promise.resolve(); },
      close() { pico.written = parts.reduce((n, p) => n + p.length, 0); pico.head = Array.from(parts[0].slice(0, 4)); return Promise.resolve(); } }); } }); } }); };
})();
"""

passed = failed = 0
def check(ok, what):
    global passed, failed
    if ok: passed += 1
    else: failed += 1; print("FAIL:", what)

class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass

async def main():
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=WEB))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    url = "http://127.0.0.1:%d/neopool_link.html" % srv.server_address[1]
    async with async_playwright() as pw:
        br = await pw.chromium.launch(executable_path=CHROME) if CHROME else await pw.chromium.launch()
        ctx = await br.new_context(accept_downloads=True)
        await ctx.add_init_script(FAKES)
        await ctx.route("**/*", lambda r: r.abort() if r.request.url.startswith("ws") else r.continue_())
        pg = await ctx.new_page()
        errs = []; pg.on("pageerror", lambda e: errs.append(str(e)))
        await pg.goto(url)

        async def make():
            await pg.fill("#fName", "ACE"); await pg.fill("#fSsid", "HomeNet"); await pg.fill("#fPass", "password123")
            async with pg.expect_download():
                await pg.click("#bMake")
            await pg.wait_for_selector("#bWrite:not([hidden])")
        async def note(): return await pg.inner_text("#setupNote")
        async def log(): return await pg.evaluate("window.__log.slice()")

        # 1. a Pico with the adapter firmware: the 1200-baud restart, then the drive
        await make()
        check(await pg.inner_text("#bWrite") == "Write it to the Pico", "the button starts as Write it to the Pico")
        await pg.click("#bWrite")
        await pg.wait_for_function("document.getElementById('bWrite').textContent.includes('RP2350')")
        l = await log()
        check(any(x.startswith("requestPort") and "11914" in x for x in l), "it asks for a Raspberry Pi port (USB vendor 0x2E8A)")
        check("open 1200" in l and not any(x.startswith("typed") for x in l), "it restarts the Pico with the 1200-baud open, nothing typed")
        check(any(x.startswith("note: ") and "File Explorer window: minimise it" in x for x in l), "before the restart, it warns that Windows may open the drive and to minimise it")
        check("restarted as the RP2350 drive" in await note(), "it says the Pico restarted and to choose the drive")
        await pg.click("#bWrite")
        await pg.wait_for_function("window.__pico.written !== null")
        w = await pg.evaluate("window.__pico")
        check(w["written"] > 0 and w["written"] % 512 == 0 and w["head"] == [0x55, 0x46, 0x32, 0x0A], "the second click writes the adapter file (a UF2) to the drive")
        check("file npl_adapter.uf2" in await log(), "as npl_adapter.uf2")
        check(await pg.inner_text("#bWrite") == "Write it to the Pico" and "Written" in await note(), "then it's ready for next time")

        # 2. a Pico that ignores the 1200-baud open: BOOTSEL is typed
        await pg.evaluate("window.__log.length = 0; window.__pico.mode = 'typed'; window.__pico.written = null")
        await pg.click("#bWrite")
        await pg.wait_for_function("document.getElementById('bWrite').textContent.includes('RP2350')", timeout=10000)
        l = await log()
        check("open 1200" in l and "open 115200" in l and any("BOOTSEL" in x for x in l), "if the 1200-baud open doesn't take, BOOTSEL is typed at 115200")
        check("restarted" in await note(), "and it says the Pico restarted")
        check(l.count("open 1200") == 1, "the 1200-baud open happens once, never again by itself")
        await pg.click("#bWrite"); await pg.wait_for_function("window.__pico.written !== null")

        # 3. cancelling the port picker (a new Pico, or one already a drive): straight to the drive
        await pg.evaluate("window.__log.length = 0; window.__pico.mode = 'cancel'; window.__pico.written = null")
        await pg.click("#bWrite")
        await pg.wait_for_function("document.getElementById('bWrite').textContent.includes('RP2350')")
        check("No port chosen" in await note() and "open 1200" not in await log(), "cancelling the port goes straight to choosing the drive")
        await pg.click("#bWrite"); await pg.wait_for_function("window.__pico.written !== null")
        check(True, "and writes")

        # 4. another program has the port: says so
        await pg.evaluate("window.__log.length = 0; window.__pico.mode = 'busy'")
        await pg.click("#bWrite")
        await pg.wait_for_function("document.getElementById('setupNote').textContent.includes('Close any other program')", timeout=10000)
        check(True, "a busy port says to close the other program (or use BOOTSEL)")

        # 5. a new file always starts from the restart again
        await pg.evaluate("window.__pico.mode = 'baud'")
        async with pg.expect_download():
            await pg.click("#bMake")
        check(await pg.inner_text("#bWrite") == "Write it to the Pico", "making a new file starts the write from the restart again")

        check(not errs, "no page errors: " + "; ".join(errs))
        await br.close()
    srv.shutdown()
    print("web_write_test: %d passed, %d failed" % (passed, failed))
    sys.exit(1 if failed else 0)

asyncio.run(main())
