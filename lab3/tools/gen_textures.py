"""Генератор процедурных текстур для ЛР3 (чистый Python, без сторонних библиотек).

Запуск из корня lab3:  python tools/gen_textures.py
Создаёт PNG-файлы в папке textures/. Программа затем ЗАГРУЖАЕТ их с диска
библиотекой stb_image — как требует условие лабораторной.
"""
import math
import os
import random
import struct
import zlib

SIZE = 256
OUT = os.path.join(os.path.dirname(__file__), "..", "textures")


def write_png(path, pixels, w, h):
    """Минимальный PNG-кодировщик: RGB 8 бит, без фильтров, сжатие zlib."""
    raw = bytearray()
    for y in range(h):
        raw.append(0)  # тип фильтра строки = None
        for x in range(w):
            raw.extend(pixels[y * w + x])

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def clamp(v):
    return max(0, min(255, int(v)))


# --- Гладкий value-noise (для мрамора и дерева) ---------------------------
random.seed(11)
GRID = [[random.random() for _ in range(17)] for _ in range(17)]


def noise(x, y):
    """Билинейно интерполированный шум на сетке 16x16, бесшовный."""
    xi, yi = int(x) % 16, int(y) % 16
    xf, yf = x - int(x), y - int(y)
    sx, sy = xf * xf * (3 - 2 * xf), yf * yf * (3 - 2 * yf)
    a = GRID[yi][xi] + (GRID[yi][(xi + 1) % 16] - GRID[yi][xi]) * sx
    b = GRID[(yi + 1) % 16][xi] + (GRID[(yi + 1) % 16][(xi + 1) % 16] - GRID[(yi + 1) % 16][xi]) * sx
    return a + (b - a) * sy


def fbm(x, y):
    """Сумма октав шума — 'фрактальный' шум."""
    v, amp, freq = 0.0, 0.5, 1.0
    for _ in range(4):
        v += amp * noise(x * freq, y * freq)
        amp *= 0.5
        freq *= 2.0
    return v


def bricks():
    px = []
    bw, bh, mortar = 64, 32, 3
    for y in range(SIZE):
        row = y // bh
        for x in range(SIZE):
            xo = (x + (bw // 2 if row % 2 else 0)) % SIZE
            in_mortar = (y % bh) < mortar or (xo % bw) < mortar
            n = fbm(x / 16.0, y / 16.0)
            if in_mortar:
                g = 170 + 40 * n
                px.append((clamp(g), clamp(g), clamp(g - 10)))
            else:
                shade = 0.8 + 0.3 * n + 0.1 * ((row * 7 + xo // bw * 3) % 5) / 5
                px.append((clamp(160 * shade), clamp(60 * shade), clamp(40 * shade)))
    return px


def checker():
    px = []
    for y in range(SIZE):
        for x in range(SIZE):
            c = ((x // 32) + (y // 32)) % 2
            px.append((235, 235, 235) if c else (40, 90, 160))
    return px


def wood():
    px = []
    for y in range(SIZE):
        for x in range(SIZE):
            dx, dy = x / SIZE - 0.5, y / SIZE - 0.5
            r = math.sqrt(dx * dx + dy * dy) * 24 + fbm(x / 20.0, y / 20.0) * 4
            ring = 0.5 + 0.5 * math.sin(r * math.pi)
            px.append((clamp(120 + 80 * ring), clamp(70 + 45 * ring), clamp(30 + 20 * ring)))
    return px


def marble():
    px = []
    for y in range(SIZE):
        for x in range(SIZE):
            t = x / SIZE * 4 * math.pi + fbm(x / 16.0, y / 16.0) * 10
            v = 0.5 + 0.5 * math.sin(t)
            v = v ** 0.4
            px.append((clamp(60 + 190 * v), clamp(70 + 180 * v), clamp(80 + 175 * v)))
    return px


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, gen in [("bricks", bricks), ("checker", checker), ("wood", wood), ("marble", marble)]:
        write_png(os.path.join(OUT, name + ".png"), gen(), SIZE, SIZE)
        print("written", name + ".png")


if __name__ == "__main__":
    main()
