#!/system/bin/sh
# Runs on the Cube as root while a VC-1 film plays: records when each picture is shown, for $1 seconds. Reads only.
out=/data/local/tmp/ftav-vc1.txt
status() { cat /sys/class/vdec/vdec_status 2>/dev/null; }
status | grep -q amvdec_vc1 || { echo "No VC-1 film is playing on the Cube's decoder."; exit 1; }
layer=$(dumpsys SurfaceFlinger --list | grep '^SurfaceView' | head -n 1)
[ -n "$layer" ] || { echo "No video on screen."; exit 1; }
end=$(($(date +%s) + ${1:-60}))
: > "$out"
# SurfaceFlinger keeps the last 128 pictures, about 5 seconds.
while [ "$(date +%s)" -lt "$end" ]; do
    dumpsys media_session | grep -o 'PlaybackState {state=3.*updated=[0-9]*' | head -n 1 | sed 's/^/# /' >> "$out"
    dumpsys SurfaceFlinger --latency "$layer" >> "$out"
    sleep 3
done
echo "Recorded to $out"
# The length of a picture the decoder works with, in 1/96000 s: 4004 is right for 23.976 pictures per second.
status | grep -E 'frame dur|frame count|drop count'
