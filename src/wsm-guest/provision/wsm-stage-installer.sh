#!/bin/sh
# Runs in Tahoe Recovery. A failed package/copy must never be treated as a staged installer.
set -eu
target=${1:?target volume}
package=${2:-/Volumes/Installer/InstallAssistant.pkg}
[ -d "$target" ] && [ -f "$package" ] || { echo 'Missing target volume or installer package' >&2; exit 1; }
size=$(stat -f %z "$package")
[ "$size" -gt 0 ] || exit 1
marker="$target/Applications/.wsm-install-assistant-incomplete"
app=
find_app() {
    app=
    for a in "$target"/Applications/Install\ macOS*.app; do
        if [ -x "$a/Contents/Resources/startosinstall" ]; then app=$a; fi
    done
}
complete() {
    [ -n "$app" ] && [ -f "$app/Contents/SharedSupport/SharedSupport.dmg" ] &&
        [ "$(stat -f %z "$app/Contents/SharedSupport/SharedSupport.dmg")" = "$size" ]
}
find_app
if [ ! -e "$marker" ] && complete; then echo 'Verified existing installer; reusing it'; exit 0; fi
mkdir -p "$target/Applications"
touch "$marker"
link="${target}Applications"
created=0
temporary=
cleanup() {
    [ -z "$temporary" ] || rm -f "$temporary"
    [ "$created" = 0 ] || rm -f "$link"
}
trap cleanup 0
trap 'exit 1' 1 2 15
if [ -e "$link" ] || [ -L "$link" ]; then
    [ -L "$link" ] && [ "$(readlink "$link")" = "$target/Applications" ] || {
        echo 'An existing installer support path cannot safely be replaced' >&2; exit 1;
    }
else
    ln -s "$target/Applications" "$link"
    created=1
fi
CM_BUILD=CM_BUILD installer -pkg "$package" -target "$target"
find_app
[ -n "$app" ] || { echo 'The package did not create a usable Install macOS app' >&2; exit 1; }
if ! complete; then
    shared="$app/Contents/SharedSupport"
    mkdir -p "$shared"
    temporary="$shared/SharedSupport.dmg.wsm-part"
    cp "$package" "$temporary"
    [ "$(stat -f %z "$temporary")" = "$size" ] || { echo 'Installer copy is incomplete' >&2; exit 1; }
    mv -f "$temporary" "$shared/SharedSupport.dmg"
    temporary=
fi
chmod -R 755 "$app"
complete || { echo 'Staged installer verification failed' >&2; exit 1; }
rm -f "$marker"
echo 'Installer app and full SharedSupport image verified'
