# watch.sh SECONDS [LEAST]: as root. Follows the DAC while an app plays: each opening with its format, each time it ran dry (its
# count of frames starts again), and the least its buffer held. Reads only. Ends 10 s after one that ran for LEAST s (30) has closed.
card=$(grep -E '^ *[0-9]+ .*USB-Audio' /proc/asound/cards | head -1 | sed 's/^ *\([0-9]*\).*/\1/'); P=/proc/asound/card$card/pcm0p/sub0
[ -n "$card" ] || { echo "no USB DAC"; exit 1; }
end=$(($(date +%s) + ${1:-600})); least=${2:-30}; open=0; long=0; closed=0; echo "$(date +%T) watching card $card"
finish() { echo "$(date +%T) closed after $(($(date +%s) - began)) s: ran dry $n times, least in the buffer $low frames"; }
while [ "$(date +%s)" -lt "$end" ]; do
    s=; d=; w=0
    while read -r a b c; do case "$a" in appl_ptr) w=${b#:}; [ -n "$w" ] || w=$c;; delay) d=${b#:}; [ -n "$d" ] || d=$c;; state:) s=$b;; esac; done < $P/status 2>/dev/null
    if [ -z "$s" ]; then
        [ $open = 0 ] || { finish; open=0; closed=$(date +%s); [ $((closed - began)) -lt "$least" ] || long=1; }
        [ $long = 0 ] || [ $(($(date +%s) - closed)) -lt 10 ] || break
        [ -e /proc/asound/card$card ] || { echo "$(date +%T) the DAC is gone"; break; }
        sleep 0.3; continue
    fi
    # Fewer frames written than before: it ran dry, or it is another opening, whose format or buffer differs.
    if [ $open = 1 ] && [ "$w" -lt "$last" ]; then
        if [ "$(grep -E 'format|rate|buffer' $P/hw_params 2>/dev/null | tr '\n' ' ')" = "$how" ]; then n=$((n+1)); echo "$(date +%T) started again"
        else finish; open=0
        fi
    fi
    last=$w
    if [ $open = 0 ]; then
        how=$(grep -E 'format|rate|buffer' $P/hw_params 2>/dev/null | tr '\n' ' ')
        open=1; n=0; low=99999; began=$(date +%s); echo "$(date +%T) open: $how"
    fi
    [ "$s" != RUNNING ] || [ -z "$d" ] || [ "$d" -ge $low ] || low=$d
    sleep 0.05
done
[ $open = 0 ] || finish
echo "volume: $(media volume --stream 3 --get </dev/null | grep 'volume is')"; grep '"kind":"usb-' /data/adb/modules/firetv_passthrough/dts.log | tail -5
