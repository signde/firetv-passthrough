#!/usr/bin/env python3
"""Compares a recording made with record.sh with the film: which pictures were not shown, and which stayed on too long.

    python3 pictures.py FILM.mkv RECORDING.txt

Needs ffprobe. The film has to be VC-1 Advanced Profile, progressive, at a fixed frame rate, in MKV."""
from collections import Counter
import re
import subprocess
import sys

SKIPPED_SIZE = 200  # bytes; a skipped picture says "show the last one again" and has nothing else


def picture_type(data):
    """The type in the header of a picture in a progressive sequence: P, B, I, BI or S (skipped)."""
    start = data.find(b'\0\0\1\x0d')
    if start < 0 or start + 4 >= len(data):
        return '?'
    bits = f'{data[start + 4]:08b}'
    return next(name for prefix, name in (('0', 'P'), ('10', 'B'), ('110', 'I'), ('1110', 'BI'), ('1111', 'S'))
                if bits.startswith(prefix))


def read_film(film, seconds):
    """(type, size) of each picture in file order, and the time of one picture in ns."""
    probe = ['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-of', 'csv=p=0']
    rate = subprocess.run([*probe, '-show_entries', 'stream=codec_name,r_frame_rate', film], check=True,
                          capture_output=True, text=True).stdout.strip().split(',')
    if rate[0] != 'vc1':
        sys.exit('The film is not VC-1.')
    number, per = map(int, rate[1].split('/'))
    packets = subprocess.run([*probe, '-read_intervals', f'%+{seconds}', '-show_entries', 'packet=size,pos', film],
                             check=True, capture_output=True, text=True).stdout.split()
    pictures = []
    with open(film, 'rb') as file:
        for packet in packets:
            size, position = map(int, packet.split(',')[:2])
            file.seek(position)
            pictures.append((picture_type(file.read(400)), size))
    return pictures, per * 1e9 / number


def places(pictures):
    """Which picture belongs at each place on screen. A B picture is shown when it is decoded, every other picture when
    the next one that is not a B picture is decoded."""
    place, last = {}, None
    for number, (kind, _) in enumerate(pictures):
        if kind in ('B', 'BI'):
            place[number] = number
        else:
            if last is not None:
                place[number] = last
            last = number
    return place


def read_recording(lines):
    """The times at which pictures were shown (ns), and the player's last (position ms, at uptime ms)."""
    shown, position = set(), None
    for line in lines:
        found = re.search(r'state=3, position=(\d+).*updated=(\d+)', line)
        if found:
            position = int(found[1]), int(found[2])
        fields = line.split()
        if len(fields) == 3 and fields[0].isdigit() and 0 < int(fields[1]) < 1 << 62:
            shown.add(int(fields[1]))
    return sorted(shown), position


def compare(pictures, picture_ns, shown, position):
    """(first place, number of places, missing skipped pictures, other missing ones by place, refreshes per picture)"""
    place = places(pictures)
    skipped = {at for at, number in place.items() if pictures[number][1] < SKIPPED_SIZE}
    film_ns = lambda time: (position[0] - position[1]) * 1e6 + time
    # Only what came after the last start, pause or skip, which is when the player reported its position.
    shown = [time for time in shown if time >= position[1] * 1e6]
    index = [round((time - shown[0]) / picture_ns) for time in shown]
    first, have = round(film_ns(shown[0]) / picture_ns), set(index)
    gaps = [at for at in range(index[-1] + 1) if at not in have]
    # The player's position is a few pictures off. The skipped pictures, which are never shown, tell by how many.
    offset = max(range(-12, 13), key=lambda by: (sum(at + first + by in skipped for at in gaps) -
                                                3 * sum(at + first + by in skipped for at in index), -abs(by)))
    first += offset
    missing = [at + first for at in gaps]
    held = Counter(b - a for a, b in zip(index, index[1:]))
    return first, index[-1] + 1, sum(at in skipped for at in missing), [at for at in missing if at not in skipped], held


def main():
    film, recording = sys.argv[1:3]
    with open(recording) as file:
        shown, position = read_recording(file)
    if len(shown) < 2 or not position:
        sys.exit('The recording has no pictures.')
    end = (position[0] + shown[-1] / 1e6 - position[1]) / 1000
    pictures, picture_ns = read_film(film, int(end) + 10)
    first, count, skipped, missing, held = compare(pictures, picture_ns, shown, position)
    seconds = lambda at: f'{at * picture_ns / 1e9:.2f} s'
    print(f'film {seconds(first)} to {seconds(first + count)}: {sum(held.values()) + 1} pictures shown')
    print(f'not shown: {skipped} skipped pictures (right), {len(missing)} others')
    print('picture times each one stayed on:', dict(sorted(held.items())))
    groups = []
    for at in missing:
        if groups and at - groups[-1][-1] <= 2:
            groups[-1].append(at)
        else:
            groups.append([at])
    place = places(pictures)
    for group in groups:
        print(f'  {seconds(group[0])}: {len(group)} missing,',
              ', '.join('{} of {} bytes'.format(*pictures[place[at]]) for at in group if at in place))


if __name__ == '__main__':
    main()
