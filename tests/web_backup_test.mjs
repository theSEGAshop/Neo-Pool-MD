// web_backup_test.mjs - the save backup in the link page's rewards (GiftProto in adapter/web/neopool_link.html)
// against the game's own console side (tests/backup_console: src/items.c, src/stats.c). Round 0: the page takes
// a backup that is byte for byte the newest copy on the cartridge. Round 1: the console has saved since; the page
// sends the backup back and it is restored. Round 2: a damaged backup is refused.  node tests/web_backup_test.mjs
import { spawn } from "child_process";
import fs from "fs"; import vm from "vm"; import path from "path"; import { fileURLToPath } from "url";
const here = path.dirname(fileURLToPath(import.meta.url));
const html = fs.readFileSync(path.join(here, "../adapter/web/neopool_link.html"), "utf8");
const core = html.match(/<script id="core">([\s\S]*?)<\/script>/)[1];
const ctx = { crypto: globalThis.crypto, module: { exports: {} }, TextEncoder, TextDecoder, Uint8Array, atob: s => Buffer.from(s, "base64").toString("binary"), console, Math, Date, setTimeout, setInterval, clearInterval, clearTimeout };
vm.createContext(ctx); vm.runInContext(core, ctx);
const NPL = ctx.module.exports;
let fails = 0, checks = 0;
const check = (c, m) => { checks++; if (!c) { fails++; console.log("FAIL", m); } };
const con = spawn(path.join(here, "backup_console"));
let buf = "", round = 0, proto = new NPL.GiftProto([], []), toCon = [], log = [], kept = null, sent = false, answers = [];
const send = s => con.stdin.write(s + "\n");
con.stdout.on("data", d => {
  buf += d; let k;
  while ((k = buf.indexOf("\n")) >= 0) {
    const line = buf.slice(0, k); buf = buf.slice(k + 1);
    if (line.startsWith("P ")) {
      const p = Uint8Array.from(Buffer.from(line.slice(2), "hex"));
      for (const o of proto.got(p)) toCon.push(o);
      if (p[0] === 79) answers.push(p[1]);
      if (round === 0 && proto.backup && !kept) kept = proto.backup;
      if (round >= 1 && proto.state === "done" && !sent && kept) {
        const d = new Uint8Array(kept.data);
        if (round === 2) d[500] ^= 0x5A;
        for (const o of proto.restore(d)) toCon.push(o);
        sent = true;
      }
    } else if (line === "W") send(toCon.length ? "P " + Buffer.from(toCon.shift()).toString("hex") : "N");
    else {
      log.push(line);
      if (line.startsWith("ROUND")) { round++; proto = new NPL.GiftProto([], []); toCon = []; sent = false; }
    }
  }
});
con.on("close", () => {
  const bank = log.find(l => l.startsWith("BANK "));
  check(kept && bank, "round 0: a backup arrived");
  if (kept && bank) check(Buffer.from(kept.data).toString("hex") === bank.slice(5), "the backup is exactly the copy on the cartridge (" + kept.data.length + " bytes)");
  check(kept && kept.names.join(",") === "ACE,BOT", "the backup knows the saves' names");
  check(/READY 1 SAVES 2/.test(log.join("\n")), "round 1: the backup arrived whole and waits for the player");
  check(/RESTORED 1 SHOTS 111/.test(log.join("\n")), "restored: 111 shots again (it had saved 222 since)");
  check(answers.includes(1) && answers.includes(0), "the page heard ARRIVED then RESTORED");
  check(/MSG THE BACKUP ARRIVED DAMAGED SHOTS 222/.test(log.join("\n")), "round 2: a damaged backup is refused, nothing changed");
  check(answers.includes(3), "the page heard it was refused");
  console.log(log.filter(l => !l.startsWith("BANK")).join("\n"));
  console.log(checks + " checks, " + fails + " failed");
  process.exit(fails ? 1 : 0);
});
