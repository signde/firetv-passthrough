#!/system/bin/sh
# The only firmware the kernel helper was made for. It also checks the kernel's code itself.
supported_firmware() {
    [ "$(getprop ro.product.device)" = gazelle ] && [ "$(uname -r)" = 5.4.125-ab35 ] || return 1
    case "$(getprop ro.build.fingerprint)" in */PS7718.5826N/*) ;; *) return 1 ;; esac
}
