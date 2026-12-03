// web_gift_test.mjs - the link page's rewards (GiftProto in adapter/web/neopool_link.html) against the game's
// own console side (tests/gift_console, src/items.c): every earned item arrives, owned ones aren't resent,
// the private item goes to the master, and a second visit sends nothing new.  node tests/web_gift_test.mjs
import { spawn } from "child_process";
import fs from "fs"; import vm from "vm"; import path from "path"; import { fileURLToPath } from "url";
const here = path.dirname(fileURLToPath(import.meta.url));
const html = fs.readFileSync(path.join(here, "../adapter/web/neopool_link.html"), "utf8");
const core = html.match(/<script id="core">([\s\S]*?)<\/script>/)[1];
const ctx = { crypto: globalThis.crypto, module: { exports: {} }, TextEncoder, TextDecoder, Uint8Array, atob: s => Buffer.from(s, "base64").toString("binary"), console, Math, Date, setTimeout, setInterval, clearInterval, clearTimeout };
vm.createContext(ctx); vm.runInContext(core, ctx);
const NPL = ctx.module.exports;
const ITEMS = (await import(path.join(here, "../adapter/web/npl_items.js"))).default;
const priv = JSON.parse(fs.readFileSync(path.join(here, "../out/items/thesegashop.npitem"), "utf8")).items.map(i => ({ ...i, rule: {} }));
let fails = 0, checks = 0;
const check = (c, m) => { checks++; if (!c) { fails++; console.log("FAIL", m); } };
const con = spawn(path.join(here, "gift_console"));
let buf = "", proto = new NPL.GiftProto(ITEMS, priv), toCon = [], log = [];
const send = s => con.stdin.write(s + "\n");
con.stdout.on("data", d => {
  buf += d; let k;
  while ((k = buf.indexOf("\n")) >= 0) {
    const line = buf.slice(0, k); buf = buf.slice(k + 1);
    if (line.startsWith("P ")) {
      const p = Uint8Array.from(Buffer.from(line.slice(2), "hex"));
      for (const o of proto.got(p)) toCon.push(o);
    } else if (line === "W") send(toCon.length ? "P " + Buffer.from(toCon.shift()).toString("hex") : "N");
    else { log.push(line); if (line.startsWith("ROUND 0")) { proto = new NPL.GiftProto(ITEMS, priv); toCon = []; } }
  }
});
con.on("close", () => {
  const get = (re) => log.find(l => re.test(l));
  const first = log.slice(0, log.indexOf("ROUND 0"));
  const second = log.slice(log.indexOf("ROUND 0") + 1);
  const mask = (lines, who) => { const l = lines.find(x => x.startsWith(who)); const [, lo, hi] = l.split(" "); return [parseInt(lo, 16), parseInt(hi, 16)]; };
  const [aLo, aHi] = mask(first, "ACE"), [bLo, bHi] = mask(first, "BOT");
  const has = (lo, hi, id) => id < 32 ? (lo >>> id) & 1 : (hi >>> (id - 32)) & 1;
  // ACE: 30 played (1,2,3), 6 wins (6), run 9 (10), PRO beaten (13), and the private item as master
  for (const id of [1, 2, 3, 6, 10, 13, 63]) check(has(aLo, aHi, id), "ACE has " + id);
  for (const id of [4, 5, 7, 9, 14]) check(!has(aLo, aHi, id), "ACE hasn't " + id);
  // BOT: 11 modes played (2 = 10 games), 26 wins (6, 7), modes (15), 25 hours (20); not master: no 63
  for (const id of [1, 2, 6, 7, 15, 20]) check(has(bLo, bHi, id), "BOT has " + id);
  check(!has(bLo, bHi, 63) && !has(bLo, bHi, 3), "BOT: not the private item, not 25 games");
  check(first.some(l => l.startsWith("READBACK")) && /READBACK (\d+)/.exec(first.join("\n"))[1] === /COUNT (\d+)/.exec(first.join("\n"))[1], "every kept item reads back");
  check(/NOTHING NEW/.test(second.join("\n")), "second visit: nothing new");
  console.log(first.join("\n"));
  part2();
});

// part 2: Gift's channel against the adapter's own chan.c, over a server that loses 20% of messages each
// way and repeats some; time is simulated (50 ms steps)
function part2() {
  let now = 1000, rnd = 7;
  const rand = () => { rnd = (rnd * 1103515245 + 12345) >>> 0; return (rnd >>> 16) / 65536; };
  const ad = spawn(path.join(here, "gift_adapter"));
  const sent = [];
  const g = new NPL.Gift({ WebSocket: null, url: "", aid: "abcd1234", catalog: ITEMS, extra: [], now: () => now, onchange() {} });
  g.connected = true;
  g.m = { publish(topic, payload) {
    if (!/\/room\//.test(topic) || /adapter/.test(topic)) return;
    const m = NPL.Sec.roomOpen(g.rk, g.id, Uint8Array.from(payload));      // every room message is signed with the gift's room key
    if (m) sent.push(m); else unsigned++;
  } };
  let unsigned = 0;
  g.status();
  let buf2 = "", done = null, steps = 0;
  const step = () => {
    if (done || ++steps > 40000) return finish();
    now += 50; g.tick(now);
    const lines = ["T " + now];
    while (sent.length) {
      const m = sent.shift();
      if (rand() < 0.2) continue;                                   // lost
      lines.push("M " + Buffer.from(m).toString("hex"));
      if (rand() < 0.05) lines.push("M " + Buffer.from(m).toString("hex"));   // repeated
    }
    pendingW = lines.length;
    ad.stdin.write(lines.join("\n") + "\n");
  };
  let pendingW = 0;
  ad.stdout.on("data", d => {
    buf2 += d; let k;
    while ((k = buf2.indexOf("\n")) >= 0) {
      const line = buf2.slice(0, k); buf2 = buf2.slice(k + 1);
      if (line.startsWith("M ")) { if (rand() >= 0.2) g.chanIn("ad000001", Uint8Array.from(Buffer.from(line.slice(2), "hex"))); }
      else if (line === "W") { if (--pendingW === 0) setImmediate(step); }
      else if (line.startsWith("ACE")) done = line;
      else if (line === "DONE") { finish(); }
    }
  });
  let finished = false;
  function finish() {
    if (finished) return; finished = true;
    ad.kill();
    const m = done && done.split(" ");
    const lo = m ? parseInt(m[1], 16) : 0;
    // 120 played (1-5), 30 won (6, 7), streak 6 (9), 12 link games (16)
    check(!!done, "the transfer finished over a lossy server (" + ((now - 1000) / 1000).toFixed(1) + " s simulated)");
    for (const id of [1, 2, 3, 4, 5, 6, 7, 9, 16]) check((lo >>> id) & 1, "over the channel: " + id);
    check(unsigned === 0, "every message the page sent into the room was signed");
    console.log(done);
    console.log(`${checks} checks, ${fails} failed`);
    process.exit(fails ? 1 : 0);
  }
  step();
}
