#!/system/bin/sh
# Records the Dolby Vision metadata of every picture as the driver gives it to the Cube 3's chip, while a Dolby Vision film plays.
# Loads the recorder (recorder/), waits, copies what it has and takes it out again. Changes nothing. Run as root on the Cube:
#   sh record.sh NAME [SECONDS]
name=${1:-}; seconds=${2:-20}
[ -n "$name" ] || { echo "usage: record.sh NAME [SECONDS]"; exit 1; }
recorder=$(cd "$(dirname "$0")" && pwd)/ftav_dvrec-ps7718.ko; out=/data/local/tmp/dvlevels
[ -f "$recorder" ] || { echo "$recorder is missing"; exit 1; }
case $(uname -r) in 5.4.*) ;; *) echo "only for PS7718"; exit 1;; esac
grep -q "^ftav_dvrec " /proc/modules && { echo "the recorder is already loaded"; exit 1; }
mkdir -p $out; insmod "$recorder" || exit 1
trap 'grep -q "^ftav_dvrec " /proc/modules && rmmod ftav_dvrec' EXIT INT TERM
sleep "$seconds"
cat /proc/ftav_dvrec > $out/$name.bin; chmod 644 $out/$name.bin
echo "$name: $(cat /sys/module/ftav_dvrec/parameters/count) pictures, $(cat /sys/class/amhdmitx/amhdmitx0/hdmi_hdr_status)"
