#!/bin/sh
# Exercise the actual control logic against a temporary driver tree.
set -eu
# Android accepts -i without a backup extension. BSD sed needs an explicit one.
if [ "$(uname -s)" = Darwin ]; then
    sed() { command sed -i '' "$2" "$3"; }
fi
root=$(cd "$(dirname "$0")/../modules/main" && pwd)
MODDIR=$(mktemp -d)
trap 'rm -rf "$MODDIR"' EXIT
cp "$root/config.sh" "$MODDIR/"
. "$root/scripts/picture.sh"
. "$MODDIR/config.sh"
pq_params=$MODDIR
pq_user=$MODDIR/user
pq_debug=$MODDIR/debug
echo Y > "$pq_params/dnr_en"
echo 0 > "$pq_params/nr2_en"
for suffix in en dis; do
    for op in dejaggy dering derec pk; do
        echo "echo sr0_${op}_$suffix > control"
    done
done > "$pq_user"
printf 'echo sr lcti_en > debug\necho sr lcti_dis > debug\n' > "$pq_debug"
verify_video_device() { [ "$supported" = yes ]; }
supported=no
pq_init
for key in $pq_options; do
    [ "$(pq_status "$key")" = unavailable ]
    if pq_change "$key" 1; then exit 1; fi
done
supported=yes
pq_init
# A clean boot should leave even nonstandard driver values untouched.
echo N > "$pq_params/dnr_en"
echo 1 > "$pq_params/nr2_en"
pq_boot
[ "$(cat "$pq_params/dnr_en" "$pq_params/nr2_en")" = "$(printf 'N\n1')" ]
[ "$(wc -l < "$pq_user")" -eq 8 ]
echo Y > "$pq_params/dnr_en"
echo 0 > "$pq_params/nr2_en"
if pq_apply ENABLE_TEMPORAL_NR 2 || pq_apply UNKNOWN 1; then exit 1; fi
for key in $pq_options; do pq_change "$key" 1; done
. "$MODDIR/config.sh"
for key in $pq_options; do [ "$(pq_saved "$key")" = 1 ]; done
[ "$(pq_status DISABLE_DEBLOCKING)" = 1 ]
[ "$(pq_status ENABLE_TEMPORAL_NR)" = 1 ]
[ "$(cat "$pq_user")" = sr0_derec_dis ]
[ "$(cat "$pq_debug")" = "sr lcti_en" ]
echo Y > "$pq_params/dnr_en"
echo 0 > "$pq_params/nr2_en"
pq_boot
[ "$(pq_status DISABLE_DEBLOCKING)" = 1 ]
[ "$(pq_status ENABLE_TEMPORAL_NR)" = 1 ]
for key in $pq_options; do pq_change "$key" 0; done
. "$MODDIR/config.sh"
[ "$(pq_status DISABLE_DEBLOCKING)" = 0 ]
[ "$(pq_status ENABLE_TEMPORAL_NR)" = 0 ]
[ "$(cat "$pq_user")" = sr0_derec_en ]
[ "$(cat "$pq_debug")" = "sr lcti_dis" ]
[ "$ENABLE_FEL" = 1 ]
cmp "$MODDIR/config.sh" "$root/config.sh"
pq_help='echo sr0_dejaggy_en > control'
if pq_available DISABLE_EDGE_SMOOTHING || pq_available ENABLE_SHARPENING; then exit 1; fi
echo 'PASS: picture defaults, capability checks, overrides, boot and reset'
