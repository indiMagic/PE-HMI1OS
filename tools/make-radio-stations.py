#!/usr/bin/env python3
"""The Radio Pod's built-in data as C: stations (stations.json) and a world map (Natural Earth 110m
countries, public domain), packed small enough for the Pod to run from the fast internal RAM.

    python tools/make-radio-stations.py stations.json countries.geojson.gz out.c [per_country]

Stations: up to "per_country" of each country (default 5), preferring addresses that look like MP3
streams and leaving out ones that look like AAC, Ogg or HLS (the Pod decodes MP3 only).
Map: each country's outline, simplified to about a tenth of a degree, as small steps.
The station text and the map are one block, compressed (LZ4 block layout, src/lz.h unpacks it into
big memory when the Pod starts); the tables refer to the text by offset.

Map block (little endian): rings count (u16), then per ring: feature (u8), points (u16), the first
point as lon*10, lat*10 (s16, s16), then each next as a step (s8 dx, s8 dy), or -128 followed by
s16 dx, s16 dy for a long step."""
import gzip
import json
import math
import statistics
import struct
import sys

REGIONS = ['Europe', 'North America', 'South America', 'Asia', 'Middle East', 'Africa', 'Oceania']
SHORT = {'North America': 'N. America', 'South America': 'S. America'}  # names on the tabs
TOLERANCE = 0.12  # degrees: outlines are simplified to this


def score(url):
    u = url.lower()
    s = 0
    if 'mp3' in u or 'mpeg' in u:
        s += 2
    for bad in ('aac', 'm3u8', '.ogg', 'opus', 'flac', 'hls', '.pls', '.m3u', 'aacp', '64k'):
        if bad in u:
            s -= 3
    return s


# ---- LZ4 block compression (the layout src/lz.h reads) ----

def lz_compress(data):
    out = bytearray()
    table = {}
    i = anchor = 0
    n = len(data)

    def emit(literals, match_len, offset):
        lit = len(literals)
        tok_lit = min(lit, 15)
        tok_match = 0 if match_len is None else min(match_len - 4, 15)
        out.append((tok_lit << 4) | tok_match)
        if lit >= 15:
            rest = lit - 15
            while rest >= 255:
                out.append(255)
                rest -= 255
            out.append(rest)
        out.extend(literals)
        if match_len is None:
            return
        out.extend(struct.pack('<H', offset))
        if match_len - 4 >= 15:
            rest = match_len - 4 - 15
            while rest >= 255:
                out.append(255)
                rest -= 255
            out.append(rest)

    while i + 4 <= n:
        key = data[i:i + 4]
        cand = table.get(key)
        table[key] = i
        if cand is not None and i - cand <= 65535:
            length = 4
            while i + length < n and data[cand + length] == data[i + length]:
                length += 1
            emit(data[anchor:i], length, i - cand)
            for j in range(i + 1, min(i + length, n - 3)):
                table[data[j:j + 4]] = j
            i += length
            anchor = i
        else:
            i += 1
    emit(data[anchor:], None, 0)
    return bytes(out)


def lz_decompress(src):  # to check the result here
    out = bytearray()
    i = 0
    while i < len(src):
        tok = src[i]
        i += 1
        lit = tok >> 4
        if lit == 15:
            while True:
                b = src[i]
                i += 1
                lit += b
                if b != 255:
                    break
        out.extend(src[i:i + lit])
        i += lit
        if i >= len(src):
            break
        off = src[i] | src[i + 1] << 8
        i += 2
        m = (tok & 15) + 4
        if tok & 15 == 15:
            while True:
                b = src[i]
                i += 1
                m += b
                if b != 255:
                    break
        for _ in range(m):
            out.append(out[-off])
    return bytes(out)


# ---- The map ----

def simplify(points, tol):
    """Douglas-Peucker on a closed ring."""
    if len(points) < 4:
        return points
    keep = [False] * len(points)
    keep[0] = keep[-1] = True
    stack = [(0, len(points) - 1)]
    while stack:
        a, b = stack.pop()
        ax, ay = points[a]
        bx, by = points[b]
        dx, dy = bx - ax, by - ay
        norm = math.hypot(dx, dy) or 1e-9
        best, at = -1.0, -1
        for k in range(a + 1, b):
            px, py = points[k]
            d = abs(dy * (px - ax) - dx * (py - ay)) / norm if (dx or dy) else math.hypot(px - ax, py - ay)
            if d > best:
                best, at = d, k
        if best > tol:
            keep[at] = True
            stack.append((a, at))
            stack.append((at, b))
    return [p for p, k in zip(points, keep) if k]


def inside(x, y, ring):
    c = False
    j = len(ring) - 1
    for i in range(len(ring)):
        xi, yi = ring[i]
        xj, yj = ring[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi:
            c = not c
        j = i
    return c


def load_features(path):
    feats = []
    for f in json.load(gzip.open(path))['features']:
        p, g = f['properties'], f['geometry']
        if g is None or p.get('ADMIN') == 'Antarctica':
            continue
        polys = g['coordinates'] if g['type'] == 'MultiPolygon' else [g['coordinates']]
        rings = []
        for poly in polys:  # outer rings only
            ring = [(x, y) for x, y in poly[0]]
            # A ring across the 180 degree line (Russia, Fiji) jumps from +180 to -180: shift its
            # western points by 360 so it stays one shape instead of a band around the world.
            if any(abs(b[0] - a[0]) > 180 for a, b in zip(ring, ring[1:])):
                ring = [(x + 360 if x < 0 else x, y) for x, y in ring]
            rings.append(ring)
        names = {str(p.get(k, '')).lower() for k in ('ADMIN', 'NAME', 'NAME_LONG', 'SOVEREIGNT', 'GEOUNIT', 'FORMAL_EN')}
        feats.append({'rings': rings, 'names': names, 'label': (p.get('LABEL_X'), p.get('LABEL_Y'))})
    return feats


def main():
    src, geo, out = sys.argv[1], sys.argv[2], sys.argv[3]
    per = int(sys.argv[4]) if len(sys.argv) > 4 else 5
    stations = json.load(open(src, encoding='utf-8'))
    feats = load_features(geo)

    by_country, where = {}, {}
    for i, s in enumerate(stations):
        key = (s.get('region'), s.get('country'))
        if s.get('lat') is not None:
            where.setdefault(key, []).append((s['lon'], s['lat']))
        url = s.get('url', '')
        if not (url.startswith('http://') or url.startswith('https://')) or score(url) < 0:
            continue
        name = ''.join(ch if 32 <= ord(ch) < 127 else '?' for ch in s['name']).strip()
        if not name or len(url) > 250 or s.get('region') not in REGIONS:
            continue
        by_country.setdefault(key, []).append((-score(url), i, name[:48], url))
    countries = sorted(by_country, key=lambda k: (REGIONS.index(k[0]), k[1]))

    # Each country: its outline (by name, else the one around the middle of its stations) and a dot.
    links = []
    for region, country in countries:
        pts = where.get((region, country), [])
        mid = (statistics.median(p[0] for p in pts), statistics.median(p[1] for p in pts)) if pts else (0.0, 0.0)
        fid = next((k for k, f in enumerate(feats) if country.lower() in f['names']), -1)
        if fid < 0 and pts:
            fid = next((k for k, f in enumerate(feats) if any(inside(mid[0], mid[1], r) for r in f['rings'])), -1)
        dot = feats[fid]['label'] if fid >= 0 and feats[fid]['label'][0] is not None else mid
        links.append((fid, dot))

    blob = bytearray()

    def add(text):
        off = len(blob)
        blob.extend(text.encode('ascii', 'replace') + b'\0')
        return off

    country_rows, station_rows = [], []
    for ci, (region, country) in enumerate(countries):
        picks = sorted(by_country[(region, country)])[:per]
        first = len(station_rows)
        for _, _, name, url in picks:
            station_rows.append((add(name), add(url), ci))
        fid, (lon, lat) = links[ci]
        country_rows.append((add(country), REGIONS.index(region), first, len(station_rows) - first,
                             fid if fid >= 0 else 255, round(lon * 10), round(lat * 10)))
    text_size = len(blob)

    rings = []
    for fid, f in enumerate(feats):
        for r in f['rings']:
            r = simplify(r, TOLERANCE)
            if len(r) >= 4:
                rings.append((fid, r))
    m = bytearray(struct.pack('<H', len(rings)))
    points = 0
    for fid, r in rings:
        q = [(round(x * 10), round(y * 10)) for x, y in r]
        m.extend(struct.pack('<BHhh', fid, len(q), q[0][0], q[0][1]))
        for (x0, y0), (x1, y1) in zip(q, q[1:]):
            dx, dy = x1 - x0, y1 - y0
            if -127 <= dx <= 127 and -127 <= dy <= 127:
                m.extend(struct.pack('<bb', dx, dy))
            else:
                m.extend(struct.pack('<bhh', -128, dx, dy))
        points += len(q)
    blob.extend(m)
    packed = lz_compress(bytes(blob))
    assert lz_decompress(packed) == bytes(blob)

    with open(out, 'w', newline='\n') as f:
        f.write('/* Generated by tools/make-radio-stations.py from stations.json and Natural Earth; do not edit. */\n')
        f.write('#include "radio.h"\n\n')
        f.write(f'const int radio_region_count = {len(REGIONS)};\n')
        f.write('const char radio_region_names[][16] = {' + ', '.join(f'"{SHORT.get(r, r)}"' for r in REGIONS) + '};\n')
        f.write(f'const int radio_country_count = {len(country_rows)};\n')
        f.write(f'const int radio_station_count = {len(station_rows)};\n')
        f.write(f'const int radio_feature_count = {len(feats)};\n')
        f.write(f'const uint32_t radio_blob_size = {len(blob)}, radio_text_size = {text_size}, radio_packed_size = {len(packed)};\n')
        f.write('const radio_country_t radio_countries[] = {\n')
        for row in country_rows:
            f.write('    {%d, %d, %d, %d, %d, %d, %d},\n' % row)
        f.write('};\nconst radio_station_t radio_stations[] = {\n')
        for name, url, ci in station_rows:
            f.write(f'    {{{name}, {url}, {ci}}},\n')
        f.write('};\nconst uint8_t radio_packed[] = {\n')
        for i in range(0, len(packed), 20):
            f.write('    ' + ', '.join(str(b) for b in packed[i:i + 20]) + ',\n')
        f.write('};\n')
    linked = sum(1 for r in country_rows if r[4] != 255)
    print(f'{len(country_rows)} countries ({linked} with an outline), {len(station_rows)} stations; '
          f'text {text_size} + map {len(m)} ({len(rings)} rings, {points} points) = {len(blob)} bytes, '
          f'packed {len(packed)}')


if __name__ == '__main__':
    main()
