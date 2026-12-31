# romfs を作る。プログラムの中身は 4 KB の境目に置き、フラッシュから直接動かせるようにする
#   python3 mkromfs.py <init.elf> <busybox> <一覧 (busybox.links)> <root フォルダー> <出力> [スタックの KB] [bin に入れるプログラムと、コア 1 用の .bin...]
import os, struct, sys
init, busybox, links, root, out = sys.argv[1:6]
LINK, DIR, REG, SYM, CHR, EXEC = 0, 1, 2, 3, 5, 8
STACK = int(sys.argv[6] if len(sys.argv) > 6 else 8) << 10            # プログラム 1 つのスタックとヒープの初めの大きさ。もとは 128 KB か、リンカーの値

def small_stack(b, STACK=STACK):         # ELF の PT_GNU_STACK に、スタックの大きさを書く
    b = bytearray(b); off, = struct.unpack_from('<I', b, 28); size, n = struct.unpack_from('<HH', b, 42); hit = 0
    for i in range(n):
        p = off + i * size
        if struct.unpack_from('<I', b, p)[0] == 0x6474e551: print('スタック', struct.unpack_from('<I', b, p + 20)[0], '→', STACK); struct.pack_into('<I', b, p + 20, STACK); hit = 1
    assert hit, 'PT_GNU_STACK がありません'
    return bytes(b)

tree = {}
def put(path, node):
    d = tree
    *ds, name = path.strip('/').split('/')
    for x in ds: d = d.setdefault(x, {})
    d[name] = node
for d in ('bin', 'sbin', 'etc', 'dev', 'proc', 'sys', 'tmp', 'data', 'root', 'usr'): tree[d] = {}
put('bin/busybox', (REG | EXEC, 0, small_stack(open(busybox, 'rb').read())))
put('sbin/init', (REG | EXEC, 0, small_stack(open(init, 'rb').read(), 4 << 10)))
for f in sys.argv[7:]:
    if f.endswith('.bin'): put('lib/core1/' + os.path.basename(f), (REG, 0, open(f, 'rb').read()))      # コア 1 で動かすプログラム
    else: put('bin/' + os.path.basename(f), (REG | EXEC, 0, small_stack(open(f, 'rb').read())))
if 'micropython' in tree['bin']: put('bin/python', (SYM | EXEC, 0, b'micropython'))
for l in open(links).read().split(): put(l, (LINK, 0, b''))      # 名前だけ増やす (ハードリンク)。シンボリックリンクだと、たどるたびに RAM を使う
put('bin/sh', (LINK, 0, b''))
for name, major, minor in (('console', 5, 1), ('tty', 5, 0), ('null', 1, 3), ('zero', 1, 5), ('random', 1, 8), ('urandom', 1, 9), ('kmsg', 1, 11), ('mem', 1, 1), ('ttyAMA0', 204, 64), ('core1', 10, 240), ('core1fw', 10, 241)): put('dev/' + name, (CHR, major << 16 | minor, b''))
put('dev/ttyGS0', (SYM | EXEC, 0, b'/tmp/.ttyGS0'))                 # USB の端末。番号は起動するまで決まらないので、init が作る
for root, at, f in [(d, at, f) for d in root.split(",") for at, _, fs in os.walk(d) for f in fs]:
    if True:
        p = os.path.join(at, f); data = open(p, 'rb').read().replace(b'\r\n', b'\n')
        put(os.path.relpath(p, root).replace(os.sep, '/'), (REG | (EXEC if data[:2] == b'#!' else 0), 0, data))

pad = lambda b: b + bytes(-len(b) % 16)
csum = lambda b: -sum(struct.unpack('>%dI' % (len(b) // 4), b)) & 0xffffffff
img = bytearray(pad(b'-rom1fs-' + bytes(8) + b'rp2350\0'))
def emit(name, kind, info, data, align=False):
    nm = pad(name.encode() + b'\0')
    if align: img.extend(bytes(-(len(img) + 16 + len(nm)) % 4096))
    at = len(img); img.extend(struct.pack('>4I', kind, info, len(data), 0) + nm + pad(data)); return at, len(nm)
def seal(at, n, nxt, info=None):
    kind, old, size, _ = struct.unpack_from('>4I', img, at)
    struct.pack_into('>4I', img, at, nxt | kind, old if info is None else info, size, 0); struct.pack_into('>I', img, at + 12, csum(bytes(img[at:at + 16 + n])))
def folder(d, me, parent):  # me: このフォルダーの見出しの場所 (根は 0)
    es = []
    if not me: me = len(img); es.append((*emit('.', DIR | EXEC, me, b''), me)); parent = me
    first = es[0][0] if es else len(img)
    es.append((*emit('..', 0, parent, b''), None)); subs = []
    for name, v in sorted(d.items()):
        if isinstance(v, dict): at = emit(name, DIR | EXEC, 0, b''); es.append((*at, None)); subs.append((len(es) - 1, v))
        else: es.append((*emit(name, v[0], v[1], v[2], v[0] & 7 == REG and v[2][:4] == b'\x7fELF'), None))
    busy.extend(es[i][0] for i, (name, _) in enumerate(sorted(d.items()), len(es) - len(d)) if name == 'busybox')
    names = [None] * (len(es) - len(d)) + sorted(d)
    todo.extend((at, n, es[i + 1][0] if i + 1 < len(es) else 0) for i, (at, n, x) in enumerate(es) if names[i] and not isinstance(d[names[i]], dict) and d[names[i]][0] == LINK)
    info = {i: folder(v, es[i][0], me) for i, v in subs}
    for i, (at, n, x) in enumerate(es): seal(at, n, es[i + 1][0] if i + 1 < len(es) else 0, info.get(i, x))
    return first
busy, todo = [], []
folder(tree, 0, 0)
for at, n, nxt in todo: seal(at, n, nxt, busy[0])
struct.pack_into('>I', img, 8, len(img)); struct.pack_into('>I', img, 12, csum(bytes(img[:512])))
open(out, 'wb').write(img); print('romfs', len(img), 'バイト')
