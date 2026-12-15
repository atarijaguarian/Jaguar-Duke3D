"""fixhaz.py - insert the `move rN,rN` settles jas asks for (load/divide
results stored by index or overwritten while still in flight).

    python3 -I fixhaz.py file.s < jas-output
"""
import re
import sys

path = sys.argv[1]
lines = open(path).read().split('\n')
fix = {}
for m in re.finditer(r'^%s:(\d+):error: (?:indexed store of|write to) (r\d+)' % re.escape(path),
                     sys.stdin.read(), re.M):
    fix.setdefault(int(m.group(1)), set()).add(m.group(2))
for ln in sorted(fix, reverse=True):
    for r in sorted(fix[ln]):
        lines.insert(ln - 1, '\tmove\t%s,%s' % (r, r))
open(path, 'w').write('\n'.join(lines))
print('%s: %d settles' % (path, sum(len(v) for v in fix.values())))
