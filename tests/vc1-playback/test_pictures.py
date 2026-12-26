#!/usr/bin/env python3
"""Tests pictures.py with a made-up film and recordings of it."""
import unittest

import pictures

PICTURE = 1001e9 / 24000
FILM = [('I', 90000)] + [('B', 9000), ('P', 40000)] * 60 + [('B', 1500), ('S', 5)] * 20 + [('B', 9000), ('P', 40000)] * 60


def recording(lost=(), start=1000, position=4):
    """The lines record.sh writes: the film's place 1 is shown at [start] ms; the position is some pictures off."""
    place = pictures.places(FILM)
    times = [round(start * 1e6 + (at - 1) * PICTURE) for at, number in sorted(place.items())
             if FILM[number][1] >= pictures.SKIPPED_SIZE and at not in lost]
    return ([f'# state={{state=3, position={round(position * PICTURE / 1e6)}, speed=1.0, updated={start}'] +
            [f'0 {time} {time}' for time in times] + ['41708332', f'0 {(1 << 63) - 1} 0'])


class Pictures(unittest.TestCase):
    def compare(self, **options):
        return pictures.compare(FILM, PICTURE, *pictures.read_recording(recording(**options)))

    def test_types(self):
        for value, kind in ((0x00, 'P'), (0x7F, 'P'), (0x80, 'B'), (0xC0, 'I'), (0xE0, 'BI'), (0xF2, 'S')):
            self.assertEqual(pictures.picture_type(bytes((0, 0, 1, 0x0E, 9, 0, 0, 1, 0x0D, value))), kind)
        self.assertEqual(pictures.picture_type(b'\0\0\1\x0f'), '?')

    def test_places(self):
        # I P B B P B P: the reference pictures move to the place of the next one
        film = [(kind, 1000) for kind in ('I', 'P', 'B', 'B', 'P', 'B', 'P')]
        self.assertEqual(pictures.places(film), {1: 0, 2: 2, 3: 3, 4: 1, 5: 5, 6: 4})

    def test_only_skipped_pictures_missing(self):
        first, _, skipped, missing, held = self.compare()
        self.assertEqual((first, skipped, missing, set(held)), (1, 20, [], {1, 2}))

    def test_finds_a_pause(self):
        lost = [31, 32, 33, 34]
        _, _, skipped, missing, held = self.compare(lost=lost)
        self.assertEqual((skipped, missing, held[5]), (20, lost, 1))

    def test_leaves_out_what_came_before_a_skip(self):
        # Shown before the player reported its position, at no fixed distance to what follows
        shown, position = pictures.read_recording(recording(lost=[50]))
        earlier = [round(shown[0] - 5e9 + number * PICTURE * 2.4) for number in range(40)]
        first, count, _, missing, _ = pictures.compare(FILM, PICTURE, sorted(earlier + shown), position)
        self.assertEqual((first, missing), (1, [50]))
        self.assertEqual(count, max(pictures.places(FILM)))

    def test_finds_every_second_picture_missing(self):
        lost = [at for at in range(10, 100) if at % 2]
        self.assertEqual(self.compare(lost=lost)[3], lost)


if __name__ == '__main__':
    unittest.main()
