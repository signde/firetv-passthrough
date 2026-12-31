#!/system/bin/sh
# The Cube 3's HDMI input with a USB DAC (ENABLE_HDMI_INPUT_48K=1). Fire OS lists the HDMI input and the microphone of a
# Bluetooth headset as one kind of input, with the rates 8000, 16000 and 48000. Android's TV input service compares those
# with the rate it has for the output, and takes the first one if that isn't there. With a USB DAC it often isn't: Android's
# mixer runs at up to 96000, and with direct USB output Android has the DAC's lowest rate, 44100. The HDMI input is then
# opened at 8000 Hz, and most of its sound is lost.
#
# "start" runs before the audio service. It puts a changed copy of Fire OS's audio list over the original. In the copy the
# HDMI input has an entry of its own with 48000 only, the rate it delivers, and Android converts that for the output. The
# entry of the headset's microphone stays as it is. The change is gone after a reboot.
#   hdmi-input-rate.sh MODULE start    apply it
#   hdmi-input-rate.sh MODULE status   print 1 (applied), 0 (not), failed, or unavailable (not for this Fire OS build)
MODDIR=$1
policy=/vendor/etc/audio_policy_configuration.xml
# The Fire OS builds this was tested on, separated by spaces, and their list before and after the change.
builds="PS7718.5826N"
stock=6e3042d245228a1f6792c33f91fb8027c2f30991613fa5968116fabf8337657d
changed=901efdf4cb6de32b640462fb2e5c702b4524bda9f663a7406e300be355b1f863
failed=$MODDIR/hdmi-input-rate.failed
digest() { set -- $(sha256sum "$1" 2>/dev/null); echo "$1"; }

if [ "$2" = status ]; then
    case "$(digest "$policy")" in
        "$changed") echo 1; exit 0 ;;
        "$stock") ;;
        *) echo unavailable; exit 0 ;;
    esac
    case " $builds " in
        *" $(getprop ro.build.display.id) "*) if [ -e "$failed" ]; then echo failed; else echo 0; fi ;;
        *) echo unavailable ;;
    esac
    exit 0
fi
[ "$2" = start ] || exit 2

copy=
mounted=
give_up() {
    [ -z "$mounted" ] || umount "$policy"
    [ -z "$copy" ] || rm -f "$copy"
    echo "$*" > "$failed"
    log -t FireTVAV "Could not set the HDMI input to 48 kHz: $*"
    exit 1
}
rm -f "$failed"
case " $builds " in *" $(getprop ro.build.display.id) "*) ;; *) give_up "not tested on this Fire OS build" ;; esac
[ "$(digest "$policy")" = "$stock" ] || give_up "unfamiliar audio list"
# The audio service reads the list once, when it starts.
[ -z "$(getprop init.svc.audioserver)" ] || give_up "the audio service is running already"
copy=$(mktemp /dev/firetv-av-input.XXXXXX) || give_up "no space"
profile='<profile name="" format="AUDIO_FORMAT_PCM_16_BIT" samplingRates="48000" channelMasks="AUDIO_CHANNEL_IN_STEREO"/>'
port="<mixPort name=\"hdmi_input\" role=\"sink\" maxActiveCount=\"0\">$profile</mixPort>"
route='<route type="mix" sink="hdmi_input" sources="HDMI-In,HDMI-Arc-In"/>'
sed -e "s|<mixPort name=\"primary_input\"|$port&|" \
    -e "s|sources=\"BT-SCO-Headset-In,HDMI-In,HDMI-Arc-In\"/>|sources=\"BT-SCO-Headset-In\"/>$route|" "$policy" > "$copy"
[ "$(digest "$copy")" = "$changed" ] || give_up "the changed list is not as expected"
chmod 0644 "$copy" && chcon u:object_r:vendor_configs_file:s0 "$copy" || give_up "file permissions"
mount -o bind "$copy" "$policy" || give_up "replacing the audio list"
mounted=1
[ "$(digest "$policy")" = "$changed" ] || give_up "the audio list did not change"
rm -f "$copy"
