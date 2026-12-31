"""zip.py <package folder> <zip>: the release file. Refuses anything of the game, of a player or of a build."""
import os, re, sys, zipfile
D, Z = sys.argv[1:3]; TOP = os.path.basename(D); BAD = re.compile(r'\.(iso|cso|pbp|elf|sav|log|csv|pyc|part)$|^(ys7|image\.bin|iso\.txt|install-log\.txt|recomp_.*\.[cho])$', re.I)
files = sorted(os.path.join(d, f) for d, _, fs in os.walk(D) for f in fs); n = 0
for p in files:
    if BAD.search(os.path.basename(p)) or re.search(r'/(work|tools|play-saves|play-logs|COPY TO SD CARD)/', p): sys.exit('does not belong into a release: ' + p)
    if re.search(rb'/home/[a-z]|/mnt/c/|C:\\Users|192\.168\.\d', open(p, 'rb').read()): sys.exit('a detail of a PC is in ' + p)
with zipfile.ZipFile(Z, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for p in files:
        i = zipfile.ZipInfo(TOP + p[len(D):], (2026, 1, 1, 0, 0, 0)); i.create_system = 3; i.compress_type = zipfile.ZIP_DEFLATED; i.external_attr = (0o100755 if os.access(p, os.X_OK) else 0o100644) << 16
        z.writestr(i, open(p, 'rb').read()); n += 1
print('%s: %d files, %.1f MB' % (Z, n, os.path.getsize(Z) / 1e6))
