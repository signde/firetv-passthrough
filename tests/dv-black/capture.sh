#!/system/bin/sh
# Copies the top of the picture as it leaves the Cube 3's video processing (the "vdin1" capture block in the chip) while one of
# the test videos plays. Works on Fire OS and on CoreELEC. Run as root on the Cube:
#   sh capture.sh NAME dv|hdr10|sdr
# The output has to be 2160p, or 1080p for the videos of ../hd-deinterlacer (sdr). hdr10 needs ftav_vdinraw-ps7718.ko next to this script (built from vdinraw/).
# Capture the SDR file first after a start-up: that puts the capture block's own HDR converter in its "leave as is" state.
# Changes nothing lasting: everything set here is set back, and a reboot clears the rest.
name=${1:-}; kind=${2:-}
case $name:$kind in ?*:dv) bits=8;; ?*:hdr10|?*:sdr) bits=10;; *) echo "usage: capture.sh NAME dv|hdr10|sdr"; exit 1;; esac
here=$(cd "$(dirname "$0")" && pwd)
[ -d /data/local/tmp ] && out=/data/local/tmp/bl || out=/storage/bl
v=/sys/class/vdin/vdin1; dv=/sys/module/amdolby_vision/parameters; mods=/proc/modules
W=3840; H=2160; LINES=248   # 3840 x 248 x 4 bytes x 5 buffers = 19 MB of the 20 MB set aside for this block
[ -w $v/attr ] && [ -w $v/crop ] || { echo "no capture block here"; exit 1; }
mode=$(cat /sys/class/display/mode 2>/dev/null)
case $kind:$mode in
  *:*2160p*) ;;
  sdr:*1080p*) W=1920; H=1080; echo "1080p output: only for the 1080p picture test";;
  *) echo "the output is $mode, not 2160p"; exit 1;;
esac
[ "$(cat $v/crop)" = "hs_offset 0, he_offset 0, vs_offset 0, ve_offset 0" ] || { echo "crop is already set: $(cat $v/crop)"; exit 1; }
raw=""   # what keeps the capture from converting HDR10 to SDR
if [ $kind = hdr10 ]; then
  case $(uname -r) in
    5.4.*) raw=module; [ -f "$here/ftav_vdinraw-ps7718.ko" ] || { echo "ftav_vdinraw-ps7718.ko is missing"; exit 1; };;
    *) raw=command;;
  esac
fi
done_=0
finish() {
  [ $done_ = 1 ] && return; done_=1
  echo v4l2stop > $v/attr; echo "0 0 0 0" > $v/crop; echo "color_depth 0" > $v/attr
  case $raw in module) grep -q "^ftav_vdinraw " $mods && rmmod ftav_vdinraw;; command) echo "vdin1_bypass_hdr 0" > $v/attr;; esac
}
trap finish EXIT INT TERM
kept=""
case $raw in
  module) insmod "$here/ftav_vdinraw-ps7718.ko" || { raw=""; echo "the helper did not load"; done_=1; exit 1; };;
  command) echo "vdin1_bypass_hdr 1" > $v/attr;;
esac
mkdir -p $out; bin=$out/$name.bin; rm -f $bin
echo "color_depth $bits" > $v/attr
echo "0 0 0 $((H - LINES))" > $v/crop
echo "v4l2start viu_wb0_vpp $W $H 24 2 2" > $v/attr
sleep 1
echo "capture $bin 1" > $v/attr
echo state > $v/attr
[ "$raw" = module ] && kept=$(cat /sys/module/ftav_vdinraw/parameters/kept)
finish
{ echo "kind $kind, $bits bits, mode $mode, kernel $(uname -r), HDR conversion stopped by: ${raw:-nothing needed} $kept"
  for p in dolby_vision_flags dolby_vision_mode dolby_vision_ll_policy dolby_vision_src_format dolby_vision_on dolby_vision_graphics_priority dolby_vision_enable; do
    echo "$p $(cat $dv/$p 2>/dev/null)"; done
  echo "hdmi: $(cat /sys/class/amhdmitx/amhdmitx0/attr 2>/dev/null) $(cat /sys/class/amhdmitx/amhdmitx0/hdmi_hdr_status 2>/dev/null)"
  for p in enabled luma off1 off2 done active; do [ -r /sys/module/ftav_dvblack/parameters/$p ] && echo "ftav_dvblack.$p $(cat /sys/module/ftav_dvblack/parameters/$p)"; done
  dmesg | grep -i -E "vdin|viuin|tvin" | tail -80; } > $out/$name.txt
size=$(stat -c %s $bin 2>/dev/null || echo 0)
echo "$name: $size bytes ($((size / LINES)) per line)"
[ "$raw" = module ] && [ "$kept" = 0 ] && echo "note: the capture did not see an HDR signal"
[ "$size" -gt 0 ]
