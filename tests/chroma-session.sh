#!/system/bin/sh
# Run as root on an idle test Cube with both picture options enabled.
set -eu
[ "$(id -u)" = 0 ]
[ -c /dev/ftav_chroma ]
[ "$(stat -c %u:%g:%a /dev/ftav_chroma)" = 0:0:222 ]
ls -Z /dev/ftav_chroma | grep -q 'object_r:firetv_fel_device:s0'
[ -r /sys/kernel/debug/kprobes/list ]
p=/sys/module/ftav_chroma/parameters
[ "$(cat $p/session)" = 0 ]
[ "$(cat $p/options)" = 3 ]
[ "$(cat /sys/module/aml_media/parameters/dim_cfg)" = 0 ]
for invalid in '\001' '\001\007\000\000\000\017\160\010' '\001\002\006\000\000\017\160\010' '\001\002\002\000\200\007\070\004' '\001\002\010\000\000\017\160\010' '\001\002\002\001\000\017\160\010'; do
 if printf "$invalid" > /dev/ftav_chroma 2>/dev/null; then exit 2; fi
 [ "$(cat $p/session)" = 0 ]
done
echo 'Rejected malformed/HD/conflicting requests'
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
