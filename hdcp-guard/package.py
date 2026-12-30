#!/usr/bin/env python3
"""Package the HDCP helper as a Magisk module of its own. Run build-kernel.sh first."""
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(ROOT))
import build

FILES = ('module.prop', 'customize.sh', 'service.sh', 'action.sh', 'firmware.sh', 'hdcp-guard.sh', 'hdcp_guard.ko',
         'hdmi-audio.dex', 'hdmi-audio.sha256', 'README.md', 'build-kernel.sh', 'build-hdmi-audio.sh', 'package.py',
         'src/hdcp_guard.c', 'src/Makefile', 'src/HdmiAudio.java')

def main():
    # The kernel helper is not in git, so its build leaves the hashes of what it used and made.
    for manifest in (HERE/'hdmi-audio.sha256', ROOT/'.build/hdcp-guard-kernel.sha256'):
        for line in manifest.read_text().splitlines():
            digest, name = line.split()
            build.require_hash((HERE/name).read_bytes(), digest, name)
    stage = build.stage_files(['LICENSE'], 'hdcp-guard')
    # The same license text, without the SPDX note that names another helper's "or later" terms.
    gpl = (ROOT/'licenses/FEL-GPL-2.0-or-later.txt').read_bytes().split(b'License-Text:', 1)[1].lstrip()
    (stage/'GPL-2.0.txt').write_bytes(gpl)
    (stage/'src').mkdir()
    for name in FILES:
        shutil.copyfile(HERE/name, stage/name)
    build.write_manifest(stage)
    properties = dict(line.split('=', 1) for line in (HERE/'module.prop').read_text().splitlines())
    build.archive(stage, f"firetv-hdcp-guard-v{properties['version'].removesuffix('-experimental')}.zip")

if __name__ == '__main__':
    main()
