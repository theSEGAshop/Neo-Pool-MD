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
              setTimeout, clearTimeout, setInterval, clearInterval, console, Uint8Array, DataView, Map, Array, Error };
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
    this.log.push({ topic, text: dec.decode(p), retain });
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
const cfg = { ssid: "HomeNet 5G", pass: "s3cret-pass!", broker: "broker.emqx.io", port: 1883, id: "0123abcd", name: "ACE" };
const page = NPL.configBlock(cfg);
check(page.length === 256 && page[204] === 0xFF && page[203] !== undefined, "settings page is 256 bytes, padded with FF");
const long = NPL.configBlock({ ssid: "x".repeat(40), pass: "y".repeat(80), broker: "b", id: "0123abcdef", name: "N".repeat(30) });
check(long[8 + 32] === 0 && long[41 + 64] === 0 && long[172 + 8] === 0 && long[181 + 16] === 0, "long values are cut and NUL-ended");
let checker = path.join(here, "config_check");
try { if (!fs.existsSync(checker)) execFileSync("gcc", ["-O1", "-o", checker, path.join(here, "config_check.c")]); } catch (e) { checker = null; }
if (checker) {
  const got = JSON.parse(execFileSync(checker, { input: Buffer.from(page) }).toString());
  check(got.size === 204 && got.magic === 0x414C504E && got.version === 2, "config.h sees the right size, magic and version");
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
  const old = page.slice(); old[5] = old[6] = old[7] = 0; let s = 0; for (let i = 0; i < 200; i++) s += old[i];
  new DataView(old.buffer).setUint32(200, s >>> 0, true);
  const og = JSON.parse(execFileSync(checker, { input: Buffer.from(old) }).toString());
  check(og.sumok === 1 && og.country === "" && og.cval === cval("XX") && og.ssid === cfg.ssid, "an older block (no country byte) still reads, as worldwide");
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
check(/Pico 2 W/.test(threw), "an RP2040 (Pico 1) UF2 is refused");
threw = "";
try { NPL.buildUf2(fakeFirmware(16400, false), page); } catch (e) { threw = e.message; }
check(/too big/.test(threw), "firmware that would overlap the settings is refused");

// ---- 4. the lobby ----
const down = { value: false };
const WS = makeWS(down);
const events = { a: [], b: [] };
function lobby(k, uid, name, aid) {
  return new NPL.Lobby({ WebSocket: WS, url: "wss://test/mqtt", uid, name, aid, refreshMs: 60, staleMs: 400,
                         onevent: (kind, who) => events[k].push(kind + ":" + who.name) });
}
// two adapters are online: they publish retained status "1" with will "0"
broker.publish("neopoolmd/v1/adapter/aaaa0001/status", new TextEncoder().encode("1"), true);
broker.publish("neopoolmd/v1/adapter/bbbb0002/status", new TextEncoder().encode("1"), true);

const A = lobby("a", "uidaaaa", "ACE", "aaaa0001");
const B = lobby("b", "uidbbbb", "BOB", "bbbb0002");
A.start(); B.start();
await until(() => A.players.has("uidbbbb") && B.players.has("uidaaaa"), "each player sees the other in the lobby");
check(A.players.get("uidbbbb").name === "BOB" && A.players.get("uidbbbb").aid === "bbbb0002", "a player's name and adapter come through");
await until(() => A.adapter === "online", "a player sees their own adapter online");
check(!A.players.has("uidaaaa"), "a player doesn't list themselves");

// a late joiner sees retained presence
const C = lobby("a", "uidcccc", "CAT", "");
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

// challenge, accept -> both adapters get the same retained room
A.invite("uidbbbb");
await until(() => B.invitesIn.has("uidaaaa"), "BOB gets the third challenge");
const room = A.inviteOut.room;
B.accept("uidaaaa");
await until(() => A.room && B.room, "both players are paired");
check(A.room === room && B.room === room, "both use the room ACE made");
check(dec.decode(broker.retained.get("neopoolmd/v1/adapter/aaaa0001/room") || new Uint8Array()) === room
      && dec.decode(broker.retained.get("neopoolmd/v1/adapter/bbbb0002/room") || new Uint8Array()) === room,
      "both adapters' room topics hold the room, retained");
check(A.peer.uid === "uidbbbb" && B.peer.uid === "uidaaaa" && B.peer.aid === "aaaa0001", "each knows their opponent");
await until(() => A.peerAdapter === "online" && B.peerAdapter === "online", "each sees the other's adapter online");
await until(() => C.players.get("uidaaaa") && C.players.get("uidaaaa").busy, "others see the pair as in a game");
check(!C.invite("uidaaaa"), "nobody can challenge a busy player");

// a busy player turns down other challenges by itself
const D = lobby("a", "uiddddd", "DAN", "dddd0004");
D.start();
await until(() => D.players.has("uidbbbb"), "DAN joins");
D.players.get("uidbbbb").busy = false;    // as if DAN's view were stale
D.invite("uidbbbb");
await until(() => D.inviteOut === null, "a busy player turns down a challenge");
check(B.room === room && B.invitesIn.size === 0, "and stays paired");

// the opponent's adapter drops off: its last will says "0"
broker.publish("neopoolmd/v1/adapter/bbbb0002/status", new TextEncoder().encode("0"), true);
await until(() => A.peerAdapter === "offline", "ACE sees BOB's adapter go offline");

// reloading the page keeps the pairing: the room comes back from the adapter's retained topic
A.stop();
const A2 = new NPL.Lobby({ WebSocket: WS, url: "wss://test/mqtt", uid: "uidaaaa", name: "ACE", aid: "aaaa0001",
                           peer: { uid: "uidbbbb", name: "BOB", aid: "bbbb0002" }, refreshMs: 60, staleMs: 400,
                           onevent: (k, w) => events.a.push(k + ":" + w.name) });
A2.start();
await until(() => A2.room === room, "after a reload, ACE's room comes back");
await until(() => A2.peerAdapter === "offline", "and BOB's adapter state comes back");

// ending
A2.end();
await until(() => !B.room && !A2.room, "ending clears both players' rooms");
check(!broker.retained.has("neopoolmd/v1/adapter/aaaa0001/room") && !broker.retained.has("neopoolmd/v1/adapter/bbbb0002/room"),
      "both adapters' room topics are cleared");
check(events.b.includes("ended:ACE"), "BOB is told ACE ended it");
await until(() => C.players.get("uidaaaa") && !C.players.get("uidaaaa").busy, "others see them free again");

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
const E = lobby("a", "uideeee", "EVE", "eeee0005");
E.start();
await until(() => C.players.has("uideeee"), "EVE joins");
E.timers.forEach((t) => { clearTimeout(t); clearInterval(t); }); E.timers = []; E.stopped = true;
E.m.ws.readyState = 3;     // silent: no will, no announcements
await until(() => !C.players.has("uideeee"), "a silent player drops off the table", 2000);

// junk on the lobby topics is ignored
broker.publish("neopoolmd/v1/lobby/junk1", new TextEncoder().encode("{not json"), false);
broker.publish("neopoolmd/v1/lobby/junk2", new TextEncoder().encode(JSON.stringify({ n: "<b>X</b>\u0007", a: "../../x", t: Date.now() })), false);
broker.publish("neopoolmd/v1/inbox/uidcccc", new TextEncoder().encode(JSON.stringify({ k: "invite", f: "junk2", r: "bad room!" })), false);
await wait(50);
check(!C.players.has("junk1"), "bad presence is ignored");
const j = C.players.get("junk2");
check(j && j.name === "<b>X</b>" && j.aid === "", "names lose control characters and a bad adapter id is dropped");
check(C.invitesIn.size === 0, "a challenge without a proper room is ignored");

// ---- 5. the browser's own adapter (VAdapter): what the Pico's firmware does on the server ----
const vev = { a: [], b: [] };
const VA = new NPL.VAdapter({ WebSocket: WS, url: "wss://test/mqtt", id: "c0c0c0c0",
  onroom: (r) => vev.a.push("room:" + r), onmsg: (from, b) => vev.a.push(from + ":" + dec.decode(b)) });
const VB = new NPL.VAdapter({ WebSocket: WS, url: "wss://test/mqtt", id: "d0d0d0d0",
  onroom: (r) => vev.b.push("room:" + r), onmsg: (from, b) => vev.b.push(from + ":" + dec.decode(b)) });
VA.start(); VB.start();
await until(() => VA.connected && VB.connected, "browser adapters connect");
await until(() => dec.decode(broker.retained.get("neopoolmd/v1/adapter/c0c0c0c0/status") || new Uint8Array()) === "1", "a browser adapter says it is online (retained)");
check(!VA.send(new TextEncoder().encode("x")), "a browser adapter sends nothing before it is in a room");
// the lobby pairs them: the pages publish the room on each adapter's room topic
broker.publish("neopoolmd/v1/adapter/c0c0c0c0/room", new TextEncoder().encode("ROOMAB1234"), true);
broker.publish("neopoolmd/v1/adapter/d0d0d0d0/room", new TextEncoder().encode("ROOMAB1234"), true);
await until(() => VA.room === "ROOMAB1234" && VB.room === "ROOMAB1234", "browser adapters join the room they are paired into");
check(vev.a[0] === "room:ROOMAB1234", "the emulator is told the room");
await wait(20);
check(VA.send(new TextEncoder().encode("ping")), "a browser adapter sends in its room");
await until(() => vev.b.includes("c0c0c0c0:ping"), "the other adapter gets it, with the sender");
check(!vev.a.some((x) => x.includes("ping")), "an adapter doesn't get its own messages");
broker.publish("neopoolmd/v1/room/ROOMAB1234/zzzz", new TextEncoder().encode("junk"), false);
await wait(20);
check(!vev.a.some((x) => x.includes("junk")), "a sender that isn't an adapter id is ignored");
// a Pico in the same room (raw MQTT, as the firmware publishes) reaches the browser
broker.publish("neopoolmd/v1/room/ROOMAB1234/e0e0e0e0", new TextEncoder().encode("from-pico"), false);
await until(() => vev.a.includes("e0e0e0e0:from-pico"), "a Pico's messages reach a browser adapter");
broker.publish("neopoolmd/v1/adapter/c0c0c0c0/room", new Uint8Array(0), true);
await until(() => VA.room === "" && vev.a.includes("room:"), "ending the pairing takes the browser adapter out of the room");
VB.m.ws.kill();
await until(() => dec.decode(broker.retained.get("neopoolmd/v1/adapter/d0d0d0d0/status") || new Uint8Array()) === "0", "a closed tab's adapter shows offline (last will)");
VB.stop(); VA.stop();
await until(() => dec.decode(broker.retained.get("neopoolmd/v1/adapter/c0c0c0c0/status") || new Uint8Array()) === "0", "stopping a browser adapter says offline");

[A2, C, D].forEach((l) => l.stop());
console.log(`web_test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
