// web_ota_test.mjs - firmware updates over Wi-Fi: the page's side (NPL.Updater, NPL.Ota, NPL.fwImage and the
// two-slot adapter file in adapter/web/neopool_link.html) against the adapter's own C (adapter/npl_ota.c, run as
// tests/ota_check serve), through a small in-test MQTT broker. Pieces get lost on the way, adapters restart into
// the new build or roll back, keys don't match...
//   node tests/web_ota_test.mjs     (needs gcc: builds tests/ota_check)
import fs from "node:fs";
import path from "node:path";
import vm from "node:vm";
import { execFileSync, spawn } from "node:child_process";
import { fileURLToPath } from "node:url";
import { makeBroker } from "./fake_broker.mjs";

const here = path.dirname(fileURLToPath(import.meta.url));
const html = fs.readFileSync(path.join(here, "../adapter/web/neopool_link.html"), "utf8");
const core = html.match(/<script id="core">([\s\S]*?)<\/script>/)[1];
const ctx = { module: { exports: null }, TextEncoder, TextDecoder, crypto: globalThis.crypto, Date, Math, JSON,
              setTimeout, clearTimeout, setInterval, clearInterval, console, Uint8Array, Uint32Array, DataView, Map, Array, Error, Promise,
              btoa, atob, String };
vm.runInNewContext(core, ctx);
const NPL = ctx.module.exports;
const { broker, makeWS } = makeBroker(NPL.topicMatch);
const WS = makeWS({ value: false });

let pass = 0, fail = 0;
function check(ok, what) { if (ok) pass++; else { fail++; console.log("FAIL: " + what); } }
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const hx = NPL.toHex;

const checker = path.join(here, "ota_check");
execFileSync("gcc", ["-O2", "-Wall", "-I" + path.join(here, "../adapter"), "-o", checker, path.join(here, "ota_check.c"),
                     path.join(here, "../adapter/npl_ota.c"), path.join(here, "../adapter/npl_sec.c")]);
check(execFileSync(checker, ["selftest"]).toString().trim() === "ota_check selftest: ok", "the adapter's side passes its own tests");

// ---- an adapter: the C receiver on the broker, as the firmware runs it ----
const TYPE = 0x1021, AID = "abcd1234", KEY = NPL.fromHex("00112233445566778899aabbccddeeff");
class Adapter {
  constructor(build, mode = "-", last = 0, key = KEY) {
    this.key = key; this.build = build; this.mode = mode; this.drop = null; this.inbox = [];
    this.lines = []; this.waiters = []; this.restarts = 0;
    this.boot(build, last);
  }
  boot(build, last) {
    this.p = spawn(checker, ["serve", hx(this.key), AID, "0x" + TYPE.toString(16), build, this.mode, String(last)]);
    let buf = "";
    this.p.stdout.on("data", (d) => {
      buf += d; let i;
      while ((i = buf.indexOf("\n")) >= 0) { const l = buf.slice(0, i); buf = buf.slice(i + 1); this.line(l); }
    });
    this.ws = new WS("wss://test/mqtt", "mqtt");
    const m = this.m = new NPL.Mqtt(WS);
    m.onconnect = () => {
      m.subscribe("neopoolmd/v1/adapter/" + AID + "/fw");
      m.publish("neopoolmd/v1/adapter/" + AID + "/status", "1", true);
      this.cmd("in 4801", true);                 // the firmware publishes its status on connecting (retained)
    };
    m.onmessage = (topic, p) => {
      if (this.drop && this.drop(p)) return;     // lost on the way
      this.cmd("in " + hx(p));
    };
    m.connect("wss://test/mqtt", { clientId: "npl-" + AID, keepalive: 30, will: { topic: "neopoolmd/v1/adapter/" + AID + "/status", payload: "0", retain: true } });
  }
  line(l) {
    if (l.startsWith("out ")) {
      const [, r, h] = l.split(" ");
      const p = NPL.fromHex(h);
      if (p[10] === 2 && this.loseRestart) broker.retained.set("neopoolmd/v1/adapter/" + AID + "/fwst", p);   // kept, but nobody hears it
      else this.m.publish("neopoolmd/v1/adapter/" + AID + "/fwst", p, r === "1" || this.forceRetain);
      if (p[10] === 2 && !this.restarting) { this.restarting = true; setTimeout(() => this.onRestart && this.onRestart(), 20); }
    } else if (l.startsWith("flash ")) this.flashAns = l;
    else if (l === "ok") { const w = this.waiters.shift(); if (w) w(); }
  }
  cmd(c, retainNext) {
    this.forceRetain = !!retainNext;
    return new Promise((res) => { this.waiters.push(() => { this.forceRetain = false; res(); }); this.p.stdin.write(c + "\n"); });
  }
  async flash(n) { await this.cmd("flash " + n); return this.flashAns.split(" "); }
  off() { this.m.close(false); this.p.stdin.end(); }               // power cut: the will says "0"
  restart(build, last) { this.off(); this.restarting = false; this.restarts++; setTimeout(() => this.boot(build, last), 50); }
}

// ---- the firmware file: the two-slot layout as adapter/pico/make_ab_uf2.py makes it ----
function fakeImage(n, build) {
  const img = new Uint8Array(n);
  for (let i = 0; i < n; i++) img[i] = (i * 31 + (i >> 8)) & 255;
  img.set([0xd3, 0xde, 0xff, 0xff, 0x42, 0x01, TYPE & 255, TYPE >> 8], 0x138);
  const t = new TextEncoder().encode("NPL-BUILD:" + build + "\0");
  img.set(t, 0x4000);
  return img;
}
function abFile(img) {
  const ABS = NPL.ABSOLUTE, blocks = [];
  blocks.push({ flags: 0x2000, addr: 0x10000000, size: 256, fam: ABS, data: new Uint8Array(256).fill(0x11) });   // the partition table
  blocks.push({ flags: 0x2000, addr: 0x10001000, size: 256, fam: ABS, data: new Uint8Array(256).fill(0xFF) });
  const padded = new Uint8Array(Math.ceil(img.length / 256) * 256).fill(0xFF); padded.set(img);
  for (let o = 0; o < padded.length; o += 256) blocks.push({ flags: 0x2000, addr: 0x10000000 + NPL.SLOT_A + o, size: 256, fam: ABS, data: padded.slice(o, o + 256) });
  blocks.forEach((b, i) => { b.no = i; b.num = blocks.length; });
  return NPL.uf2Pack(blocks);
}

// ---- 1. the adapter file for USB, with the layout ----
const IMG = fakeImage(30000, "new5678"), FILE = abFile(IMG);
{
  const page = NPL.configBlock({ ssid: "HOME", pass: "password1", broker: "b", port: 1883, id: AID, name: "ANN", country: "GB", wsec: 0, key: KEY });
  const out = NPL.uf2Blocks(NPL.buildUf2(FILE, page, "pico2w"));
  check(out.every((b) => b.fam === NPL.ABSOLUTE), "a Pico 2 W file with the layout: every block absolute (written where it says)");
  check(out.every((b, i) => b.no === i && b.num === out.length) && out.length === NPL.uf2Blocks(FILE).length + 1, "one transfer: the file's blocks and the settings, numbered together");
  const sb = out.find((b) => b.addr === NPL.CONFIG_ADDR);
  check(sb && hx(sb.data.subarray(0, 220)) === hx(page.subarray(0, 220)), "the settings block at the end of flash");
  check(out[0].addr === 0x10000000 && out.some((b) => b.addr === 0x10000000 + NPL.SLOT_A), "the partition table first, the firmware in slot A");
  const again = NPL.uf2Blocks(NPL.buildUf2(NPL.buildUf2(FILE, page, "pico2w"), page, "pico2w"));
  check(again.length === out.length && again.filter((b) => b.addr === NPL.CONFIG_ADDR).length === 1, "making it again replaces the settings");
  let threw = ""; try { NPL.buildUf2(FILE, page, "picow"); } catch (e) { threw = e.message; }
  check(/for the Pico 2 W, not the Pico W/.test(threw), "the layout file is refused for an original Pico W");
  const big = new Uint8Array((4 * 1024 * 1024 - NPL.SLOT_A) + 256);       // through the settings sector and past it
  threw = ""; try { NPL.buildUf2(abFile(big), page, "pico2w"); } catch (e) { threw = e.message; }
  check(/too big/.test(threw), "a file that would run into the settings is refused");
}
{
  const f = NPL.fwImage(FILE);
  check(f.build === "new5678" && f.image.length === Math.ceil(IMG.length / 256) * 256 && hx(f.image.subarray(0, IMG.length)) === hx(IMG),
        "the image sent over Wi-Fi is slot A's part of the file, and its build name is read from it");
  const legacy = [];
  for (let o = 0; o < 30000; o += 256) legacy.push({ flags: 0x2000, addr: 0x10000000 + o, size: 256, no: o / 256, num: 118, fam: NPL.RP2350_ARM_S, data: IMG.slice(o, o + 256) });
  check(NPL.fwImage(NPL.uf2Pack(legacy)).build === "new5678", "an older file (no layout) gives the same image");
  let threw = ""; try { NPL.fwImage(NPL.uf2Pack([{ flags: 0x2000, addr: 0x10000000, size: 256, no: 0, num: 1, fam: NPL.RP2040, data: new Uint8Array(256) }])); } catch (e) { threw = e.message; }
  check(/Pico 2 W/.test(threw), "Pico W firmware can't be sent over Wi-Fi");
}

// ---- 2. updates ----
function update(opts = {}) {
  const f = NPL.fwImage(FILE);
  return new Promise((resolve) => {
    const u = new NPL.Updater({ WebSocket: WS, url: "wss://test/mqtt", aid: AID, akey: opts.key || KEY, image: f.image, build: f.build,
                                force: opts.force, now: opts.now, onchange: () => { if (u.phase === "done" || u.phase === "failed") resolve(u); if (opts.onchange) opts.onchange(u); } });
    u.start();
    if (opts.started) opts.started(u);
  });
}
async function freshBroker() { broker.retained.clear(); await wait(20); }

// a whole update, with pieces lost on the way: the adapter restarts into the new build, which approves itself
{
  await freshBroker();
  const a = new Adapter("old1234");
  let dropped = 0;
  a.drop = (p) => p[0] === 67 && Math.random() < 0.15 && ++dropped;   // 'C' pieces lost
  let flashSeen = null, sawSending = false;
  a.onRestart = async () => {
    flashSeen = await a.flash(NPL.fwImage(FILE).image.length);
    a.restart("new5678", 10);                     // the new copy comes up and approves itself
  };
  await wait(30);
  const u = await update({ onchange: (u) => { if (u.phase === "sending") sawSending = true; } });
  check(u.phase === "done" && u.from === "old1234" && sawSending, "update: done, from the old build to the new");
  check(dropped > 0, "some pieces were lost on the way (" + dropped + ") and sent again");
  check(flashSeen && flashSeen[1] === hx(NPL.sha256(NPL.fwImage(FILE).image)) && flashSeen[2] === "1",
        "the other slot holds exactly the image, marked to start on trial");
  check(u.progress() === 1, "progress reaches 100%");
  a.off();
}

// the adapter's "restarting" never reaches the page: it still finds out how it went
for (const [last, build, phase, why, what] of [[10, "new5678", "done", "", "updated"], [11, "old1234", "failed", "rolledback", "rolled back"]]) {
  await freshBroker();
  const a = new Adapter("old1234");
  a.loseRestart = true;
  a.onRestart = () => a.restart(build, last);
  await wait(30);
  const u = await update();
  check(u.phase === phase && u.why === why, "the restart's status lost on the way: still reported as " + what);
  a.off();
}

// the same build: says so, unless sent anyway
{
  await freshBroker();
  const a = new Adapter("new5678");
  await wait(30);
  let u = await update();
  check(u.phase === "failed" && u.why === "same", "the adapter already runs this build: nothing sent");
  a.onRestart = () => a.restart("new5678", 10);
  u = await update({ force: true });
  check(u.phase === "done", "sent anyway when asked (to try the update itself)");
  a.off();
}

// the new copy didn't approve itself: the old one comes back and says so
{
  await freshBroker();
  const a = new Adapter("old1234");
  a.onRestart = () => a.restart("old1234", 11);
  await wait(30);
  const u = await update();
  check(u.phase === "failed" && u.why === "rolledback", "a rolled-back update is reported");
  a.off();
}

// refusals
for (const [mode, why, what] of [["busy", "busy", "paired or linked"], ["nolayout", "nolayout", "no A/B slots yet (one more USB update)"],
                                 ["picow", "board", "an original Pico W"]]) {
  await freshBroker();
  const a = new Adapter("old1234", mode);
  await wait(30);
  const u = await update();
  check(u.phase === "failed" && u.why === why, "refused: " + what);
  a.off();
}
{
  await freshBroker();
  const a = new Adapter("old1234");
  await wait(30);
  const other = NPL.fromHex("ff112233445566778899aabbccddeeff");
  const u = await update({ key: other });
  check(u.phase === "failed" && u.why === "badkey", "a page with another adapter code can't update it (and says why)");
  const [, sum] = await a.flash(4096);
  check(sum !== hx(NPL.sha256(IMG.subarray(0, 4096))), "and nothing was written");
  a.off();
}

// cancelled half way: the adapter gives up the session
{
  await freshBroker();
  const a = new Adapter("old1234");
  a.drop = (p) => p[0] === 67 && ((p[10] << 24) | (p[11] << 16) | (p[12] << 8) | p[13]) >= 8192;   // stall after 8 KB
  await wait(30);
  let fwst = null;
  const u = await update({ onchange: (u) => { if (u.phase === "sending" && u.acked >= 8192 && !u.cancelling) { u.cancelling = true; setTimeout(() => u.cancel(), 30); } } });
  await wait(100);
  fwst = NPL.Ota.open(KEY, AID, broker.retained.get("neopoolmd/v1/adapter/" + AID + "/fwst"));
  check(u.phase === "failed" && u.why === "cancelled", "cancelled by the page");
  check(fwst && fwst.state === NPL.Ota.READY && NPL.Ota.CODES[fwst.code] === "cancelled", "the adapter has stopped too");
  a.off();
}

// an adapter that's offline, and one whose firmware is too old to answer
{
  await freshBroker();
  broker.publish("neopoolmd/v1/adapter/" + AID + "/status", new TextEncoder().encode("0"), true);
  let u = await update();
  check(u.phase === "failed" && u.why === "offline", "the adapter is offline: says so");
  await freshBroker();
  broker.publish("neopoolmd/v1/adapter/" + AID + "/status", new TextEncoder().encode("1"), true);   // online, but never answers on fwst
  const t0 = Date.now();
  u = await update({ now: () => t0 + (Date.now() - t0) * 40 });
  check(u.phase === "failed" && u.why === "old", "an adapter whose firmware predates Wi-Fi updates: one more USB update");
}

console.log("web_ota_test: " + pass + " passed, " + fail + " failed");
process.exit(fail ? 1 : 0);
