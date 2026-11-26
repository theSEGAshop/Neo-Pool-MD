/* web_mock_emu.js - a stand-in for npl_emu.js (the WebAssembly emulator) for tests/web_ui_test.py: the
 * same functions, a moving test picture, a beep, and a fake link adapter that sends a numbered message
 * to the room every half second while paired and counts what it gets. */
window.NplEmu = function () {
  var heap = new Uint8Array(1 << 20), M = { HEAPU8: heap, HEAP16: new Int16Array(heap.buffer) };
  var top = 4096, room = 0, frame = 0, sent = 0;
  window.__mock = { got: [], rooms: [], frames: 0, sram: 0, loaded: 0 };
  M._malloc = function (n) { var p = top; top += (n + 15) & ~15; return p; };
  M._free = function () {};
  var VID = M._malloc(320 * 224 * 4), AUD = M._malloc(4096 * 4), SRAM = M._malloc(65536), BOX = M._malloc(512), FROM = M._malloc(16), OUT = M._malloc(64);
  M.stringToUTF8 = function (s, p, n) { for (var i = 0; i < s.length && i < n - 1; i++) heap[p + i] = s.charCodeAt(i); heap[p + i] = 0; };
  M._emu_load = function (p, n, rate) { window.__mock.loaded = n; window.__mock.rate = rate; return n > 0 ? 1 : 0; };
  M._emu_frame = function (pad, now) {
    frame++; window.__mock.frames = frame; window.__mock.pad = pad;
    for (var y = 0; y < 224; y++) for (var x = 0; x < 320; x++) {
      var i = VID + (y * 320 + x) * 4;
      heap[i] = (x + frame) & 255; heap[i + 1] = y; heap[i + 2] = pad ? 255 : 80; heap[i + 3] = 255;
    }
    if (room && frame % 30 === 0) {
      var msg = "hello " + (++sent);
      for (var k = 0; k < msg.length; k++) heap[OUT + k] = msg.charCodeAt(k);
      M.nplOut(OUT, msg.length);
    }
    var n = 800;
    for (var s = 0; s < n * 2; s++) M.HEAP16[(AUD >> 1) + s] = (frame & 8) ? 600 : -600;
    return n;
  };
  M._emu_reset = function () { frame = 0; };
  M._emu_video = function () { return VID; };
  M._emu_width = function () { return 320; };
  M._emu_height = function () { return 224; };
  M._emu_audio = function () { return AUD; };
  M._emu_sram = function () { return SRAM; };
  M._emu_sram_size = function () { return 65536; };
  M._emu_sram_dirty = function () { heap[SRAM] = 0x4E; return 1; };
  M._emu_sram_loaded = function () { window.__mock.sram = heap[SRAM]; };
  M._emu_room = function (on, epoch) { room = on; window.__mock.rooms.push(on ? "in:" + epoch : "out"); };
  M._emu_link_status = function () { return room ? (window.__mock.got.length ? 3 : 1) : 0; };
  M._emu_inbox = function () { return BOX; };
  M._emu_inbox_from = function () { return FROM; };
  M._emu_in_box = function (n) {
    var s = "", f = "";
    for (var i = 0; i < n; i++) s += String.fromCharCode(heap[BOX + i]);
    for (var j = 0; heap[FROM + j]; j++) f += String.fromCharCode(heap[FROM + j]);
    window.__mock.got.push(f + ":" + s);
  };
  return Promise.resolve(M);
};
