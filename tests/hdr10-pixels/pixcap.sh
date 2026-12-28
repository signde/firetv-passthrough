#!/system/bin/sh
# Reads single pixels at the end of the HDMI transmitter's colour stage (VP_CMS_CSC1_PIXCAP_OUT), behind every place where the driver
# cuts bits, while HDR10 Black Level Test 2 plays. Cube 3, root, the driver's own debug commands.   sh pixcap.sh OUT_FILE
G=/sys/class/amhdmitx/amhdmitx0/debug; out=$1
case $(cat /sys/class/amhdmitx/amhdmitx0/hdmi_hdr_status) in HDR10*) ;; *) echo "HDR10 is not playing"; exit 1;; esac
wr(){ echo "wh$1 $2" > $G; }
px=-1; ln=-1
cap(){ # PIXEL LINE
  [ $1 = $px ] || { px=$1; wr dd4 $(printf %x $((px&255))); wr dd5 $(printf %x $((px>>8))); }
  [ $2 = $ln ] || { ln=$2; wr dd6 $(printf %x $((ln&255))); wr dd7 $(printf %x $((ln>>8))); }
  wr dd1 1; sleep 0.055
  for r in dd1 dd8 dd9 dda ddb ddc ddd; do echo rh$r > $G; done
}
cat /dev/kmsg > $out & k=$!
sleep 0.3; echo "pixcap start signal=$(cat /sys/class/amhdmitx/amhdmitx0/hdmi_hdr_status) mode=$(cat /sys/class/display/mode) active=$(cat /sys/module/ftav_hdr10/parameters/active)" > /dev/kmsg
for l in 64 136 208; do i=0; while [ $i -lt 40 ]; do cap $((i*96+48)) $l; i=$((i+1)); done; done       # every patch, one pixel
for d in "1 64" "2 65" "3 66"; do set -- $d; i=0; while [ $i -lt 40 ]; do cap $((i*96+48+$1)) $2; i=$((i+1)); done; done  # neighbours, codes 64 to 103
for y in 60 61 62 63; do x=0; while [ $x -lt 16 ]; do cap $((96+40+x)) $y; x=$((x+1)); done; done      # 16 x 4 pixels of the code 65 patch
i=0; while [ $i -lt 24 ]; do cap 144 64; i=$((i+1)); done                                              # one pixel, 24 times
i=0; while [ $i -lt 40 ]; do cap $((i*96+49)) 208; i=$((i+1)); done                                  # coloured patches, odd pixel
echo "pixcap end signal=$(cat /sys/class/amhdmitx/amhdmitx0/hdmi_hdr_status) mode=$(cat /sys/class/display/mode) active=$(cat /sys/module/ftav_hdr10/parameters/active)" > /dev/kmsg; sleep 0.3
kill $k; for r in dd4 dd5 dd6 dd7; do wr $r 0; done; chmod 644 $out
