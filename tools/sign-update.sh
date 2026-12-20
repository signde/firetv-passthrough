#!/bin/sh
set -eu
[ "$#" -eq 1 ] || { echo "Usage: sh tools/sign-update.sh NOTES.txt" >&2; exit 1; }
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
javac -d "$stage" settings-app/src/net/signde/firetvav/Release.java tools/SignUpdate.java
java -cp "$stage" SignUpdate "$1"
