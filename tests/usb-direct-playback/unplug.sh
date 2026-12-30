# unplug.sh: as root, reads only. Up to $1 seconds (540): notes when the DAC goes and comes back, where music goes, what the remote was
# told, the volume, the services and the player, each time one of them changes. Ends 40 s after the DAC is back.
card=$(grep -E '^ *[0-9]+ .*USB-Audio' /proc/asound/cards | head -1 | sed 's/^ *\([0-9]*\).*/\1/')
[ -n "$card" ] || { echo "no USB DAC"; exit 1; }
last=; back=0; gone=0; end=$(($(date +%s) + ${1:-540})); log=/data/local/tmp/usb-direct/unplug-log.txt
logcat -v time -b main -b system -b crash -T 1 > $log 2>/dev/null & l=$!
while [ "$(date +%s)" -lt "$end" ]; do
    if grep -q USB-Audio /proc/asound/cards; then dac=in; else dac=out; fi
    m=$(dumpsys audio </dev/null | sed -n '/^- STREAM_MUSIC:/,/^- STREAM_ALARM:/p')
    st=$(cat /proc/asound/card$card/pcm0p/sub0/status 2>/dev/null | sed -n 's/^state: //p')
    hw=$(sed -n -e 's/^rate: \([0-9]*\).*/\1 Hz/p' -e 's/^buffer_size: /buffer /p' /proc/asound/card$card/pcm0p/sub0/hw_params 2>/dev/null | tr '\n' ' ')
    usb=$(sed -n 's/.*, \([a-z]*\) speed : USB Audio.*/\1 speed/p' /proc/asound/card$card/stream0 2>/dev/null)
    now="DAC $dac $usb; music to $(echo "$m" | sed -n 's/^ *Devices: *//p'); DAC volume $(echo "$m" | sed -n 's/.*(usb_headset): \([0-9]*\).*/\1/p'); remote told $(settings get secure hearing_aid_connected </dev/null); DAC stream ${st:-none} $hw; playing $(dumpsys media_session </dev/null | grep -c 'PlaybackState {state=3'); services $(pidof audioserver) $(pidof system_server) $(ps -A -o PID,NAME | grep 'audio@' | tr -s ' ' | sed 's/^ //' | cut -d' ' -f1 | tr '\n' ' ')"
    [ "$now" = "$last" ] || echo "$(date +%T) $now"; last=$now
    [ $dac = in ] || gone=1
    if [ $gone = 1 ] && [ $dac = in ]; then [ $back != 0 ] || back=$(date +%s); [ $(($(date +%s) - back)) -lt 40 ] || break; else back=0; fi
    sleep 0.5
done
kill $l; echo "== errors"; grep -E " F/| E/|avc: denied|Watchdog|died" $log | grep -i -E "audio|alsa|usb|crash|fatal|died" | cut -c1-200 | tail -40
