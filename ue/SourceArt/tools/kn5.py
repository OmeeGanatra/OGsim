"""Reader for Assetto Corsa .kn5 model files (unencrypted 'sc6969' v5/v6).

Pure Python + struct, usable standalone (stats dump) or from Blender (kn5_to_blend.py).
Layout: header, embedded textures, materials, then a recursive node tree of dummies / meshes / skinned meshes.
"""
import struct
from dataclasses import dataclass, field


class Reader:
    def __init__(self, data: bytes):
        self.b, self.p = data, 0

    def take(self, n: int) -> bytes:
        v = self.b[self.p:self.p + n]
        if len(v) != n:
            raise EOFError(f'kn5 truncated at {self.p}')
        self.p += n
        return v

    def i32(self) -> int: return struct.unpack_from('<i', self.take(4))[0]
    def u8(self) -> int: return self.take(1)[0]
    def f32(self, n: int = 1): return struct.unpack_from(f'<{n}f', self.take(4 * n)) if n > 1 else struct.unpack_from('<f', self.take(4))[0]
    def s(self) -> str: return self.take(self.i32()).decode('utf-8', 'replace')


@dataclass
class Material:
    name: str
    shader: str
    blend: int
    alpha_tested: bool
    depth_mode: int
    props: dict = field(default_factory=dict)      # name -> (value, v2, v3, v4)
    samplers: dict = field(default_factory=dict)   # sampler name -> texture name


@dataclass
class Node:
    kind: int                  # 1 dummy, 2 mesh, 3 skinned mesh
    name: str
    active: bool
    matrix: tuple = None       # dummy: row-major 4x4 (DirectX convention, translation in last row)
    verts: bytes = b''         # packed float32 vertex records
    stride: int = 0
    indices: bytes = b''       # uint16
    material: int = -1
    visible: bool = True
    transparent: bool = False
    lod_out: float = 0.0
    bones: list = field(default_factory=list)
    children: list = field(default_factory=list)

    def walk(self, depth: int = 0):
        yield self, depth
        for c in self.children:
            yield from c.walk(depth + 1)


@dataclass
class Kn5:
    version: int
    textures: dict             # name -> raw bytes (DDS / PNG)
    materials: list
    root: Node


def _node(r: Reader, version: int) -> Node:
    kind, name, nchild, active = r.i32(), r.s(), r.i32(), bool(r.u8())
    n = Node(kind, name, active)
    if kind == 1:
        n.matrix = r.f32(16)
    elif kind == 2:
        r.u8(); n.visible = bool(r.u8()); n.transparent = bool(r.u8())
        nv = r.i32(); n.stride = 44
        n.verts = r.take(nv * 44)                 # pos3 normal3 uv2 tangent3
        n.indices = r.take(r.i32() * 2)
        n.material = r.i32(); r.i32()             # layer
        r.f32(); n.lod_out = r.f32()              # lodIn, lodOut
        r.f32(3); r.f32(); r.u8()                 # bounding sphere, renderable
    elif kind == 3:
        r.u8(); n.visible = bool(r.u8()); n.transparent = bool(r.u8())
        n.bones = [(r.s(), r.f32(16)) for _ in range(r.i32())]
        nv = r.i32(); n.stride = 76
        n.verts = r.take(nv * 76)                 # + weights4 + bone indices4
        n.indices = r.take(r.i32() * 2)
        n.material = r.i32(); r.i32(); r.take(8)
    else:
        raise ValueError(f'unknown kn5 node class {kind} at {r.p} ({name!r})')
    n.children = [_node(r, version) for _ in range(nchild)]
    return n


def load(path: str) -> Kn5:
    with open(path, 'rb') as fh:
        r = Reader(fh.read())
    if r.take(6) != b'sc6969':
        raise ValueError('not an unencrypted kn5 file')
    version = r.i32()
    if version > 5:
        r.i32()
    textures = {}
    for _ in range(r.i32()):
        r.i32(); name = r.s(); textures[name] = r.take(r.i32())
    materials = []
    for _ in range(r.i32()):
        m = Material(r.s(), r.s(), r.u8(), bool(r.u8()), r.i32())
        for _ in range(r.i32()):
            pname = r.s(); m.props[pname] = (r.f32(), r.f32(2), r.f32(3), r.f32(4))
        for _ in range(r.i32()):
            sname = r.s(); r.i32(); m.samplers[sname] = r.s()
        materials.append(m)
    root = _node(r, version)
    # Anything after the node tree is a Custom Shaders Patch extension block (checksums etc.), not geometry.
    return Kn5(version, textures, materials, root)


if __name__ == '__main__':
    import sys, collections
    k = load(sys.argv[1])
    nodes = list(k.root.walk())
    meshes = [n for n, _ in nodes if n.kind in (2, 3)]
    tris = sum(len(n.indices) // 6 for n in meshes)
    print(f'v{k.version}: {len(k.textures)} textures ({sum(map(len, k.textures.values())) >> 20} MB), '
          f'{len(k.materials)} materials, {len(nodes)} nodes, {len(meshes)} meshes, {tris} tris')
    print('shaders:', dict(collections.Counter(m.shader for m in k.materials)))
    keys = ('WHEEL', 'SUSP', 'HUB', 'DISC', 'STEER', 'COCKPIT', 'LIGHT', 'DRIVER', 'LOD', 'DOOR')
    for n, d in nodes:
        if n.kind == 1 and (d <= 1 or any(t in n.name.upper() for t in keys)):
            print('  ' * d + f'[{n.name}] t=' + ', '.join(f'{v:.2f}' for v in n.matrix[12:15]))
