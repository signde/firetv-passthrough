#!/system/bin/sh
# record.sh NAME MODE: as root, on a Cube 3 where Direct USB DAC output is on and has a DAC. Plays the test tracks and records
# what the DAC gets, to /data/local/tmp/usb-direct/NAME. The volume goes to full on the way and back at the end. MODE:
#   on     volume control: a track at several volumes, and changes while it plays (about 40 s)
#   long   volume control: the changes, and a longer track at full volume (about 50 s)
#   high   volume control: 88.2, 176.4 and 192 kHz at full volume and 192 kHz at 12, whether the DAC ran dry, and 192 kHz
#          with a DAC that refuses it, which has to go through the mixer (about 60 s)
#   small  volume control: 32-bit tracks for a DAC that has 16-bit only, and one that has 24-bit packed too, also at 192 kHz;
#          and what such a DAC doesn't get, which has to go through the mixer (about 60 s)
#   usb11  volume control: a DAC that is in USB 1.1 mode, with 16-bit at 44.1 and 48 kHz only (about 35 s)
#   line   line output: the tracks while the volume is turned down, and whether it goes back up (about 25 s)
D=/data/local/tmp/usb-direct; O=$D/$1; C=/data/vendor/amzn_audio; M=/data/adb/modules/firetv_passthrough
[ -n "$2" ] && [ ! -e "$O" ] || { echo "record.sh NAME MODE, with a new name"; exit 2; }
. $M/scripts/usb-direct.sh
usb_direct_active || { echo "direct USB output is not on"; exit 1; }
[ -f /dev/firetv_dtshd/usb-guard ] && [ "$(getprop highresaudio.enable)" = 1 ] || { echo "the audio runtime is not ready"; exit 1; }
if usb_line_output; then mode=line; else mode=on; fi
case "$2 $mode" in
"line line"|"on on"|"long on"|"high on"|"small on"|"usb11 on") ;;
*) echo "volume control is '$mode' since the last start"; exit 1 ;;
esac
card=$(grep -E '^ *[0-9]+ .*USB-Audio' /proc/asound/cards | head -1 | sed 's/^ *\([0-9]*\).*/\1/')
[ -n "$card" ] || { echo "no USB DAC"; exit 1; }
if dumpsys media_session | grep -q 'state=PlaybackState {state=3'; then echo "something is playing, not testing"; exit 1; fi
get() { media volume --stream 3 --get 2>/dev/null </dev/null | sed -n 's/.*volume is \([0-9]*\) in.*/\1/p'; }
set_to() { media volume --stream 3 --set "$1" >/dev/null 2>&1 </dev/null; echo "set $1, now $(get)" >> "$O/plays.txt"; }
mkdir -p "$O"; : > "$O/plays.txt"; rm -f $C/usb_cap.*
inj=; before=$(get)
restore() {
    [ -z "$inj" ] || kill $inj 2>/dev/null
    rm -f $C/usb_norate $C/usb_noformat
    [ "$mode" = line ] || media volume --stream 3 --set "$before" >/dev/null 2>&1 </dev/null
    echo "volume $(get), before the run $before"
}
trap restore EXIT
trap 'exit 1' HUP INT TERM
{ date; cat /proc/asound/card"$card"/stream0; grep -n usb_device "$USB_POLICY"; echo "limit lifted: $(getprop audio.safemedia.bypass)"
  echo "volume $before"; ls -l $M/usb-volume; tail -40 $M/dts.log; } > "$O/before.txt" 2>&1
pid=$(pidof fireos.hardware.audio@2.0-service)
setsid $M/bin/frida-inject -p "$pid" -s $D/record.js -R qjs </dev/null > "$O/inject.log" 2>&1 &
inj=$!
i=0; while [ $i -lt 20 ] && ! grep -q -E 'attached|error' $C/usb_cap.log 2>/dev/null; do sleep 0.5; i=$((i+1)); done
grep -q attached $C/usb_cap.log || { echo "recorder did not start"; exit 1; }
play() {  # LABEL FILE RATE BITS [THE DAC'S FORMAT]
    echo "== $2 $1${5:+ $5}" >> "$O/plays.txt"; $D/usbplay $D/"$2" "$3" "$4" 2 >> "$O/plays.txt" 2>&1; sleep 1
}
changes() {  # the command for the volume takes most of a second itself
    play change b44.s32 44100 32 & p=$!; sleep 0.3
    for v in 10 30; do media volume --stream 3 --set $v >/dev/null 2>&1 </dev/null; done; wait $p
}
case "$2" in
on)
    for v in 4 12 20 29 30; do set_to $v; play $v b44.s32 44100 32; done
    set_to 20; play 20 a48.s24 48000 24; set_to 30; play 30 a48.s24 48000 24
    changes ;;
long) set_to 30; changes; play 30 c44.s32 44100 32 ;;
high)
    sh $D/watch.sh 90 99 > "$O/watch.txt" 2>&1 & w=$!
    set_to 30; play 30 a88.s32 88200 32; play 30 a176.s32 176400 32; play 30 a192.s32 192000 32
    set_to 12; play 12 a192.s32 192000 32
    : > $C/usb_norate; chmod 644 $C/usb_norate; play mixer a192.s32 192000 32; rm $C/usb_norate; kill $w; cat "$O/watch.txt" ;;
small)
    without() { echo "$*" > $C/usb_noformat; chmod 644 $C/usb_noformat; }
    sh $D/watch.sh 90 99 > "$O/watch.txt" 2>&1 & w=$!
    without 1 3 4; set_to 30; play 30 n44.s32 44100 32 s16; play mixer a48.s24 48000 24
    set_to 12; play 12 n44.s32 44100 32 s16
    without 1 3; play 12 b44.s32 44100 32 s24
    set_to 30; play 30 m44.s32 44100 32 s24; play 30 b44.s32 44100 32 s24; play 30 a192.s32 192000 32 s24
    : > $C/usb_norate; chmod 644 $C/usb_norate; play mixer m44.s32 44100 32; rm $C/usb_norate
    rm $C/usb_noformat; play 30 b44.s32 44100 32; kill $w; cat "$O/watch.txt" ;;
usb11)
    grep -q ' full speed ' /proc/asound/card"$card"/stream0 || { echo "the DAC is not in USB 1.1 mode"; exit 1; }
    sh $D/watch.sh 90 99 > "$O/watch.txt" 2>&1 & w=$!
    set_to 30; play 30 n44.s32 44100 32 s16; play 30 n48.s32 48000 32 s16; play mixer a192.s32 192000 32
    set_to 12; play 12 n44.s32 44100 32 s16; kill $w; cat "$O/watch.txt" ;;
line)
    play 30 b44.s32 44100 32; play 30 a48.s24 48000 24
    for v in 10 25 0; do set_to $v; sleep 2; echo "2 s later: $(get)" >> "$O/plays.txt"; done
    play 30 b44.s32 44100 32 & p=$!; sleep 1.5; set_to 10; sleep 1; set_to 1; wait $p; sleep 1
    echo "2 s later: $(get)" >> "$O/plays.txt" ;;
esac
kill $inj; sleep 1; inj=
tail -40 $M/dts.log > "$O/after.txt"
logcat -d -b events -v time -s volume_changed | tail -30 > "$O/volume-events.txt"
cp $C/usb_cap.* "$O/"; rm -f $C/usb_cap.*; chmod -R a+r "$O"
echo "audio service still pid $(pidof fireos.hardware.audio@2.0-service) (was $pid)"; cat "$O/plays.txt" "$O/usb_cap.log"
