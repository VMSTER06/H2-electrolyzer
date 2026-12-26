#!/usr/bin/env python3
"""
Генератор 3D-модели накладных рассеивателей из белого PETG
для 16 адресных светодиодов WS2812B (лента 30 LED/м, ширина 10 мм).

Без внешних зависимостей: строит точную замкнутую (watertight) сетку
и проверяет каждый ребро/объём после повторного чтения STL.

Ориентация печати (БЕЗ поддержек):
  Z = 0.0 мм — лицевой рассеиватель (0.8 мм, 4 слоя по 0.2 мм) лежит на столе;
  Z = 0.0..0.8 мм — фаска 45° по периметру;
  Z = 0.8..4.3 мм — замкнутая световая камера (стены 2.0 мм, без засветки по бокам);
  Z = 4.3..7.5 мм — два боковых борта с открытыми торцами 12.0×3.2 мм под ленту/провода.
"""
import math
import os
import struct
from collections import Counter

OUT_DIR = os.path.dirname(os.path.abspath(__file__))

# Параметры одного плафона-рассеивателя (в мм)
OUTER_L = 22.0   # длина вдоль ленты/проводов (X)
OUTER_W = 16.0   # ширина поперёк ленты (Y)
OUTER_H = 7.5    # общая высота (Z)
WALL_XY = 2.0    # толщина боковых стенок
FACE_T  = 0.8    # толщина лицевого рассеивателя (4 слоя по 0.2 мм — белый PETG)
SLOT_H  = 3.2    # высота прохода под ленту 10 мм / 3 провода с торцов

# Производные размеры:
#   Внутренняя полость: 18.0 × 12.0 × 6.7 мм (лента 10 мм + 1 мм зазор с каждой стороны)
#   Торцевые проходы:   12.0 × 3.2 мм (открыты с обеих сторон вдоль X)
CHAMFER = FACE_T           # 0.8 мм (45° фаска, Z=0..0.8)
Z0 = 0.0
Z1 = FACE_T                # 0.8 мм
Z2 = OUTER_H - SLOT_H      # 4.3 мм
Z3 = OUTER_H               # 7.5 мм


def add_quad(tris, a, b, c, d):
    """Добавляет два треугольника (a,b,c) и (a,c,d) против часовой стрелки снаружи."""
    tris.append((a, b, c))
    tris.append((a, c, d))


def build_single_cap_indexed():
    """
    Возвращает (verts, tris) одного плафона на строгой сетке без T-стыков.
    Координаты X: -x0 (-11), -xi (-9), +xi (+9), +x0 (+11)
    Координаты Y: -y0 (-8),  -yi (-6), +yi (+6), +y0 (+8)
    """
    x0 = OUTER_L / 2.0          # 11.0
    y0 = OUTER_W / 2.0          # 8.0
    xi = x0 - WALL_XY           # 9.0
    yi = y0 - WALL_XY           # 6.0
    xc = x0 - CHAMFER           # 10.2
    yc = y0 - CHAMFER           # 7.2

    verts = []
    vmap = {}

    def V(x, y, z):
        key = (round(x, 6), round(y, 6), round(z, 6))
        idx = vmap.get(key)
        if idx is None:
            idx = len(verts)
            verts.append(key)
            vmap[key] = idx
        return idx

    tris = []

    # ── 1. Нижняя грань на столе (Z0=0, нормаль -Z) ─────────────────────────
    # Сетка 3×3 по ([-xc,-xi,xi,xc] × [-yc,-yi,yi,yc]) не нужна, достаточно 4 углов,
    # но чтобы стык с Z1 по периметру был 1-в-1 без T-стыков, используем 12 точек по контуру!
    # Контур Z0 (12 точек против часовой стрелки, глядя сверху +Z):
    ring_z0 = [
        V(-xc, -yc, Z0), V(-xi, -yc, Z0), V( xi, -yc, Z0), V( xc, -yc, Z0),
        V( xc, -yi, Z0), V( xc,  yi, Z0), V( xc,  yc, Z0),
        V( xi,  yc, Z0), V(-xi,  yc, Z0), V(-xc,  yc, Z0),
        V(-xc,  yi, Z0), V(-xc, -yi, Z0),
    ]
    # Внешний контур Z1 (12 точек, точно соответствуют ring_z0):
    ring_z1 = [
        V(-x0, -y0, Z1), V(-xi, -y0, Z1), V( xi, -y0, Z1), V( x0, -y0, Z1),
        V( x0, -yi, Z1), V( x0,  yi, Z1), V( x0,  y0, Z1),
        V( xi,  y0, Z1), V(-xi,  y0, Z1), V(-x0,  y0, Z1),
        V(-x0,  yi, Z1), V(-x0, -yi, Z1),
    ]
    # Внешний контур Z2 (12 точек):
    ring_z2 = [
        V(-x0, -y0, Z2), V(-xi, -y0, Z2), V( xi, -y0, Z2), V( x0, -y0, Z2),
        V( x0, -yi, Z2), V( x0,  yi, Z2), V( x0,  y0, Z2),
        V( xi,  y0, Z2), V(-xi,  y0, Z2), V(-x0,  y0, Z2),
        V(-x0,  yi, Z2), V(-x0, -yi, Z2),
    ]

    # Дно Z0 (веер из центральной точки, нормаль -Z → по часовой стрелке глядя сверху)
    c0 = V(0.0, 0.0, Z0)
    n_ring = len(ring_z0)
    for i in range(n_ring):
        a = ring_z0[i]
        b = ring_z0[(i + 1) % n_ring]
        tris.append((c0, b, a))

    # Фаска 45° (Z0 → Z1, нормаль наружу и вниз)
    for i in range(n_ring):
        a0, b0 = ring_z0[i], ring_z0[(i + 1) % n_ring]
        a1, b1 = ring_z1[i], ring_z1[(i + 1) % n_ring]
        add_quad(tris, a0, b0, b1, a1)

    # Внешние вертикальные стенки (Z1 → Z2, нормаль наружу)
    for i in range(n_ring):
        a1, b1 = ring_z1[i], ring_z1[(i + 1) % n_ring]
        a2, b2 = ring_z2[i], ring_z2[(i + 1) % n_ring]
        add_quad(tris, a1, b1, b2, a2)

    # ── 2. Внутренняя полость (Z1..Z2): дно полости + 4 стенки ───────────────
    in_z1 = [V(-xi, -yi, Z1), V( xi, -yi, Z1), V( xi,  yi, Z1), V(-xi,  yi, Z1)]
    in_z2 = [V(-xi, -yi, Z2), V( xi, -yi, Z2), V( xi,  yi, Z2), V(-xi,  yi, Z2)]

    # Пол полости (Z1, нормаль +Z — вверх внутрь полости)
    add_quad(tris, in_z1[0], in_z1[1], in_z1[2], in_z1[3])

    # 4 внутренние стенки (Z1 → Z2, нормаль внутрь полости)
    for i in range(4):
        a1, b1 = in_z1[i], in_z1[(i + 1) % 4]
        a2, b2 = in_z2[i], in_z2[(i + 1) % 4]
        add_quad(tris, b1, a1, a2, b2)

    # ── 3. Горизонтальные полки на Z2 в торцах (дно проходов под ленту/провода)
    # Правый торец (X = xi..x0, Y = -yi..+yi), нормаль +Z:
    add_quad(tris, in_z2[1], ring_z2[4], ring_z2[5], in_z2[2])
    # Левый торец (X = -x0..-xi, Y = -yi..+yi), нормаль +Z:
    add_quad(tris, ring_z2[11], in_z2[0], in_z2[3], ring_z2[10])

    # ── 4. Два боковых борта от Z2 до Z3 (вдоль Y = -y0..-yi и Y = +yi..+y0) ─
    # Южный борт (Y = -y0..-yi, X = -x0..+x0):
    # Контур на Z2 (против часовой стрелки глядя сверху):
    south_z2 = [
        ring_z2[0], ring_z2[1], ring_z2[2], ring_z2[3],
        ring_z2[4], in_z2[1], in_z2[0], ring_z2[11],
    ]
    south_z3 = [
        V(-x0, -y0, Z3), V(-xi, -y0, Z3), V( xi, -y0, Z3), V( x0, -y0, Z3),
        V( x0, -yi, Z3), V( xi, -yi, Z3), V(-xi, -yi, Z3), V(-x0, -yi, Z3),
    ]
    for i in range(len(south_z2)):
        a2, b2 = south_z2[i], south_z2[(i + 1) % len(south_z2)]
        a3, b3 = south_z3[i], south_z3[(i + 1) % len(south_z3)]
        add_quad(tris, a2, b2, b3, a3)
    # Верх южного борта (Z3, нормаль +Z) — 3 прямоугольника вдоль X:
    add_quad(tris, south_z3[0], south_z3[1], south_z3[6], south_z3[7])
    add_quad(tris, south_z3[1], south_z3[2], south_z3[5], south_z3[6])
    add_quad(tris, south_z3[2], south_z3[3], south_z3[4], south_z3[5])

    # Северный борт (Y = +yi..+y0, X = -x0..+x0):
    north_z2 = [
        ring_z2[10], in_z2[3], in_z2[2], ring_z2[5],
        ring_z2[6], ring_z2[7], ring_z2[8], ring_z2[9],
    ]
    north_z3 = [
        V(-x0,  yi, Z3), V(-xi,  yi, Z3), V( xi,  yi, Z3), V( x0,  yi, Z3),
        V( x0,  y0, Z3), V( xi,  y0, Z3), V(-xi,  y0, Z3), V(-x0,  y0, Z3),
    ]
    for i in range(len(north_z2)):
        a2, b2 = north_z2[i], north_z2[(i + 1) % len(north_z2)]
        a3, b3 = north_z3[i], north_z3[(i + 1) % len(north_z3)]
        add_quad(tris, a2, b2, b3, a3)
    # Верх северного борта (Z3, нормаль +Z) — 3 прямоугольника вдоль X:
    add_quad(tris, north_z3[0], north_z3[1], north_z3[8 - 1], north_z3[7] if False else north_z3[7])
    # Явно перечислим без трюков:
    tris.pop(); tris.pop()
    add_quad(tris, north_z3[0], north_z3[1], north_z3[6], north_z3[7])
    add_quad(tris, north_z3[1], north_z3[2], north_z3[5], north_z3[6])
    add_quad(tris, north_z3[2], north_z3[3], north_z3[4], north_z3[5])

    return verts, tris


def write_binary_stl(path, triangles):
    """Записывает бинарный STL из списка ((x1,y1,z1), (x2,y2,z2), (x3,y3,z3))."""
    header = b"H2 PRO WS2812B PETG diffuser cap (mm)".ljust(80, b"\x00")[:80]
    with open(path, "wb") as f:
        f.write(header)
        f.write(struct.pack("<I", len(triangles)))
        for a, b, c in triangles:
            ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
            vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
            nx = uy * vz - uz * vy
            ny = uz * vx - ux * vz
            nz = ux * vy - uy * vx
            nl = math.sqrt(nx * nx + ny * ny + nz * nz)
            if nl > 0:
                nx, ny, nz = nx / nl, ny / nl, nz / nl
            f.write(struct.pack(
                "<12fH",
                nx, ny, nz,
                a[0], a[1], a[2],
                b[0], b[1], b[2],
                c[0], c[1], c[2],
                0,
            ))


def verify_binary_stl(path):
    """Повторно открывает бинарный STL и проверяет замкнутость, объём и габариты."""
    with open(path, "rb") as f:
        f.read(80)
        count = struct.unpack("<I", f.read(4))[0]
        edges = Counter()
        vol6 = 0.0
        xs, ys, zs = [], [], []
        degen = 0
        for _ in range(count):
            data = struct.unpack("<12fH", f.read(50))
            a = (round(data[3], 4), round(data[4], 4), round(data[5], 4))
            b = (round(data[6], 4), round(data[7], 4), round(data[8], 4))
            c = (round(data[9], 4), round(data[10], 4), round(data[11], 4))
            if a == b or b == c or c == a:
                degen += 1
            edges[(a, b)] += 1
            edges[(b, c)] += 1
            edges[(c, a)] += 1
            vol6 += (
                a[0] * (b[1] * c[2] - b[2] * c[1])
                + a[1] * (b[2] * c[0] - b[0] * c[2])
                + a[2] * (b[0] * c[1] - b[1] * c[0])
            )
            for p in (a, b, c):
                xs.append(p[0]); ys.append(p[1]); zs.append(p[2])

    watertight = all(edges[(v, u)] == cnt for (u, v), cnt in edges.items()) and degen == 0
    vol_cm3 = (vol6 / 6.0) / 1000.0
    size = (max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs))
    return {
        "triangles": count,
        "watertight": watertight,
        "degen": degen,
        "vol_cm3": vol_cm3,
        "mass_g": vol_cm3 * 1.27,
        "size": size,
    }


def main():
    verts, tris = build_single_cap_indexed()
    single_tris = [(verts[a], verts[b], verts[c]) for a, b, c in tris]

    single_path = os.path.join(OUT_DIR, "led_cap_1x_test.stl")
    write_binary_stl(single_path, single_tris)

    # Комплект 16 шт. (сетка 4×4, зазор 5 мм, центрирован по X/Y, Z=0 на столе)
    gap = 5.0
    step_x = OUTER_L + gap
    step_y = OUTER_W + gap
    cx = 1.5 * step_x
    cy = 1.5 * step_y
    plate_tris = []
    for row in range(4):
        for col in range(4):
            dx = col * step_x - cx
            dy = row * step_y - cy
            for a, b, c in single_tris:
                plate_tris.append((
                    (a[0] + dx, a[1] + dy, a[2]),
                    (b[0] + dx, b[1] + dy, b[2]),
                    (c[0] + dx, c[1] + dy, c[2]),
                ))

    plate_path = os.path.join(OUT_DIR, "led_caps_16x_plate.stl")
    write_binary_stl(plate_path, plate_tris)

    for label, p in [("1x test", single_path), ("16x plate", plate_path)]:
        r = verify_binary_stl(p)
        s = r["size"]
        print(
            f"[{label}] {os.path.basename(p)}: "
            f"{s[0]:.1f}x{s[1]:.1f}x{s[2]:.1f} mm, "
            f"tris={r['triangles']}, watertight={r['watertight']}, "
            f"vol={r['vol_cm3']:.2f} cm3 (~{r['mass_g']:.1f} g PETG)"
        )
        assert r["watertight"], f"{label} is NOT watertight!"
        assert r["vol_cm3"] > 0, f"{label} has non-positive volume!"


if __name__ == "__main__":
    main()
