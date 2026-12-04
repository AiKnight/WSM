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
# Older builds can leave Apple's copy running after PackageKit has returned an
# error. Wait for that exact source/destination before inspecting or reusing it;
# never start a second writer or kill unrelated package work.
if [ -n "$app" ]; then
    legacy_copy="/bin/cp -fc $package ${target}Applications/${app##*/}/Contents/SharedSupport/SharedSupport.dmg"
    direct_copy="/bin/cp -fc $package $app/Contents/SharedSupport/SharedSupport.dmg"
    waited=0
    while ps -axww -o command= | grep -Fqx -e "$legacy_copy" -e "$direct_copy"; do
        [ "$waited" -lt 7200 ] || { echo 'The earlier installer copy is still running; its data is preserved' >&2; exit 1; }
        [ "$waited" -ne 0 ] || echo 'Waiting for the previous Apple installer copy; keeping its progress'
        sleep 5
        waited=$((waited+5))
    done
fi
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
# Apple's postinstall uses cp -fc to place the package in SharedSupport. Copying
# directly from Recovery's other volume can exceed PackageKit's script deadline,
# which reports failure while its orphaned copy continues. Stage on the target
# APFS volume first, outside PackageKit, so postinstall can use a fast APFS clone.
local_package="$target/.wsm-InstallAssistant.pkg"
if [ ! -f "$local_package" ] || [ "$(stat -f %z "$local_package")" != "$size" ]; then
    temporary="$local_package.wsm-part"
    if complete; then
        # Preserve a completed copy from an earlier PackageKit timeout.
        cp -c "$app/Contents/SharedSupport/SharedSupport.dmg" "$temporary"
    else
        echo 'Preparing a local installer copy before running the Apple package'
        cp "$package" "$temporary"
    fi
    [ "$(stat -f %z "$temporary")" = "$size" ] || { echo 'Local installer copy is incomplete' >&2; exit 1; }
    mv -f "$temporary" "$local_package"
    temporary=
fi
CM_BUILD=CM_BUILD installer -pkg "$local_package" -target "$target"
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
rm -f "$local_package"
echo 'Installer app and full SharedSupport image verified'
