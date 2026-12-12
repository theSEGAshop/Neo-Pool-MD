# Neo-Pool MD's link page and browser version

**The link adapter itself (firmware, wiring, how it works) lives in [MD-Link](https://github.com/theSEGAshop/MD-Link)**,
its only home, shared with Neo-Pool SMS, MDMC and MSMC. Change the adapter there, never here.

What stays here is Neo-Pool MD's own part:

| | |
|---|---|
| `web/neopool_link.html` | the link page: makes the adapter file (with MD-Link's firmware), and the lobby where players see each other, challenge and pair. Online at https://thesegashop.github.io/Neo-Pool-MD/ |
| `emu/` | the browser version: Genesis Plus GX with a virtual link adapter in port 2 (`emu/README.md`) |

## Building

GitHub does it (`../.github/workflows/adapter.yml`): it copies MD-Link's code and firmware into this folder,
builds the browser emulator, runs the tests and puts the page online. It runs on every change here, and once
a day so the page picks up new firmware from MD-Link (or start it by hand from the Actions tab).

By hand, copy MD-Link in first (the copies are in `.gitignore`, so they're never committed here):

    git clone --depth 1 https://github.com/theSEGAshop/MD-Link ../md-link
    sh ../md-link/tools/install.sh adapter
    sh adapter/emu/build.sh web

## Tests (on a PC, after the copy above)

- `tests/adapter_test.c` - two consoles playing whole games through two simulated adapters (build line at the top)
- `tests/emu_test.c`, `tests/emu_wasm_test.mjs`, `tests/web_ui_test.py` - the browser version (`emu/README.md`)
- `node tests/web_test.mjs`, `node tests/web_ota_test.mjs` - the page's lobby, secure pairing and Wi-Fi updates
  against a test server and the adapter's own C
