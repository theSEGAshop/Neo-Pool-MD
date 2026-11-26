// emu_wasm_test.mjs - a smoke test of the WebAssembly emulator the browser page uses
// (adapter/emu/out/npl_emu.js + .wasm, built by adapter/emu/build.sh web). Run by the workflow after the
// build:   node tests/emu_wasm_test.mjs [adapter/emu/out/npl_emu.js] [rom.bin]
// Without a ROM it makes a tiny one (a 68000 that loops forever) and checks the module works: it loads,
// runs frames, makes a picture and sound, has save memory when the ROM asks for it, and its link adapter
// sends messages through Module.nplOut once it is put in a room. With Neo-Pool's ROM it also checks that
// the title screen comes up (the picture isn't blank after 10 seconds).
import path from "node:path";
import fs from "node:fs";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const js = path.resolve(process.argv[2] || path.join(here, "../adapter/emu/out/npl_emu.js"));
const romPath = process.argv[3];
let pass = 0, fail = 0;
const check = (ok, what) => { if (ok) pass++; else { fail++; console.log("FAIL: " + what); } };

const NplEmu = createRequire(import.meta.url)(js);
const M = await NplEmu();

function tinyRom(withSram) {
  const r = new Uint8Array(0x20000);
  const dv = new DataView(r.buffer);
  dv.setUint32(0, 0x00FFFE00); dv.setUint32(4, 0x00000200);       // stack, start
  for (let v = 2; v < 64; v++) dv.setUint32(v * 4, 0x00000200);
  const put = (o, s) => { for (let i = 0; i < s.length; i++) r[o + i] = s.charCodeAt(i); };
  put(0x100, "SEGA MEGA DRIVE ");
  put(0x120, "NPL TEST".padEnd(48)); put(0x150, "NPL TEST".padEnd(48));
  put(0x1F0, "JUE");
  dv.setUint32(0x1A0, 0); dv.setUint32(0x1A4, r.length - 1);
  if (withSram) { put(0x1B0, "RA"); r[0x1B2] = 0xF8; r[0x1B3] = 0x20; dv.setUint32(0x1B4, 0x200001); dv.setUint32(0x1B8, 0x20FFFF); }
  dv.setUint16(0x200, 0x60FE);                                       // bra.s *
  return r;
}

function load(rom) {
  const p = M._malloc(rom.length);
  M.HEAPU8.set(rom, p);
  const ok = M._emu_load(p, rom.length, 48000);
  M._free(p);
  return ok;
}

const out = [];
M.nplOut = (ptr, n) => { out.push(M.HEAPU8.slice(ptr, ptr + n)); return 1; };

const rom = romPath ? new Uint8Array(fs.readFileSync(romPath)) : tinyRom(true);
check(load(rom) === 1, "the emulator loads a ROM");
let samples = 0;
for (let f = 0; f < 600; f++) samples += M._emu_frame(0, f * 16);
const w = M._emu_width(), h = M._emu_height();
check((w === 256 || w === 320) && [192, 224, 240].includes(h), `a Mega Drive picture size (${w}x${h})`);
if (romPath) check(w === 320 && h === 224, "Neo-Pool runs in 320 x 224");
check(samples > 600 * 700 && samples < 600 * 900, `about 800 sound samples a frame at 48 kHz (${samples / 600})`);
check(M._emu_sram_size() === 65536, "save memory, as the ROM's header asks");
const px = M.HEAPU8.subarray(M._emu_video(), M._emu_video() + w * h * 4);
check(px[3] === 255, "the picture is RGBA, opaque");
if (romPath) {
  let lit = 0;
  for (let i = 0; i < px.length; i += 4) if (px[i] | px[i + 1] | px[i + 2]) lit++;
  check(lit > w * h / 10, "the game shows something after 10 seconds");
}

// the link adapter: in a room it says where its console is ('S' status) every couple of seconds
M._emu_room(1, 0x1234, 20000);
for (let f = 0; f < 200; f++) M._emu_frame(0, 20000 + f * 16);
check(out.length > 0 && out[0][0] === 1 && out[0][3] === 0x53, "the link adapter sends its status to the room ('S')");
check(M._emu_link_status() === 1, "the link adapter waits for the other adapter (status 1)");
// a message from another adapter arrives through the inbox
const from = M._emu_inbox_from(), box = M._emu_inbox();
M.stringToUTF8("abcd0123", from, 16);
M.HEAPU8.set([1, 0x55, 0x55, 0x53, 0xFF, 0], box);   // [1][epoch]['S'][no role][not there]
M._emu_in_box(6);
M._emu_frame(0, 24000);
check(M._emu_link_status() === 2, "hearing the other adapter: both adapters there (status 2)");
M._emu_room(0, 0, 25000);
check(M._emu_link_status() === 0, "out of the room (status 0)");

console.log(`emu_wasm_test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
