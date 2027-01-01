#!/usr/bin/env python3
"""Prevent packaging stale generated video payloads."""
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
STAMP = ROOT/'modules/main/video/build-inputs.json'
PAYLOADS = [f'modules/main/video/fel/{profile}/dvfel.ko' for profile in ('ps7702', 'ps7711', 'ps7712', 'ps7713', 'ps7714_5503', 'ps7714_5506', 'ps7714_5507', 'ps7715', 'ps7717', 'ps7717_5746', 'ps7718')]
PAYLOADS += [path.replace('/fel/', '/chroma/').replace('dvfel.ko', 'ftav_chroma.ko') for path in PAYLOADS]
PAYLOADS += [f'modules/main/video/mvc3d/{profile}/mvc3d.ko' for profile in ('ps7718',)]
PAYLOADS += [f'modules/main/video/hchroma/{profile}/ftav_hchroma.ko' for profile in ('ps7718',)]
PAYLOADS += [f'modules/main/video/dvdcolor/{profile}/ftav_dvdcolor.ko' for profile in ('ps7718',)]
PAYLOADS += [f'modules/main/video/hdr10/{profile}/ftav_hdr10.ko' for profile in ('ps7718',)]
PAYLOADS += [f'modules/main/video/av1/{profile}/ftav_av1.ko' for profile in ('ps7718',)]
PAYLOADS += [f'modules/main/video/dvblack/{profile}/ftav_dvblack.ko' for profile in ('ps7718',)]
PAYLOADS += [f'modules/main/video/dvlevels/{profile}/ftav_dvlevels.ko' for profile in ('ps7718',)]

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def current():
    paths = [ROOT/'tools/build-video.sh', ROOT/'tools/video-build-inputs.py']
    for directory in ('src/fel', 'src/mvc3d', 'src/chroma', 'src/hchroma', 'src/dvdcolor', 'src/hdr10', 'src/av1', 'src/dvblack', 'src/dvlevels'):
        for p in (ROOT/directory).rglob('*'):
            if not p.is_file() or 'node_modules' in p.parts or p.name == 'guard-local.ts':
                continue
            if p.name in ('Makefile', 'package.json', 'package-lock.json') or p.suffix in ('.h', '.c', '.java', '.ts') and not p.name.endswith('.mod.c'):
                paths.append(p)
    paths += [ROOT/p for p in PAYLOADS]
    return {str(p.relative_to(ROOT)): digest(p) for p in sorted(paths)}

if __name__ == '__main__':
    values = current()
    if sys.argv[1:] == ['record']:
        STAMP.write_text(json.dumps(values, sort_keys=True, indent=2)+'\n')
        print('Recorded video source/payload hashes')
    elif sys.argv[1:] == ['check']:
        if not STAMP.is_file() or json.loads(STAMP.read_text()) != values:
            raise SystemExit('Video sources/payloads changed: run tools/build-video.sh before packaging')
        print('Verified video source/payload hashes')
    else:
        raise SystemExit('Usage: tools/video-build-inputs.py record|check')
