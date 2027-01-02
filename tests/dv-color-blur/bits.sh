#!/system/bin/sh
# Trial on a rooted Cube 3 with a Dolby Vision display at 2160p24: what do the unlabelled bits of the Dolby block do to the colour?
# Plays the repeated dv-p81.mkv from Jellyfin in Wholphin and changes ONE bit at a time through the driver's own debug switches:
#   dolby_vision_flags + 0x800   the driver leaves the Dolby registers alone meanwhile
#   dv_reg "wv ADDRESS VALUE"    one Dolby register (0x1000000 = core 1, 0x8000000 = core 3)
# After every capture the value and the flag go back, and the driver writes everything afresh with the next picture.
# The picture on the display can be wrong for a few seconds at a time. Nothing lasting is changed.
# Needs ../dv-black/capture.sh next to it.
#   sh bits.sh core1|core3 PACKAGE ITEM_ID      (as root, about a minute each)          DRY=1: only print
part=${1:-}; P=${2:-}; ID=${3:-}; D=/sys/class/amdolby_vision/dv_reg; F=/sys/module/aml_media/parameters/dolby_vision_flags
case $part:$P:$ID in core1:?*:?*|core3:?*:?*) ;; *) echo "usage: bits.sh core1|core3 PACKAGE ITEM_ID"; exit 1;; esac
cd "$(dirname "$0")" || exit 1
N=0; HELD=""; USUAL=""
if [ -n "$DRY" ]; then
  f0=536870917; st() { echo 3; }; mode() { echo 2160p24hz; }; faults() { echo 0; }; flag() { echo "  flag $1"; }; wv() { echo "  wv $1 $2"; }; key() { :; }; nap() { :; }; shot() { echo "  capture $1"; }
  rd() { case $1 in 1000001) echo 0x00000074;; 10000f8) echo 0x0000000a;; 8000001) echo 0x00000005;; 80000f1) echo 0x00000001;; *) echo 0x00000000;; esac; }
  play() { echo "  play"; }
else
  [ -w $D ] && [ -w $F ] || { echo "no debug switches here"; exit 1; }
  f0=$(cat $F)
  st() { dumpsys media_session | grep -A12 "$P" | grep -oE "PlaybackState \{state=[0-9]+" | head -1 | grep -oE "[0-9]+$"; }
  mode() { cat /sys/class/display/mode; }
  faults() { dmesg | sed "1,/bits-start-$$/d" | grep -cE 'Oops: |Unable to handle| BUG: '; }
  flag() { echo $1 > $F; }
  wv() { echo "wv $1 $2" > $D; }
  key() { input keyevent $1; }
  nap() { sleep $1; }
  shot() { sh ./capture.sh $1 dv | tail -1; }
  rd() { N=$((N+1)); echo "bits-$$-$1-$N" > /dev/kmsg; echo "rv $1" > $D; dmesg | sed "1,/bits-$$-$1-$N/d" | grep -F "reg[0x" | tail -1 | grep -oE "=0x[0-9a-f]+" | cut -c2-; }
  play() { am start -a com.github.damontecres.wholphin.PLAYBACK -n $P/com.github.damontecres.wholphin.MainActivity --es itemId $ID --el position 3000 >/dev/null 2>&1
    n=0; while [ $n -lt 25 ]; do sleep 1; n=$((n+1)); [ "$(st)" = 3 ] && break; done; sleep 6; }
  [ "$(dumpsys media_session | grep -c 'state=3')" = 0 ] || { echo "something is playing"; exit 1; }
  echo "bits-start-$$" > /dev/kmsg
fi
[ $((f0 & 0x800)) = 0 ] || { echo "flags $f0 are not the usual ones, nothing done"; exit 1; }
set_() { # register, value. The cores take their own registers between "2 = 1" and "3 = 1", the same order as the driver's.
  case $1 in
  1000001) wv 1000004 4; wv 1000002 1; wv $1 $2; wv $1 $2; wv 1000003 1;;
  8000001) wv 8000005 7; wv 8000004 4; wv 8000004 2; wv 8000002 1; wv $1 $2; wv $1 $2; wv 8000003 1;;
  *) wv $1 $2;; esac; }
back() { [ -z "$HELD" ] || set_ $HELD $USUAL; HELD=""; flag $f0; }
trap 'back; key 4; echo "set back: flags $f0, kernel faults $(faults)"' EXIT; trap 'exit 1' HUP INT TERM
fine() { [ "$(st)" = 3 ] || { echo "not playing any more"; exit 1; }; [ "$(faults)" = 0 ] || { echo "kernel fault, stopped"; exit 1; }; case $(mode) in 2160p24*) ;; *) echo "output is $(mode), stopped"; exit 1;; esac; }
hex() { printf %x $1; }
one() { # name, register, bits to turn over
  fine; u=$(rd $2); case $u in 0x*) ;; *) echo "$1: not read"; return;; esac
  u=$(hex $u); w=$(hex $((0x$u ^ 0x$3))); flag $((f0 | 0x800)); nap 0.3; HELD=$2; USUAL=$u; set_ $2 $w; nap 0.4
  echo "$1: register $2, $u -> $w, reads $(rd $2)"; shot $part-$1; back; nap 0.5; }
usual() { fine; echo "usual"; shot $part-$1; }
key 224; play; fine
a=$(rd 1000001); b=$(rd 10000f8); c=$(rd 8000001); d=$(rd 80000f1)
echo "core 1: mode $a, input $b, on $(rd 10000f3); core 3: mode $c, on $d, 5th $(rd 80000f6), 6th $(rd 80000f7), diag $(rd 80000f8)"
for x in $a $b $c $d; do case $x in 0x????????) ;; *) echo "registers not readable, nothing done"; exit 1;; esac; done
[ $((a & 0x70)) = 112 ] && [ $((b)) = 10 ] && [ $((d & 1)) = 1 ] || { echo "not the usual values, nothing done"; exit 1; }
usual usual1
flag $((f0 | 0x800)); nap 0.5; echo "driver held, nothing changed"; shot $part-held; back; nap 0.5
if [ $part = core1 ]; then
  one mode-02-control 1000001 2          # known: no conversion to IPT. Shows that the method works
  for x in 10 20 40 80 100 200; do one mode-$x 1000001 $x; done
  usual usual2
  for x in 1 2 4 8 10; do one input-$x 10000f8 $x; done
else
  for x in 8 10 20 40; do one mode-$x 8000001 $x; done
  usual usual2
  for x in 1 2 4 8; do one ctrl5-$x 80000f6 $x; done
  for x in 10 40; do one diag-$x 80000f8 $x; done
fi
usual usual3
