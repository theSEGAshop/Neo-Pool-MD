#!/bin/sh
# Run out/rom.bin headless in Genesis Plus GX through each tools/shots*.txt scenario and save the
# screenshots in screens/ as PNG.
TC=${TC:-/workspace/toolchains}
cd "$(dirname "$0")/.."
mkdir -p screens
rm -rf /tmp/np-shots && mkdir -p /tmp/np-shots
for s in tools/shots*.txt; do
    $TC/mdshot $TC/gpgx/genesis_plus_gx_libretro.so out/rom.bin "$s" /tmp/np-shots || exit 1
done
python3 - <<'PY'
from PIL import Image
import glob, os
for f in sorted(glob.glob('/tmp/np-shots/*.ppm')):
    name = os.path.basename(f)[:-4]
    Image.open(f).save('screens/%s.png' % name)
    print('screens/%s.png' % name)
PY
