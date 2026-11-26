"""Tests for npl_link.py:  python3 adapter/pc/tests/test_npl_link.py
The relay with fake adapters (joining, waiting, pairing, passing frames, a third turned away, leaving),
the settings block (checked by the firmware's own C code: tests/config_check.c), and the UF2 builder."""
import asyncio, os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import npl_link as N

fails = 0
def check(c, msg):
    global fails
    if not c:
        fails += 1; print("FAIL:", msg)

async def frame_read(r):
    n, = struct.unpack(">H", await asyncio.wait_for(r.readexactly(2), 5))
    return await asyncio.wait_for(r.readexactly(n), 5)

async def adapter(port, room, name):
    r, w = await asyncio.open_connection("127.0.0.1", port)
    w.write(N.Relay.frame(b"J" + room.encode() + b"\0" + name.encode())); await w.drain()
    return r, w

async def relay_test():
    logs = []
    relay = N.Relay(0, logs.append)
    relay.KEEPALIVE = 0.3
    srv_task = asyncio.ensure_future(relay.run())
    while not relay.server:
        await asyncio.sleep(0.01)
    port = relay.server.sockets[0].getsockname()[1]
    a = await adapter(port, "ROOM1", "ALPHA")
    check(await frame_read(a[0]) == b"W", "first adapter: W (alone)")
    b = await adapter(port, "ROOM1", "BRAVO")
    got_a, got_b = await frame_read(a[0]), await frame_read(b[0])
    check(got_a == b"P" and got_b == b"P", "both told P (%r %r)" % (got_a, got_b))
    # frames pass between them unchanged, in order; 'K' and other frames are not passed on
    for i in range(50):
        a[1].write(N.Relay.frame(b"D" + bytes([i]) * (i % 40 + 1)))
    a[1].write(N.Relay.frame(b"X-not-passed")); a[1].write(N.Relay.frame(b"S\x00\x01"))
    await a[1].drain()
    seen = []
    while len(seen) < 51:
        f = await frame_read(b[0])
        if f != b"K":
            seen.append(f)
    check(all(seen[i] == b"D" + bytes([i]) * (i % 40 + 1) for i in range(50)) and seen[50] == b"S\x00\x01", "frames passed in order, unchanged")
    # a third adapter in the same room: turned away; another room is separate
    c = await adapter(port, "ROOM1", "CHARLIE")
    check(await frame_read(c[0]) == b"F", "third adapter: F (full)")
    d = await adapter(port, "OTHER", "DELTA")
    check(await frame_read(d[0]) == b"W", "another room: alone")
    # keepalives arrive
    k = await frame_read(d[0])
    check(k == b"K", "keepalive")
    # A leaves: B is told G
    a[1].close()
    while True:
        f = await frame_read(b[0])
        if f != b"K":
            break
    check(f == b"G", "B told G when A left (%r)" % f)
    # A comes back: both told P again
    a = await adapter(port, "ROOM1", "ALPHA")
    fa = await frame_read(a[0])
    while True:
        fb = await frame_read(b[0])
        if fb != b"K":
            break
    check(fa == b"P" and fb == b"P", "A back: P to both (%r %r)" % (fa, fb))
    for x in (a, b, c, d):
        x[1].close()
    relay.server.close()
    srv_task.cancel()
    try:
        await srv_task
    except (asyncio.CancelledError, Exception):
        pass
    check(any("joined room ROOM1" in l for l in logs) and any("full" in l for l in logs), "relay log lines")

asyncio.run(relay_test())

# settings block: the firmware's own C checks it (config.h layout, checksum)
here = os.path.dirname(os.path.abspath(__file__))
blob = N.config_block("MyWiFi", "secret pass!", "relay.example.net", 4646, "ABC123", "LOUNGE")
check(len(blob) == 256 and N.CONFIG_SIZE == 212, "settings block size")
tmp = tempfile.mkdtemp()
with open(os.path.join(tmp, "cfg.bin"), "wb") as f:
    f.write(blob)
exe = os.path.join(tmp, "config_check")
r = subprocess.run(["cc", "-I" + os.path.join(here, "..", "..", "pico"), "-o", exe, os.path.join(here, "config_check.c")], capture_output=True, text=True)
check(r.returncode == 0, "config_check builds: " + r.stderr)
out = subprocess.run([exe, os.path.join(tmp, "cfg.bin")], capture_output=True, text=True).stdout.strip()
check(out == "OK MyWiFi|secret pass!|relay.example.net|4646|ABC123|LOUNGE", "the firmware reads the settings: %r" % out)
bad = bytearray(blob); bad[60] ^= 1
with open(os.path.join(tmp, "bad.bin"), "wb") as f:
    f.write(bad)
out = subprocess.run([exe, os.path.join(tmp, "bad.bin")], capture_output=True, text=True).stdout.strip()
check(out.startswith("BAD"), "a damaged block is refused: %r" % out)

# UF2: a firmware made of an RP2350 'absolute' block and 300 firmware blocks; the settings page added
def blk(addr, no, num, fam, fill):
    return {"flags": N.UF2_FLAG_FAMILY, "addr": addr, "size": 256, "no": no, "num": num, "fam": fam, "data": bytes([fill]) * 256}
fw_blocks = [blk(0x10FFFF00, 0, 2, 0xE48BFF57, 0xEF)] + [blk(0x10000000 + i * 256, i, 300, N.RP2350_ARM_S, i & 255) for i in range(300)]
fw = N.uf2_pack(fw_blocks)
out = N.build_uf2(fw, blob)
bl = N.uf2_blocks(out)
main = [b for b in bl if b["fam"] == N.RP2350_ARM_S]
check(len(bl) == 302 and len(main) == 301, "UF2: one block added (%d)" % len(bl))
check([b["no"] for b in main] == list(range(301)) and all(b["num"] == 301 for b in main), "UF2: numbered again")
check(main[-1]["addr"] == N.CONFIG_ADDR and main[-1]["data"] == blob, "UF2: the settings page at the end of flash")
check(bl[0]["fam"] == 0xE48BFF57 and bl[0]["no"] == 0 and bl[0]["num"] == 2, "UF2: the absolute block kept as it was")
check(all(main[i]["data"] == fw_blocks[i + 1]["data"] and main[i]["addr"] == fw_blocks[i + 1]["addr"] for i in range(300)), "UF2: firmware unchanged")
again = N.build_uf2(out, N.config_block("Other", "", "10.0.0.2", 5000, "ZZZ", "X"))
check(len(N.uf2_blocks(again)) == 302, "UF2: settings replaced, not added twice")
try:
    N.build_uf2(N.uf2_pack([blk(0x10000000, 0, 1, 0xE48BFF56, 0)]), blob); check(False, "an RP2040 UF2 must be refused")
except ValueError:
    pass
try:
    N.build_uf2(b"hello" * 100, blob); check(False, "a non-UF2 file must be refused")
except ValueError:
    pass
big = N.uf2_pack([blk(N.CONFIG_ADDR - 256 + 128, 0, 1, N.RP2350_ARM_S, 1)])
try:
    N.build_uf2(big, blob); check(False, "a firmware reaching the settings sector must be refused")
except ValueError:
    pass
# the command line writes the same file
fwp = os.path.join(tmp, "fw.uf2"); outp = os.path.join(tmp, "out.uf2")
with open(fwp, "wb") as f:
    f.write(fw)
r = subprocess.run([sys.executable, os.path.join(here, "..", "npl_link.py"), "uf2", outp, "--ssid", "MyWiFi", "--password", "secret pass!",
                    "--server", "relay.example.net", "--room", "ABC123", "--name", "LOUNGE", "--firmware", fwp], capture_output=True, text=True)
check(r.returncode == 0 and open(outp, "rb").read() == out, "command line uf2: " + r.stdout + r.stderr)
print("npl_link tests: %d failed" % fails)
sys.exit(1 if fails else 0)
