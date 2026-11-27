# writes src/mini_tricks.h from tools/tricks_src.py and (optionally) solutions.txt lines "idx aim power"
import sys, os
sys.path.insert(0, os.path.dirname(__file__)); from tricks_src import T
sol = {}
if len(sys.argv) > 1:
    for l in open(sys.argv[1]):
        p = l.split()
        if len(p) == 3: sol[int(p[0])] = (int(p[1]), int(p[2]))
keep = [i for i in range(len(T)) if not sol or i in sol]
o = ["/* mini_tricks.h - the trick shots (tools/gen_tricks.py from tools/tricks_src.py; the CPU's line, aim and power,",
     " * from tests/mini_test.c's search on the real physics) */", "#define N_TRICKS %d" % len(keep), "static const trick_t tricks[N_TRICKS] = {"]
for i in keep:
    n, c, b, tg, p, pt = T[i]
    m = 0
    for k in tg: m |= 1 << k
    a, pw = sol.get(i, (0, 0))
    o.append('    { "%s", {%d,%d}, %d, { %s }, 0x%04X, %d, %d, %d, %d },' % (n, c[0], c[1], len(b), ", ".join("{%d,%d,%d}" % x for x in b), m, p, pt, a, pw))
o.append("};")
open(os.path.join(os.path.dirname(__file__), '..', 'src', 'mini_tricks.h'), 'w').write("\n".join(o) + "\n")
