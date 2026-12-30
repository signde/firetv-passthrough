#!/bin/sh
# Build with Android SDK 34 and JDK 17. Keep signing credentials outside the checkout.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
app=$root/settings-app
sdk=${ANDROID_HOME:?Set ANDROID_HOME}
bt=$sdk/build-tools/34.0.0
api=$sdk/platforms/android-34/android.jar
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/classes" "$stage/dex"
"$bt/aapt2" compile --dir "$app/res" -o "$stage/res.zip"
"$bt/aapt2" link -o "$stage/base.apk" -I "$api" --manifest "$app/AndroidManifest.xml" "$stage/res.zip"
javac --release 8 -classpath "$api" -d "$stage/classes" "$app"/src/net/signde/firetvav/*.java
(cd "$stage/classes" && jar cf "$stage/classes.jar" .)
"$bt/d8" --min-api 28 --lib "$api" --output "$stage/dex" "$stage/classes.jar"
(cd "$stage/dex" && zip -q -X "$stage/base.apk" classes.dex)
"$bt/zipalign" -f 4 "$stage/base.apk" "$stage/aligned.apk"
"$bt/apksigner" sign --ks "${FTAV_KEYSTORE:?Set FTAV_KEYSTORE}" --ks-key-alias "${FTAV_KEY_ALIAS:?Set FTAV_KEY_ALIAS}" --ks-pass "file:${FTAV_PASSWORD_FILE:?Set FTAV_PASSWORD_FILE}" --v4-signing-enabled false --out "$stage/signed.apk" "$stage/aligned.apk"
"$bt/apksigner" verify "$stage/signed.apk"
cp "$stage/signed.apk" "$root/modules/main/bin/FireTVAV.apk"
(cd "$root" && shasum -a 256 modules/main/bin/FireTVAV.apk settings-app/AndroidManifest.xml settings-app/src/net/signde/firetvav/*.java settings-app/res/drawable-nodpi/*.png tools/build-settings.sh > settings-app/build.sha256)
