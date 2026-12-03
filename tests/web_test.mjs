// web_test.mjs - tests the browser page's logic (adapter/web/neopool_link.html, <script id="core">):
// the MQTT client, the lobby and the browser's own link adapter against a small in-test MQTT broker, the
// settings block against adapter/pico/config.h (through tests/config_check), and the UF2 builder.
// (The page itself, in Chrome with a stand-in emulator: tests/web_ui_test.py.)
//   node tests/web_test.mjs        (run from the repo root or tests/; builds config_check if gcc is there)
import fs from "node:fs";
import path from "node:path";
import vm from "node:vm";
import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const html = fs.readFileSync(path.join(here, "../adapter/web/neopool_link.html"), "utf8");
const core = html.match(/<script id="core">([\s\S]*?)<\/script>/)[1];
const ctx = { module: { exports: null }, TextEncoder, TextDecoder, crypto: globalThis.crypto, Date, Math, JSON,
              setTimeout, clearTimeout, setInterval, clearInterval, console, Uint8Array, Uint32Array, DataView, Map, Array, Error, Promise,
              btoa, atob, String };
vm.runInNewContext(core, ctx);
const NPL = ctx.module.exports;

let pass = 0, fail = 0;
function check(ok, what) { if (ok) pass++; else { fail++; console.log("FAIL: " + what); } }
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, what, ms = 1500) {
  const end = Date.now() + ms;
  while (Date.now() < end) { if (fn()) return true; await wait(5); }
  check(false, what + " (timed out)"); return false;
}

// ---- a small MQTT 3.1.1 broker: QoS 0, retain, last will, + and # ----
const dec = new TextDecoder();
class Broker {
  constructor() { this.clients = new Set(); this.retained = new Map(); this.log = []; }
  attach(ws) { const c = { ws, buf: new Uint8Array(0), subs: [], will: null, id: "" }; this.clients.add(c); return c; }
  detach(c, clean) {
    if (!this.clients.delete(c)) return;
    if (!clean && c.will) this.publish(c.will.topic, c.will.payload, c.will.retain);
  }
  feed(c, data) {
    const b = new Uint8Array(c.buf.length + data.length); b.set(c.buf); b.set(data, c.buf.length); c.buf = b;
    for (;;) {
      const x = c.buf; if (x.length < 2) return;
      let mul = 1, len = 0, i = 1, d;
      do { if (i >= x.length) return; d = x[i++]; len += (d & 127) * mul; mul *= 128; } while (d & 128);
      if (x.length < i + len) return;
      const type = x[0] >> 4, flags = x[0] & 15, body = x.slice(i, i + len);
      c.buf = x.slice(i + len);
      this.packet(c, type, flags, body);
    }
  }
  packet(c, type, flags, b) {
    const s = (at) => { const n = (b[at] << 8) | b[at + 1]; return [b.slice(at + 2, at + 2 + n), at + 2 + n]; };
    if (type === 1) {
      let at = 2 + 4 + 1; const f = b[at]; at += 3;
      let id; [id, at] = s(at); c.id = dec.decode(id);
      if (f & 4) { let t, p; [t, at] = s(at); [p, at] = s(at); c.will = { topic: dec.decode(t), payload: p, retain: !!(f & 0x20) }; }
      this.send(c, [0x20, 2, 0, 0]);
    } else if (type === 3) {
      let [t, at] = s(0); if ((flags >> 1) & 3) at += 2;
      this.publish(dec.decode(t), b.slice(at), !!(flags & 1));
    } else if (type === 8) {
      let at = 2;
      while (at < b.length) {
        let f; [f, at] = s(at); at++;
        const filter = dec.decode(f);
        if (!c.subs.includes(filter)) c.subs.push(filter);
        this.retained.forEach((p, topic) => { if (NPL.topicMatch(filter, topic)) this.deliver(c, topic, p, true); });
      }
      this.send(c, [0x90, 3, b[0], b[1], 0]);
    } else if (type === 10) {
      const [f] = s(2); const filter = dec.decode(f);
      c.subs = c.subs.filter((x) => x !== filter);
      this.send(c, [0xB0, 2, b[0], b[1]]);
    } else if (type === 12) this.send(c, [0xD0, 0]);
    else if (type === 14) { c.will = null; this.detach(c, true); c.ws.serverClose(); }
  }
  publish(topic, p, retain) {
    this.log.push({ topic, text: dec.decode(p), n: p.length, retain });
    if (retain) { if (p.length) this.retained.set(topic, p); else this.retained.delete(topic); }
    this.clients.forEach((c) => { if (c.subs.some((f) => NPL.topicMatch(f, topic))) this.deliver(c, topic, p, false); });
  }
  deliver(c, topic, p, retained) {
    const t = new TextEncoder().encode(topic), body = [t.length >> 8, t.length & 255, ...t, ...p];
    const len = []; let n = body.length; do { let d = n % 128; n = Math.floor(n / 128); len.push(n ? d | 128 : d); } while (n);
    this.send(c, [0x30 | (retained ? 1 : 0), ...len, ...body]);
  }
  send(c, bytes) {
    const u = new Uint8Array(bytes);
    // split some packets in two, as a real WebSocket stream may
    if (u.length > 6 && Math.random() < 0.3) { c.ws.toClient(u.slice(0, 3)); c.ws.toClient(u.slice(3)); }
    else c.ws.toClient(u);
  }
}
const broker = new Broker();
function makeWS(down) {
  return class FakeWS {
    constructor(url, proto) {
      this.url = url; this.proto = proto; this.readyState = 0;
      if (down.value) { setTimeout(() => { this.readyState = 3; this.onclose && this.onclose(); }, 1); return; }
      this.c = broker.attach(this);
      setTimeout(() => { this.readyState = 1; this.onopen && this.onopen(); }, 1);
    }
    send(d) { if (this.readyState !== 1) throw new Error("not open"); const u = new Uint8Array(d); setTimeout(() => broker.feed(this.c, u), 0); }
    toClient(u) { setTimeout(() => { if (this.readyState === 1) this.onmessage({ data: u.buffer.slice(u.byteOffset, u.byteOffset + u.length) }); }, 0); }
    serverClose() { if (this.readyState === 3) return; this.readyState = 3; setTimeout(() => this.onclose && this.onclose(), 0); }
    close() { if (this.readyState === 3) return; broker.detach(this.c, false); this.serverClose(); }
    kill() { broker.detach(this.c, false); this.serverClose(); }   // the tab crashed: no DISCONNECT
  };
}

// ---- 1. topic filters ----
check(NPL.topicMatch("a/+/c", "a/b/c") && !NPL.topicMatch("a/+/c", "a/b/d") && NPL.topicMatch("a/#", "a/b/c")
      && !NPL.topicMatch("a/+", "a/b/c") && NPL.topicMatch("a/b", "a/b"), "topic filters");
check(/^[0-9a-f]{8}$/.test(NPL.newAdapterId()) && /^[A-Z0-9]{10}$/.test(NPL.newRoom()), "ids and rooms");

// ---- 2. the settings block against config.h ----
const akeyHex = "00112233445566778899aabbccddeeff";
const cfg = { ssid: "HomeNet 5G", pass: "s3cret-pass!", broker: "broker.emqx.io", port: 1883, id: "0123abcd", name: "ACE", key: NPL.fromHex(akeyHex) };
const page = NPL.configBlock(cfg);
check(page.length === 256 && page[220] === 0xFF && page[219] !== 0xFF, "settings page is 256 bytes (220 used), padded with FF");
const long = NPL.configBlock({ ssid: "x".repeat(40), pass: "y".repeat(80), broker: "b", id: "0123abcdef", name: "N".repeat(30) });
check(long[8 + 32] === 0 && long[41 + 64] === 0 && long[172 + 8] === 0 && long[181 + 16] === 0, "long values are cut and NUL-ended");
let checker = path.join(here, "config_check");
try { if (!fs.existsSync(checker)) execFileSync("gcc", ["-O1", "-o", checker, path.join(here, "config_check.c")]); } catch (e) { checker = null; }
if (checker) {
  const got = JSON.parse(execFileSync(checker, { input: Buffer.from(page) }).toString());
  check(got.size === 220 && got.magic === 0x414C504E && got.version === 3, "config.h sees the right size, magic and version (3)");
  check(got.key === akeyHex, "config.h reads the adapter key the page wrote");
  check(got.wsec === 0 && [0, 1, 2].every((w) => JSON.parse(execFileSync(checker, { input: Buffer.from(NPL.configBlock({ ...cfg, wsec: w })) }).toString()).wsec === w),
        "Wi-Fi security: automatic by default, and each choice reads back");
  check(JSON.parse(execFileSync(checker, { input: Buffer.from(NPL.configBlock({ ...cfg, wsec: 7 })) }).toString()).wsec === 0, "an unknown Wi-Fi security choice is automatic");
  check(got.ssid === cfg.ssid && got.pass === cfg.pass && got.broker === cfg.broker && got.port === 1883
        && got.id === cfg.id && got.name === cfg.name, "config.h reads every field the page wrote");
  check(got.sumok === 1, "config.h agrees with the page's checksum");
  // the Wi-Fi country: the page writes it, the firmware turns it into the driver's value (a | b << 8), unknown = worldwide
  const cval = (s) => s.charCodeAt(0) | (s.charCodeAt(1) << 8);
  const ck = (c) => JSON.parse(execFileSync(checker, { input: Buffer.from(NPL.configBlock({ ...cfg, country: c })) }).toString());
  check(got.country === "XX" && got.cval === cval("XX"), "no country chosen: worldwide");
  const gb = ck("GB");
  check(gb.country === "GB" && gb.cval === cval("GB") && gb.sumok === 1 && gb.ssid === cfg.ssid && gb.name === cfg.name, "country GB is written, checksummed, and read as GB");
  check(ck("gb").country === "GB", "a lower-case country is upper-cased");
  check(ck("ZZ").country === "XX" && ck("ZZ").cval === cval("XX") && ck("Q").country === "XX" && ck("GBR").country === "XX", "an unknown country falls back to worldwide");
  check(NPL.COUNTRIES.every((x) => ck(x[0]).cval === cval(x[0]) && ck(x[0]).country === x[0]), "every country the page offers is one the firmware accepts");
  check(new Set(NPL.COUNTRIES.map((x) => x[0])).size === NPL.COUNTRIES.length && NPL.COUNTRIES[0][0] === "XX", "the country list has no repeats and starts with worldwide");
  const old = page.slice(); old[5] = old[6] = old[7] = 0; let s = 0; for (let i = 0; i < 216; i++) s += old[i];
  new DataView(old.buffer).setUint32(216, s >>> 0, true);
  const og = JSON.parse(execFileSync(checker, { input: Buffer.from(old) }).toString());
  check(og.sumok === 1 && og.country === "" && og.cval === cval("XX") && og.ssid === cfg.ssid, "no country byte reads as worldwide");
  const bad = page.slice(); bad[9] ^= 1;
  check(JSON.parse(execFileSync(checker, { input: Buffer.from(bad) }).toString()).sumok === 0, "a damaged block fails the checksum");
} else console.log("(no gcc: skipped the config.h cross-check)");

// ---- 3. the UF2 builder ----
function fakeFirmware(nBlocks, withAbs) {
  const blocks = [];
  if (withAbs) blocks.push({ flags: 0x2000, addr: 0x10FFFF00, size: 256, no: 0, num: 1, fam: 0xE48BFF57, data: new Uint8Array(256).fill(0xEF) });
  for (let i = 0; i < nBlocks; i++)
    blocks.push({ flags: 0x2000, addr: 0x10000000 + i * 256, size: 256, no: i, num: nBlocks, fam: NPL.RP2350_ARM_S, data: new Uint8Array(256).fill(i & 255) });
  return NPL.uf2Pack(blocks);
}
const fw = fakeFirmware(40, true);
const out = NPL.buildUf2(fw, page);
const ob = NPL.uf2Blocks(out);
const main = ob.filter((b) => b.fam === NPL.RP2350_ARM_S);
check(ob.length === 42, "UF2 has the firmware, the absolute block and the settings block");
check(ob.some((b) => b.fam === 0xE48BFF57), "the absolute block is kept");
check(main.every((b, i) => b.no === i && b.num === 41), "the firmware's blocks are renumbered with the settings block");
const sb = main.find((b) => b.addr === NPL.CONFIG_ADDR);
check(sb && sb.data.every((v, i) => v === page[i]), "the settings block sits at the last 4 KB of flash");
const again = NPL.uf2Blocks(NPL.buildUf2(out, NPL.configBlock({ ...cfg, name: "BOB" })));
check(again.length === 42 && again.filter((b) => b.addr === NPL.CONFIG_ADDR).length === 1, "rebuilding an adapter file replaces its settings");
let threw = "";
try { NPL.buildUf2(new Uint8Array(1000), page); } catch (e) { threw = e.message; }
check(/UF2/.test(threw), "a file that isn't a UF2 is refused");
threw = "";
try { NPL.buildUf2(NPL.uf2Pack([{ flags: 0x2000, addr: 0x10000000, size: 256, no: 0, num: 1, fam: 0xE48BFF56, data: new Uint8Array(256) }]), page); } catch (e) { threw = e.message; }
check(/Pico 2 W/.test(threw), "an RP2040 (Pico W) UF2 is refused for a Pico 2 W");
{
  const w = []; for (let i = 0; i < 30; i++) w.push({ flags: 0x2000, addr: 0x10000000 + i * 256, size: 256, no: i, num: 30, fam: NPL.RP2040, data: new Uint8Array(256).fill(i) });
  const pw = NPL.uf2Blocks(NPL.buildUf2(NPL.uf2Pack(w), page, "picow"));
  const at = 0x10000000 + 2 * 1024 * 1024 - 4096;
  check(NPL.configAddr("picow") === at && pw.length === 31 && pw.every((b) => b.fam === NPL.RP2040) && pw.find((b) => b.addr === at),
        "a Pico W adapter file: RP2040 blocks, settings in the last 4 KB of 2 MB");
  threw = ""; try { NPL.buildUf2(fw, page, "picow"); } catch (e) { threw = e.message; }
  check(/for the Pico 2 W, not the Pico W/.test(threw), "Pico 2 W firmware is refused for a Pico W, saying which board it is for");
}
threw = "";
try { NPL.buildUf2(fakeFirmware(16400, false), page); } catch (e) { threw = e.message; }
check(/too big/.test(threw), "firmware that would overlap the settings is refused");

// ---- 3b. the link's message security: known answers, and the page against the firmware's C (tests/sec_check.c) ----
const hx = NPL.toHex, enc = new TextEncoder();
check(hx(NPL.sha256(enc.encode("abc"))) === "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of abc");
check(hx(NPL.sha256(new Uint8Array(0))) === "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
check(hx(NPL.sha256(enc.encode("a".repeat(1000)))) === "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3", "SHA-256 over several blocks");
check(hx(NPL.hmac(new Uint8Array(20).fill(0x0b), "Hi There")) === "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "HMAC-SHA256 RFC 4231 case 1");
check(hx(NPL.hmac(enc.encode("Jefe"), "what do ya want for nothing?")) === "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "HMAC-SHA256 RFC 4231 case 2");
check(hx(NPL.hmac(new Uint8Array(131).fill(0xaa), "Test Using Larger Than Block-Size Key - Hash Key First")) === "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", "HMAC-SHA256 RFC 4231 case 6");
const S = NPL.Sec, dkey = NPL.fromHex(akeyHex), rkey = NPL.fromHex("f0".repeat(16) + "0f".repeat(16)), nonce = NPL.fromHex("0102030405060708");
const ctlMsg = S.ctlSeal(dkey, "abcd1234", 1733234567, nonce, "ROOMAB1234", rkey);
const opened = S.ctlOpen(dkey, "abcd1234", ctlMsg);
check(opened && opened.ctr === 1733234567 && opened.room === "ROOMAB1234" && hx(opened.rk) === hx(rkey), "a sealed control message opens");
check(!S.ctlOpen(dkey, "abcd1235", ctlMsg) && !S.ctlOpen(NPL.fromHex("ff" + akeyHex.slice(2)), "abcd1234", ctlMsg), "only the right adapter, with the right key, opens it");
check(!Buffer.from(ctlMsg).includes("ROOMAB1234") && !Buffer.from(ctlMsg).includes(Buffer.from(rkey.subarray(0, 8))), "the room and its key can't be read off the server");
let anyOpens = false; for (let i = 0; i < ctlMsg.length; i++) { const t = ctlMsg.slice(); t[i] ^= 4; if (S.ctlOpen(dkey, "abcd1234", t)) anyOpens = true; }
check(!anyOpens, "any changed byte and the control message is refused");
check(S.ctlOpen(dkey, "abcd1234", S.ctlSeal(dkey, "abcd1234", 5, nonce, "", null)).room === "", "an unpairing control message");
const rm = new Uint8Array([1, 0x12, 0x34, 83, 1, 1]), signed = S.roomSign(rkey, "abcd1234", rm);
check(signed.length === 18 && hx(S.roomOpen(rkey, "abcd1234", signed)) === hx(rm), "a signed room message checks");
check(!S.roomOpen(rkey, "dcba4321", signed) && !S.roomOpen(NPL.sha256(rkey), "abcd1234", signed), "another sender or room key: refused");
{ const t = signed.slice(); t[3] ^= 1; check(!S.roomOpen(rkey, "abcd1234", t), "a changed room message: refused"); }
check(!S.roomOpen(rkey, "abcd1234", rm), "an unsigned room message: refused");

let secCheck = path.join(here, "sec_check");
try { if (!fs.existsSync(secCheck)) execFileSync("gcc", ["-O2", "-I" + path.join(here, "../adapter"), "-o", secCheck, path.join(here, "sec_check.c"), path.join(here, "../adapter/npl_sec.c")]); }
catch (e) { secCheck = null; }
if (secCheck) {
  const run = (...a) => execFileSync(secCheck, a.map(String)).toString().trim();
  check(run("selftest") === "sec_check selftest: ok", "the C security passes its own known answers");
  check(run("ctl", akeyHex, "abcd1234", 1733234567, "0102030405060708", "ROOMAB1234", hx(rkey)) === hx(ctlMsg), "the page seals control messages exactly as the firmware's C does");
  const back = JSON.parse(run("open", akeyHex, "abcd1234", hx(ctlMsg)));
  check(back.ok && back.room === "ROOMAB1234" && back.rk === hx(rkey) && back.ctr === 1733234567, "the firmware opens the page's control message");
  const empty = S.ctlSeal(dkey, "abcd1234", 99, nonce, "", null);
  check(JSON.parse(run("open", akeyHex, "abcd1234", hx(empty))).ok && JSON.parse(run("open", akeyHex, "abcd1234", hx(empty))).room === "", "and its unpairing message");
  check(run("ack", akeyHex, "abcd1234", 1733234567, "ROOMAB1234") === hx(S.ack(dkey, "abcd1234", 1733234567, "ROOMAB1234")), "the adapter's answer is the one the page expects");
  check(run("ack", akeyHex, "abcd1234", 99, "-") === hx(S.ack(dkey, "abcd1234", 99, "")), "and for an unpairing");
  check(run("tag", hx(rkey), "abcd1234", hx(rm)) === hx(signed.subarray(6)), "room message tags: the page and the firmware agree");
  const long = NPL.randBytes(56);
  check(run("tag", hx(rkey), "e0e0e0e0", hx(long)) === hx(S.roomTag(rkey, "e0e0e0e0", long)), "on a full-size link message too");
} else console.log("(no gcc: skipped the page/firmware security cross-check)");

// the key exchange: both sides get the same room key and check code; another key, another of each
const kA = await NPL.Keys.make(), kB = await NPL.Keys.make(), kX = await NPL.Keys.make();
const dAB = await NPL.Keys.derive(kA.priv, kB.pub, "ROOMAB1234"), dBA = await NPL.Keys.derive(kB.priv, kA.pub, "ROOMAB1234");
check(hx(dAB.rk) === hx(dBA.rk) && dAB.code === dBA.code && /^[A-Z]+ \d [A-Z]+$/.test(dAB.code), "both players work out the same room key and check code");
const dAX = await NPL.Keys.derive(kA.priv, kX.pub, "ROOMAB1234");
check(hx(dAX.rk) !== hx(dAB.rk), "someone else's key gives another room key");
check(hx((await NPL.Keys.derive(kA.priv, kB.pub, "ROOMCD5678")).rk) !== hx(dAB.rk), "each room has its own key");
const kA2 = await NPL.Keys.load(JSON.parse(JSON.stringify(kA.jwk)));
check(kA2.pub === kA.pub && hx((await NPL.Keys.derive(kA2.priv, kB.pub, "ROOMAB1234")).rk) === hx(dAB.rk), "a stored key loads back the same");
check(NPL.Keys.commit(kA.pub) !== NPL.Keys.commit(kB.pub) && /^[0-9a-f]{32}$/.test(NPL.Keys.commit(kA.pub)), "commitments");
let badKey = false; try { await NPL.Keys.derive(kA.priv, "AAAA", "R"); } catch (e) { badKey = true; }
check(badKey, "a malformed key is refused");

// ---- 4. the lobby ----
const down = { value: false };
const WS = makeWS(down);
const events = { a: [], b: [], x: [] };
const akeys = {}, idents = {}, pinStores = {};
const akeyOf = (aid) => (akeys[aid] = akeys[aid] || NPL.randBytes(16));
const pinsOf = (uid) => { const m = (pinStores[uid] = pinStores[uid] || new Map()); return { get: (u) => m.get(u) || null, set: (u, v) => m.set(u, v) }; };
async function lobby(k, uid, name, aid, extra = {}) {
  idents[uid] = idents[uid] || await NPL.Keys.make();
  return new NPL.Lobby({ WebSocket: WS, url: "wss://test/mqtt", uid, name, aid, akey: aid ? akeyOf(aid) : null, ident: idents[uid], pins: pinsOf(uid),
                         refreshMs: 60, staleMs: 400, joinMs: 600, onevent: (kind, who) => events[k].push(kind + ":" + who.name), ...extra });
}
const ctlOf = (aid) => { const p = broker.retained.get("neopoolmd/v1/adapter/" + aid + "/room"); return p ? NPL.Sec.ctlOpen(akeyOf(aid), aid, p) : null; };
// a stand-in for an adapter: answers its control message the way the firmware does
function fakeAdapter(aid) {
  const ctl = ctlOf(aid);
  if (ctl) broker.publish("neopoolmd/v1/adapter/" + aid + "/ack", NPL.Sec.ack(akeyOf(aid), aid, ctl.ctr, ctl.room), true);
  return ctl;
}
// two adapters are online: they publish retained status "1" with will "0"
broker.publish("neopoolmd/v1/adapter/aaaa0001/status", new TextEncoder().encode("1"), true);
broker.publish("neopoolmd/v1/adapter/bbbb0002/status", new TextEncoder().encode("1"), true);

const A = await lobby("a", "uidaaaa", "ACE", "aaaa0001");
const B = await lobby("b", "uidbbbb", "BOB", "bbbb0002");
A.start(); B.start();
await until(() => A.players.has("uidbbbb") && B.players.has("uidaaaa"), "each player sees the other in the lobby");
check(A.players.get("uidbbbb").name === "BOB" && A.players.get("uidbbbb").aid === "bbbb0002" && A.players.get("uidbbbb").secure, "a player's name and adapter come through");
await until(() => A.adapter === "online", "a player sees their own adapter online");
check(!A.players.has("uidaaaa"), "a player doesn't list themselves");

// a late joiner sees retained presence
const C = await lobby("a", "uidcccc", "CAT", "");
C.start();
await until(() => C.players.has("uidaaaa") && C.players.has("uidbbbb"), "a late joiner sees everyone already there");
check(!C.invite("uidaaaa"), "a player without an adapter can't challenge");

// challenge, decline
check(A.invite("uidbbbb"), "ACE challenges BOB");
await until(() => B.invitesIn.has("uidaaaa"), "BOB gets the challenge");
check(events.b.includes("invite:ACE"), "BOB is told who challenged");
B.decline("uidaaaa");
await until(() => A.inviteOut === null, "ACE hears the no");
check(events.a.includes("declined:BOB"), "ACE is told BOB said no");

// challenge, withdraw
A.invite("uidbbbb");
await until(() => B.invitesIn.has("uidaaaa"), "BOB gets the second challenge");
A.cancel();
await until(() => !B.invitesIn.has("uidaaaa"), "withdrawing removes the challenge");

// challenge, accept -> both adapters get the same room and room key, sealed for each adapter
A.invite("uidbbbb");
await until(() => B.invitesIn.has("uidaaaa"), "BOB gets the third challenge");
const room = A.inviteOut.room;
check(!broker.log.some((l) => l.topic.endsWith("/inbox/uidbbbb") && l.text.includes(idents.uidaaaa.pub)), "the challenge doesn't reveal the challenger's key yet (only a commitment)");
B.accept("uidaaaa");
await until(() => A.room && B.room, "both players are paired");
check(A.room === room && B.room === room, "both use the room ACE made");
check(hx(A.rk) === hx(B.rk) && A.peer.code === B.peer.code, "both pages have the same room key and the same check code");
await until(() => ctlOf("aaaa0001") && ctlOf("aaaa0001").room === room && ctlOf("bbbb0002") && ctlOf("bbbb0002").room === room, "both adapters' control messages arrive");
const ca = ctlOf("aaaa0001"), cb = ctlOf("bbbb0002");
check(ca && cb && ca.room === room && cb.room === room && hx(ca.rk) === hx(A.rk) && hx(cb.rk) === hx(A.rk), "each adapter's sealed room topic holds the room and the room key, retained");
check(!broker.log.some((l) => l.text.includes(room) && /adapter\/.*\/room/.test(l.topic)), "the room isn't readable on the adapters' topics");
check(A.security() === "securing" && B.security() === "securing", "not secure until the adapters confirm");
fakeAdapter("aaaa0001"); fakeAdapter("bbbb0002");
await until(() => A.security() === "secure" && B.security() === "secure", "both pairings show secure once each adapter has answered");
broker.publish("neopoolmd/v1/adapter/aaaa0001/ack", NPL.Sec.ack(NPL.randBytes(16), "aaaa0001", ca.ctr, room), true);
await until(() => A.security() === "securing", "an answer that isn't from our adapter doesn't count");
fakeAdapter("aaaa0001");
await until(() => A.security() === "secure", "the real answer again");
check(A.peer.uid === "uidbbbb" && B.peer.uid === "uidaaaa" && B.peer.aid === "aaaa0001", "each knows their opponent");
check(pinsOf("uidaaaa").get("uidbbbb") === idents.uidbbbb.pub && !A.sec.keyChanged, "ACE remembers BOB's key; first pairing, no warning");
await until(() => A.peerAdapter === "online" && B.peerAdapter === "online", "each sees the other's adapter online");
await until(() => C.players.get("uidaaaa") && C.players.get("uidaaaa").busy, "others see the pair as in a game");
check(!C.invite("uidaaaa"), "nobody can challenge a busy player");

// a busy player turns down other challenges by itself
const D = await lobby("a", "uiddddd", "DAN", "dddd0004");
D.start();
await until(() => D.players.has("uidbbbb"), "DAN joins");
D.players.get("uidbbbb").busy = false;    // as if DAN's view were stale
D.invite("uidbbbb");
await until(() => D.inviteOut === null, "a busy player turns down a challenge");
check(B.room === room && B.invitesIn.size === 0, "and stays paired");

// someone else claims to be BOB in this pairing, with another key: ACE cancels it, and tells the real BOB
const X = { uid: "uidxxxx" };
broker.publish("neopoolmd/v1/inbox/uidaaaa", enc.encode(JSON.stringify({ k: "key", f: "uidbbbb", n: "BOB", a: "bbbb0002", r: room, pk: kX.pub })), false);
await until(() => !A.room && !B.room, "a second key for the pairing cancels it on both sides");
check(events.a.includes("tampered:BOB"), "ACE is told the pairing was tampered with");
await until(() => ctlOf("aaaa0001").room === "" && ctlOf("bbbb0002").room === "", "both adapters are taken out of the room");

// the opponent's adapter drops off: its last will says "0" (pair again first)
A.invite("uidbbbb");
await until(() => B.invitesIn.has("uidaaaa"), "BOB gets a new challenge");
B.accept("uidaaaa");
await until(() => A.room && B.room && A.room === B.room, "paired again");
const room2 = A.room;
broker.publish("neopoolmd/v1/adapter/bbbb0002/status", new TextEncoder().encode("0"), true);
await until(() => A.peerAdapter === "offline", "ACE sees BOB's adapter go offline");

// reloading the page keeps the pairing: the room and its key come back from the adapter's sealed retained topic
await until(() => ctlOf("aaaa0001") && ctlOf("aaaa0001").room === room2, "ACE's adapter has the new room");
fakeAdapter("aaaa0001");
const savedA = JSON.parse(JSON.stringify(A.peer)); const rkA = hx(A.rk);
A.stop();
const A2 = await lobby("a", "uidaaaa", "ACE", "aaaa0001", { peer: savedA });
A2.start();
await until(() => A2.room === room2 && A2.rk && hx(A2.rk) === rkA, "after a reload, ACE's room and room key come back");
await until(() => A2.security() === "secure", "and so does the adapter's confirmation");
await until(() => A2.peerAdapter === "offline", "and BOB's adapter state comes back");

// ending
A2.end();
await until(() => !B.room && !A2.room, "ending clears both players' rooms");
await until(() => ctlOf("aaaa0001").room === "" && ctlOf("bbbb0002").room === "", "both adapters are told they're unpaired (sealed)");
check(events.b.includes("ended:ACE"), "BOB is told ACE ended it");
await until(() => C.players.get("uidaaaa") && !C.players.get("uidaaaa").busy, "others see them free again");

// a man in the middle with rooms of its own: it challenges BOB as ACE (its own room) while ACE's real challenge arrives too
A2.invite("uidbbbb");
const realRoom = A2.inviteOut.room;
broker.publish("neopoolmd/v1/inbox/uidbbbb", enc.encode(JSON.stringify({ k: "invite", f: "uidaaaa", n: "ACE", a: "aaaa0001", r: "EVILROOM12", c: NPL.Keys.commit(kX.pub) })), false);
await until(() => B.invitesIn.get("uidaaaa") && B.invitesIn.get("uidaaaa").bad, "two different challenges in ACE's name are marked");
check(!B.accept("uidaaaa") && !B.room && !B.joining, "and BOB's page won't play it");
check(events.b.includes("tampered:ACE"), "BOB is told why");
A2.cancel();
await wait(30);

// the middle again: it answers ACE's challenge as BOB with its own key, then the real BOB answers too
A2.invite("uidbbbb");
await until(() => B.invitesIn.has("uidaaaa") && !B.invitesIn.get("uidaaaa").bad, "BOB gets a clean challenge");
const r3 = A2.inviteOut.room;
broker.publish("neopoolmd/v1/inbox/uidaaaa", enc.encode(JSON.stringify({ k: "accept", f: "uidbbbb", n: "BOB", a: "bbbb0002", r: r3, pk: kX.pub })), false);
await until(() => A2.room === r3, "ACE pairs with the first answer (the fake one)");
const before = events.a.filter((e) => e === "tampered:BOB").length;
B.accept("uidaaaa");
await until(() => events.a.filter((e) => e === "tampered:BOB").length > before && !A2.room, "the real BOB's answer, with another key: ACE cancels");
await until(() => !B.room && !B.joining, "and BOB doesn't end up paired either");
await wait(50);

// the middle reveals a key that isn't the one ACE committed to: BOB's page refuses it
A2.invite("uidbbbb");
await until(() => B.invitesIn.has("uidaaaa") && !B.invitesIn.get("uidaaaa").bad, "another clean challenge");
const r4 = A2.inviteOut.room;
A2.inviteOut = null;                      // ACE's page goes quiet (as if the real answer were held back)...
B.accept("uidaaaa");
await until(() => B.joining, "BOB waits for ACE's key");
broker.publish("neopoolmd/v1/inbox/uidbbbb", enc.encode(JSON.stringify({ k: "key", f: "uidaaaa", n: "ACE", a: "aaaa0001", r: r4, pk: kX.pub })), false);
await until(() => !B.joining && !B.room, "...and a key that doesn't match the commitment is refused");
check(events.b.filter((e) => e === "tampered:ACE").length >= 2, "BOB is told");
await wait(30);

// BOB's key changes (a new browser): ACE pairs, but says so
idents.uidbbbb = await NPL.Keys.make(); B.ident = idents.uidbbbb;
A2.invite("uidbbbb");
await until(() => B.invitesIn.has("uidaaaa") && !B.invitesIn.get("uidaaaa").bad, "a challenge to BOB's new browser");
B.accept("uidaaaa");
await until(() => A2.room && B.room, "paired with the new key");
check(A2.sec.keyChanged && !B.sec.keyChanged, "ACE is warned BOB's key changed; BOB isn't (ACE's didn't)");
A2.end();
await until(() => !B.room && !A2.room, "ended");

// a challenge whose key never comes: BOB gives up on his own
const F = await lobby("x", "uidffff", "FAY", "ffff0006");
F.start();
await until(() => F.players.has("uidbbbb") && B.players.has("uidffff"), "FAY joins");
F.invite("uidbbbb");
await until(() => B.invitesIn.has("uidffff"), "BOB gets FAY's challenge");
F.inviteOut = null; F.stop();             // FAY's tab closes before answering
B.accept("uidffff");
await until(() => !B.joining && events.b.includes("failed:FAY"), "BOB's page stops waiting", 2000);

// leaving cleanly removes the presence; a crash is caught by the last will
B.stop();
await until(() => !C.players.has("uidbbbb"), "a player who closes the page leaves the lobby");
D.m.ws.kill();
await until(() => !C.players.has("uiddddd"), "a player whose tab crashes leaves the lobby (last will)");
check(!broker.retained.has("neopoolmd/v1/lobby/uiddddd"), "the crashed player's presence isn't kept");

// the server goes away and comes back: the lobby reconnects
down.value = true;
C.m.ws.kill();
await until(() => !C.connected, "the lobby notices the server going away");
down.value = false;
await until(() => C.connected && C.players.has("uidaaaa"), "the lobby reconnects and refills", 4000);

// a player who stops announcing (sleeping laptop) is pruned
const E = await lobby("a", "uideeee", "EVE", "eeee0005");
E.start();
await until(() => C.players.has("uideeee"), "EVE joins");
E.timers.forEach((t) => { clearTimeout(t); clearInterval(t); }); E.timers = []; E.stopped = true;
E.m.ws.readyState = 3;     // silent: no will, no announcements
await until(() => !C.players.has("uideeee"), "a silent player drops off the table", 2000);

// junk on the lobby topics is ignored
broker.publish("neopoolmd/v1/lobby/junk1", new TextEncoder().encode("{not json"), false);
broker.publish("neopoolmd/v1/lobby/junk2", new TextEncoder().encode(JSON.stringify({ n: "<b>X</b>\u0007", a: "../../x", t: Date.now() })), false);
broker.publish("neopoolmd/v1/inbox/uidcccc", new TextEncoder().encode(JSON.stringify({ k: "invite", f: "junk2", r: "bad room!" })), false);
broker.publish("neopoolmd/v1/inbox/uidcccc", new TextEncoder().encode(JSON.stringify({ k: "invite", f: "junk3", r: "ROOMOK1234" })), false);
await wait(50);
check(!C.players.has("junk1"), "bad presence is ignored");
const j = C.players.get("junk2");
check(j && j.name === "<b>X</b>" && j.aid === "" && !j.secure, "names lose control characters, a bad adapter id is dropped, an old page is marked");
check(C.invitesIn.size === 0, "a challenge without a proper room, or without a commitment (an old page), is ignored");

// ---- 5. the browser's own adapter (VAdapter): what the Pico's firmware does on the server ----
const vev = { a: [], b: [] };
const vkA = NPL.randBytes(16), vkB = NPL.randBytes(16), vrk = NPL.randBytes(32);
const VA = new NPL.VAdapter({ WebSocket: WS, url: "wss://test/mqtt", id: "c0c0c0c0", key: vkA,
  onroom: (r) => vev.a.push("room:" + r), onmsg: (from, b) => vev.a.push(from + ":" + dec.decode(b)) });
const VB = new NPL.VAdapter({ WebSocket: WS, url: "wss://test/mqtt", id: "d0d0d0d0", key: vkB,
  onroom: (r) => vev.b.push("room:" + r), onmsg: (from, b) => vev.b.push(from + ":" + dec.decode(b)) });
VA.start(); VB.start();
await until(() => VA.connected && VB.connected, "browser adapters connect");
await until(() => dec.decode(broker.retained.get("neopoolmd/v1/adapter/c0c0c0c0/status") || new Uint8Array()) === "1", "a browser adapter says it is online (retained)");
check(!VA.send(new TextEncoder().encode("x")), "a browser adapter sends nothing before it is in a room");
// someone else tries to put it in a room: plain text (an old page) or sealed with the wrong key
broker.publish("neopoolmd/v1/adapter/c0c0c0c0/room", new TextEncoder().encode("EVILROOM12"), true);
broker.publish("neopoolmd/v1/adapter/c0c0c0c0/room", NPL.Sec.ctlSeal(NPL.randBytes(16), "c0c0c0c0", NPL.nextCtr(), nonce, "EVILROOM12", vrk), true);
await wait(40);
check(VA.room === "" && !vev.a.length, "a room that isn't sealed with the adapter's key is ignored");
// the lobby pairs them: the pages seal the room and its key for each adapter
const vctr = NPL.nextCtr();
broker.publish("neopoolmd/v1/adapter/c0c0c0c0/room", NPL.Sec.ctlSeal(vkA, "c0c0c0c0", vctr, nonce, "ROOMAB1234", vrk), true);
broker.publish("neopoolmd/v1/adapter/d0d0d0d0/room", NPL.Sec.ctlSeal(vkB, "d0d0d0d0", vctr, nonce, "ROOMAB1234", vrk), true);
await until(() => VA.room === "ROOMAB1234" && VB.room === "ROOMAB1234", "browser adapters join the room they are paired into");
check(vev.a[0] === "room:ROOMAB1234", "the emulator is told the room");
await until(() => hx(broker.retained.get("neopoolmd/v1/adapter/c0c0c0c0/ack") || new Uint8Array()) === hx(NPL.Sec.ack(vkA, "c0c0c0c0", vctr, "ROOMAB1234")),
            "a browser adapter answers its page, as the firmware does");
await wait(20);
check(VA.send(new TextEncoder().encode("ping")), "a browser adapter sends in its room");
await until(() => vev.b.includes("c0c0c0c0:ping"), "the other adapter gets it, with the sender");
check(broker.log.some((l) => l.topic === "neopoolmd/v1/room/ROOMAB1234/c0c0c0c0" && l.text.startsWith("ping") && l.n === 16), "it goes signed (12 more bytes)");
check(!vev.a.some((x) => x.includes("ping")), "an adapter doesn't get its own messages");
broker.publish("neopoolmd/v1/room/ROOMAB1234/zzzz", new TextEncoder().encode("junk"), false);
broker.publish("neopoolmd/v1/room/ROOMAB1234/e1e1e1e1", new TextEncoder().encode("unsigned-junk"), false);
broker.publish("neopoolmd/v1/room/ROOMAB1234/e1e1e1e1", NPL.Sec.roomSign(NPL.randBytes(32), "e1e1e1e1", new TextEncoder().encode("wrong-key")), false);
broker.publish("neopoolmd/v1/room/ROOMAB1234/e1e1e1e1", NPL.Sec.roomSign(vrk, "d0d0d0d0", new TextEncoder().encode("wrong-sender")), false);
await wait(30);
check(!vev.a.some((x) => /junk|wrong/.test(x)) && VA.dropped === 3, "unsigned, wrongly signed and re-addressed messages are dropped");
// a Pico in the same room (its messages signed as the firmware does) reaches the browser
broker.publish("neopoolmd/v1/room/ROOMAB1234/e0e0e0e0", NPL.Sec.roomSign(vrk, "e0e0e0e0", new TextEncoder().encode("from-pico")), false);
await until(() => vev.a.includes("e0e0e0e0:from-pico"), "a Pico's messages reach a browser adapter");
// an old control message played again doesn't move it
const oldCtl = NPL.Sec.ctlSeal(vkA, "c0c0c0c0", vctr - 100, nonce, "OLDROOM123", vrk);
broker.publish("neopoolmd/v1/adapter/c0c0c0c0/room", oldCtl, true);
await wait(30);
check(VA.room === "ROOMAB1234", "an older control message (replayed) is ignored");
broker.publish("neopoolmd/v1/adapter/c0c0c0c0/room", NPL.Sec.ctlSeal(vkA, "c0c0c0c0", NPL.nextCtr(), nonce, "", null), true);
await until(() => VA.room === "" && vev.a.includes("room:"), "ending the pairing takes the browser adapter out of the room");
VB.m.ws.kill();
await until(() => dec.decode(broker.retained.get("neopoolmd/v1/adapter/d0d0d0d0/status") || new Uint8Array()) === "0", "a closed tab's adapter shows offline (last will)");
VB.stop(); VA.stop();
await until(() => dec.decode(broker.retained.get("neopoolmd/v1/adapter/c0c0c0c0/status") || new Uint8Array()) === "0", "stopping a browser adapter says offline");

// ---- 6. the rewards window: not a pairing, and it closes itself when nothing is sent ----
const L = await lobby("a", "uidgggg", "GUS", "abab0007");
L.start();
await until(() => L.connected && L.players.has("uidaaaa"), "GUS joins the lobby");
let idled = 0;
const G = new NPL.Gift({ WebSocket: WS, url: "wss://test/mqtt", aid: "abab0007", akey: akeyOf("abab0007"), catalog: [], idleMs: 500, onidle: () => idled++ });
G.start();
await until(() => L.rewards, "the lobby sees its own rewards window has the adapter");
check(!L.room && L.security() === "" && !L.peer, "and doesn't take it for a pairing");
check(!L.invite("uidaaaa"), "challenges are paused while the rewards window is open");
await until(() => C.players.get("uidgggg") && C.players.get("uidgggg").busy, "others see GUS as busy");
check(G.left() > 0 && G.left() <= 500, "the window counts down");
await until(() => idled === 1, "with nothing sent, the rewards window closes itself", 3000);
check(!G.connected, "and disconnects");
await until(() => !L.rewards && ctlOf("abab0007") && ctlOf("abab0007").room === "", "the adapter is free again (sealed, unpaired)");
check(L.invite("uidaaaa"), "challenges work again"); L.cancel();
// while the conversation keeps moving, it stays open
let idled2 = 0;
const G2 = new NPL.Gift({ WebSocket: WS, url: "wss://test/mqtt", aid: "abab0007", akey: akeyOf("abab0007"), catalog: [], idleMs: 500, onidle: () => idled2++ });
G2.start();
await until(() => G2.connected, "a second rewards window opens");
for (let i = 0; i < 8; i++) { await wait(150); G2.deliver(new Uint8Array([72, 1, 1, 0, 0, 0, 1])); }   // the console keeps talking ('H')
check(idled2 === 0 && G2.connected, "a window that's still sending or reading stays open past the quiet time");
await until(() => idled2 === 1, "then closes once things go quiet", 3000);
await until(() => !L.rewards, "and the lobby is back to normal");
L.stop();

[A2, C, D, F].forEach((l) => l.stop());
console.log(`web_test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
