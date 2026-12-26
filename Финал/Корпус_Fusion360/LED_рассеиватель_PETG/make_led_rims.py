#!/usr/bin/env python3
"""
Генератор 3D-моделей цельных ободов-рассеивателей из белого PETG
под ленту WS2812B 10 мм для пульта (REV104) и мозга (H2 PRO).

Конструкция (Г-образная рамка, клеится на верхнюю кромку крышки и опускается на ленту):
  - Печать вверх ногами БЕЗ поддержек: Z = 0 — верхняя лицевая плоскость обода на столе;
  - Полка под клей на крышку: 4,0 мм внутрь от наружного края корпуса, толщина 1,6 мм;
  - Полость под ленту: 4,0 мм от наружной стенки корпуса до рассеивателя;
  - Стенка рассеивателя: 0,8 мм (2 периметра соплом 0,4 мм — мягкий свет белого PETG);
  - Юбка вниз от верха крышки: 16,0 мм (общая высота детали 17,6 мм);
  - Наружная фаска 45° по верхнему ребру: 0,8 мм.

Модели (по фактическим замерам STL крышек):
  1. Пульт REV104: 100,00 × 65,52 мм, скругление углов R = 2,64 мм
  2. Мозг (проверено 18.10.2026): 140,00 × 180,00 мм, скругление углов R = 5,30 мм
     (потайные лунки 4 винтов М3 начинаются с 4,60 мм от края → полка 4,0 мм оставляет зазор 0,60 мм).
"""
import math
import os
import shutil
import struct
from collections import Counter

OUT_DIR = os.path.dirname(os.path.abspath(__file__))
DESKTOP_DIR = r"C:\Users\vladm\Desktop\Ободы_LED_печать"

# Параметры сечения (мм)
LIP_IN = 4.0      # заход полки под клей на крышку внутрь от наружной стенки корпуса
TOP_T = 1.6       # толщина верхней полки (8 слоёв по 0,2 мм)
CAVITY = 4.0      # радиальная полость от стенки корпуса до внутренней грани рассеивателя
WALL = 0.8        # толщина стенки рассеивателя (2 периметра 0,4 мм)
SKIRT = 16.0      # глубина опускания юбки вниз от верха крышки
CHAMFER = 0.8     # фаска 45° на внешнем верхнем ребре

SEGS_PER_CORNER = 20  # 80 сегментов по периметру — гладкие скругления


def rounded_rect_ring(W, H, R, d, segs=SEGS_PER_CORNER):
    """Возвращает 4*segs точек (x, y) против часовой стрелки для контура со смещением d."""
    hw = W / 2.0 + d
    hh = H / 2.0 + d
    r = max(0.4, R + d)
    # 4 центра дуг: правый-верх, левый-верх, левый-низ, правый-низ
    corners = [
        ( hw - r,  hh - r, 0.0,            math.pi / 2.0),
        (-hw + r,  hh - r, math.pi / 2.0,  math.pi),
        (-hw + r, -hh + r, math.pi,        3.0 * math.pi / 2.0),
        ( hw - r, -hh + r, 3.0 * math.pi / 2.0, 2.0 * math.pi),
    ]
    pts = []
    for cx, cy, a0, a1 in corners:
        for i in range(segs):
            ang = a0 + (a1 - a0) * (i / float(segs))
            pts.append((cx + r * math.cos(ang), cy + r * math.sin(ang)))
    return pts


def build_rim_mesh(W, H, R):
    """Строит замкнутую (watertight) сетку обода-рассеивателя, Z=0 на столе."""
    # Сечение (d, z) в порядке, дающем нормали строго НАРУЖУ при обходе кольца против часовой стрелки:
    profile = [
        (-LIP_IN,          0.0),            # 0: внутренний край верха (на столе)
        (CAVITY,           0.0),            # 1: начало фаски 45° (CAVITY + WALL - CHAMFER = CAVITY)
        (CAVITY + WALL,    CHAMFER),        # 2: наружная грань после фаски
        (CAVITY + WALL,    TOP_T + SKIRT),  # 3: наружный нижний край юбки
        (CAVITY,           TOP_T + SKIRT),  # 4: внутренний нижний край юбки
        (CAVITY,           TOP_T),          # 5: верх полости под ленту
        (-LIP_IN,          TOP_T),          # 6: внутренний край клеевой полки
    ]
    rings = [rounded_rect_ring(W, H, R, d) for d, _ in profile]
    n_p = len(profile)
    n_r = len(rings[0])

    tris = []
    for k in range(n_p):
        kn = (k + 1) % n_p
        z0 = profile[k][1]
        z1 = profile[kn][1]
        r0 = rings[k]
        r1 = rings[kn]
        for i in range(n_r):
            inext = (i + 1) % n_r
            a = (r0[i][0],     r0[i][1],     z0)
            b = (r0[inext][0], r0[inext][1], z0)
            c = (r1[inext][0], r1[inext][1], z1)
            d = (r1[i][0],     r1[i][1],     z1)
            tris.append((a, b, c))
            tris.append((a, c, d))
    return tris


def write_binary_stl(path, triangles, label):
    header = f"H2 PRO LED diffuser rim: {label} (mm)".encode("ascii", errors="ignore").ljust(80, b"\x00")[:80]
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


def verify_stl(path):
    with open(path, "rb") as f:
        f.read(80)
        count = struct.unpack("<I", f.read(4))[0]
        edges = Counter()
        vol6 = 0.0
        xs, ys, zs = [], [], []
        degen = 0
        for _ in range(count):
            d = struct.unpack("<12fH", f.read(50))
            a = (round(d[3], 4), round(d[4], 4), round(d[5], 4))
            b = (round(d[6], 4), round(d[7], 4), round(d[8], 4))
            c = (round(d[9], 4), round(d[10], 4), round(d[11], 4))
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
    return dict(triangles=count, watertight=watertight, degen=degen, vol_cm3=vol_cm3, mass_g=vol_cm3 * 1.27, size=size)


def render_preview(out_png, specs):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from mpl_toolkits.mplot3d.art3d import Poly3DCollection

    fig = plt.figure(figsize=(11, 5.2), dpi=140)
    for idx, (title, W, H, R, tris) in enumerate(specs, 1):
        ax = fig.add_subplot(1, 2, idx, projection="3d")
        # Отображаем в рабочем положении (крышка сверху, юбка вниз): z_disp = 17.6 - z
        h_tot = TOP_T + SKIRT
        polys = [[(p[0], p[1], h_tot - p[2]) for p in t] for t in tris]
        col = Poly3DCollection(polys, facecolors="#e6eef8", edgecolors="#4a607a", linewidths=0.15, alpha=0.92)
        ax.add_collection3d(col)
        lim = max(W, H) * 0.58
        ax.set_xlim(-lim, lim)
        ax.set_ylim(-lim, lim)
        ax.set_zlim(-10, lim * 0.6)
        ax.set_title(title, fontsize=11, pad=8)
        ax.set_xlabel("X, мм"); ax.set_ylabel("Y, мм"); ax.set_zlabel("Z, мм")
        ax.view_init(elev=28, azim=-40)
    plt.tight_layout()
    plt.savefig(out_png)
    plt.close(fig)


def main():
    os.makedirs(DESKTOP_DIR, exist_ok=True)
    jobs = [
        ("Обод_LED_пульт_100x65.5.stl", "Remote REV104 100x65.52", 100.0, 65.52, 2.64),
        ("Обод_LED_мозг_140x180.stl",   "Brain 140x180",           140.0, 180.0, 5.30),
    ]
    preview_data = []
    for fname, label, W, H, R in jobs:
        tris = build_rim_mesh(W, H, R)
        out_path = os.path.join(OUT_DIR, fname)
        write_binary_stl(out_path, tris, label)
        r = verify_stl(out_path)
        s = r["size"]
        print(
            f"[{label}] {fname}: {s[0]:.2f}x{s[1]:.2f}x{s[2]:.2f} mm | "
            f"tris={r['triangles']} | watertight={r['watertight']} | "
            f"vol={r['vol_cm3']:.2f} cm3 (~{r['mass_g']:.1f} g PETG)"
        )
        assert r["watertight"], f"{fname} NOT watertight!"
        assert r["vol_cm3"] > 0, f"{fname} inverted normals (negative volume)!"
        shutil.copy2(out_path, os.path.join(DESKTOP_DIR, fname))
        preview_data.append((f"{label}\n({s[0]:.1f}×{s[1]:.1f}×{s[2]:.1f} мм, ~{r['mass_g']:.1f} г PETG)", W, H, R, tris))

    prev_path = os.path.join(OUT_DIR, "preview_led_rims.png")
    render_preview(prev_path, preview_data)
    shutil.copy2(prev_path, os.path.join(DESKTOP_DIR, "preview_led_rims.png"))
    print("Preview saved:", prev_path)


if __name__ == "__main__":
    main()
