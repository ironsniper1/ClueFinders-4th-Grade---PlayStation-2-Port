# pentopix.py <png> <engine.log> <pento.c> : for each piece placed on the CMA board, compare the drawn pixels
# (cell centres) with the piece's 5x5 mask for its view
import re, sys, zlib, collections
def readpng(p):
    d = open(p, 'rb').read(); i = 8; idat = b''
    while i < len(d):
        n = int.from_bytes(d[i:i+4], 'big'); t = d[i+4:i+8]; c = d[i+8:i+8+n]
        if t == b'IHDR': w = int.from_bytes(c[0:4], 'big'); h = int.from_bytes(c[4:8], 'big')
        if t == b'IDAT': idat += c
        i += 12 + n
    raw = zlib.decompress(idat); st = w * 3 + 1
    return w, h, lambda x, y: tuple(raw[y*st + 1 + x*3: y*st + 4 + x*3])
w, h, px = readpng(sys.argv[1])
pc = open(sys.argv[3]).read()
body = pc[pc.index('g_shapes[NPIECES][8][26] = {'):pc.index('static const u8 g_view_dir')]
strs = re.findall(r'"([X-]{25})"', body); shapes = [strs[i*8:(i+1)*8] for i in range(12)]
GX, GY, CS = 255, 8, 14
placed = {}
for m in re.finditer(r'pentomino: piece (\d+) at cell (\d+),(\d+) view (\d+)', open(sys.argv[2]).read()):
    placed[int(m.group(1))] = tuple(map(int, m.group(2, 3, 4)))
for pnum, (cx, cy, v) in sorted(placed.items()):
    sh = shapes[pnum-1][v]
    col = lambda r, c: px(GX + (cx + c) * CS + CS // 2, GY + (cy + r) * CS + CS // 2)
    xs = [col(r, c) for r in range(5) for c in range(5) if sh[r*5+c] == 'X']
    main = collections.Counter(xs).most_common(1)[0][0]
    bad_in = sum(1 for x in xs if x != main)
    bad_out = sum(1 for r in range(5) for c in range(5) if sh[r*5+c] != 'X' and cx + c < 20 and cy + r < 15 and col(r, c) == main)
    pic = '/'.join(''.join('X' if col(r, c) == main else '.' for c in range(5)) for r in range(5))
    print(f'piece {pnum:2} view {v} {"OK " if not bad_in and not bad_out else "BAD"} mask {"/".join(sh[i:i+5] for i in range(0,25,5))} drawn {pic}')
