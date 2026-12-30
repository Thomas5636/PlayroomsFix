"""python tools/make_patches.py <folder with original files> <folder with patched files>
Both folders look like the game's own folder. Writes src/patches.inc and tools/files.txt (MD5 of each file, original and patched).

patches.inc: It holds none of the game's bytes: for each place only the XOR difference between original and
patched, and a checksum of both. Applying the same difference twice gives the original back."""
import hashlib, pathlib, sys
R = pathlib.Path(__file__).resolve().parents[1]
O, P = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
F = [('Playrooms_Data/level0', 'always'), ('Playrooms_Data/globalgamemanagers', 'always'), ('Playrooms_Data/globalgamemanagers.assets', 'always'),
     ('Playrooms_Data/sharedassets2.assets', 'SmallTextures'), ('Playrooms_Data/sharedassets4.assets', 'SmallTextures'),
     ('Playrooms_Data/level2', 'FewerBalls'), ('Playrooms_Data/level4', 'always'), ('GameAssembly.dll', 'always')]
C, GAP = 8, 16  # bytes checked on each side of a change; changes closer than GAP are joined, so checks never overlap one
def fnv(b):
    h = 0xcbf29ce484222325
    for x in b: h = (h ^ x) * 0x100000001b3 & (1 << 64) - 1
    return h
blob, runs, files, md5s = bytearray(), [], [], []
for name, key in F:
    a, b = (O / name).read_bytes(), (P / name).read_bytes()
    assert len(a) == len(b), name
    at = []
    for k in range(0, len(a), 65536):
        x, y = a[k:k + 65536], b[k:k + 65536]
        if x != y: at += [k + i for i in range(len(x)) if x[i] != y[i]]
    joined = []
    for i in at:
        if joined and i - joined[-1][1] <= GAP: joined[-1][1] = i
        else: joined.append([i, i])
    first = len(runs)
    for s, e in joined:
        s, n = s - C, e - s + 1 + 2 * C
        assert s >= 0 and s + n <= len(a) and n <= 512, (name, s, n)
        x, y = a[s:s + n], b[s:s + n]; runs.append((s, n, len(blob), fnv(x), fnv(y))); blob += bytes(u ^ v for u, v in zip(x, y))[C:-C]
    files.append((name.replace('/', '\\\\'), key, len(a), first, len(runs) - first))
    md5s.append((name, hashlib.md5(a).hexdigest(), hashlib.md5(b).hexdigest()))
    print(name, 'changed bytes', len(at), 'places', len(joined))
t = ['/* made by tools/make_patches.py: do not edit */', 'static const struct { const char *name, *key; long long size; int first, count; } files[] = {']
t += ['    {"%s", "%s", %dLL, %d, %d},' % f for f in files] + ['};', 'static const struct { unsigned at; unsigned short n; unsigned data; unsigned long long original, patched; } runs[] = {']
t += ['    {%d, %d, %d, 0x%xULL, 0x%xULL},' % r for r in runs] + ['};', '/* original XOR patched, for the middle of each place (without the %d bytes on each side that are only checked) */' % C, '#define SIDE %d' % C, '', 'static const unsigned char blob[] = {']
t += ['    ' + ','.join(map(str, blob[i:i + 32])) + ',' for i in range(0, len(blob), 32)] + ['};']
(R / 'src/patches.inc').write_text('\n'.join(t) + '\n', newline='\n')
(R / 'tools/files.txt').write_text('\n'.join(' '.join(x) for x in md5s) + '\n', newline='\n')
print('places', len(runs), 'table bytes', len(blob))
