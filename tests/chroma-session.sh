#!/system/bin/sh
# Run as root on an idle test Cube with color position and the 4K bypass enabled; the 1080p bypass and the color noise
# filter's may be on too.
set -eu
[ "$(id -u)" = 0 ]
[ -c /dev/ftav_chroma ]
[ "$(stat -c %u:%g:%a /dev/ftav_chroma)" = 0:0:222 ]
ls -Z /dev/ftav_chroma | grep -q 'object_r:firetv_fel_device:s0'
[ -r /sys/kernel/debug/kprobes/list ]
p=/sys/module/ftav_chroma/parameters
[ "$(cat $p/session)" = 0 ]
options=$(cat $p/options)
case "$options" in 3|11|19|27) ;; *) exit 1 ;; esac
[ "$(cat /sys/module/aml_media/parameters/dim_cfg)" = 0 ]
for invalid in '\001' '\001\007\000\000\000\017\160\010' '\001\002\006\000\000\017\160\010' '\001\002\002\000\200\007\070\004' '\001\000\002\000\000\005\320\002' '\001\000\000\000\200\007\070\004' '\001\002\010\000\000\017\160\010' '\001\002\002\001\000\017\160\010' '\001\377\002\000\000\000\070\004'; do
 if printf "$invalid" > /dev/ftav_chroma 2>/dev/null; then exit 2; fi
 [ "$(cat $p/session)" = 0 ]
done
echo 'Rejected malformed/conflicting requests'
# 1080p: taken only with its own option, and then only the deinterlacer decision is hooked.
hd() { printf '\001\377\002\000\200\007\070\004'; }
if [ $((options & 8)) != 0 ]; then
 (
 exec 7>/dev/ftav_chroma
 hd >&7
 [ "$(cat "$p/session")" != 0 ]
 grep -F 'dim_polic_is_bypass+0x18c' /sys/kernel/debug/kprobes/list | grep -qv DISABLED || exit 7
 if grep -qE 'vd1_set_dcu\+0x4bc' /sys/kernel/debug/kprobes/list; then exit 7; fi
 )
 echo '1080p request passed'
elif hd >/dev/ftav_chroma 2>/dev/null; then exit 7
else echo '1080p request refused'
fi
[ "$(cat "$p/session")" = 0 ]
# The color noise filter: hooked only if its option is on, and never for 1080p.
if printf '\001\377\022\000\200\007\070\004' >/dev/ftav_chroma 2>/dev/null; then exit 8; fi
(
exec 7>/dev/ftav_chroma
printf '\001\002\022\000\000\017\160\010' >&7
if [ $((options & 16)) != 0 ]; then
 for site in 'am_set_regmap+0x48' 'cm_latch_process+0x34'; do
    grep -F "$site" /sys/kernel/debug/kprobes/list | grep -qv DISABLED || exit 8
 done
elif grep -qE 'am_set_regmap|cm_latch_process' /sys/kernel/debug/kprobes/list; then exit 8
fi
)
[ "$(cat "$p/session")" = 0 ]
if grep -qE 'am_set_regmap|cm_latch_process' /sys/kernel/debug/kprobes/list; then exit 8; fi
echo 'Color noise filter request passed'
for i in 1 2 3; do
 (
 exec 7>/dev/ftav_chroma
 printf '\001\002\002\000\000\017\160\010' >&7
 current=$(cat "$p/session")
 [ "$current" != 0 ]
 if printf '\001\002\004\000\000\017\160\010' >/dev/ftav_chroma 2>/dev/null; then exit 3; fi
 [ "$(cat "$p/session")" = "$current" ]
 for site in 'vd1_set_dcu+0x4bc' 'dim_polic_is_bypass+0x18c'; do
    grep -F "$site" /sys/kernel/debug/kprobes/list | grep -qv DISABLED || exit 5
 done
 )
 [ "$(cat "$p/session")" = 0 ]
 if grep -qE 'vd1_set_dcu\+0x4bc|dim_polic_is_bypass\+0x18c' /sys/kernel/debug/kprobes/list; then exit 4; fi
done
echo 'Exclusive owner, rearm and teardown passed'

# Start with a fresh five-second budget, then check that release and
# recovery work even when the start limit is reached.
sleep 6
request() { printf '\001\002\002\000\000\017\160\010' >/dev/ftav_chroma; }
for i in 1 2 3 4 5 6 7 8 9 10; do request; done
if request 2>/dev/null; then exit 6; fi
[ "$(cat "$p/session")" = 0 ]
sleep 6
request
[ "$(cat "$p/session")" = 0 ]
echo 'Session start limit and recovery passed'
