#!/bin/bash
set -euo pipefail
export PATH="/usr/bin:$PATH"
export MSYS=winsymlinks:lnk
script=$(realpath "$1")
base=$(mktemp -d /tmp/wsm-installer-tests.XXXXXXXX)
cleanup() {
    case "$base" in /tmp/wsm-installer-tests.*) rm -rf -- "$base";; *) exit 1;; esac
}
trap cleanup EXIT
mkdir -p "$base/mock"
export PATH="$base/mock:$PATH"
export TEST_ROOT="$base"
cat > "$base/mock/stat" <<'MOCK'
#!/bin/sh
[ "$1" = -f ] && [ "$2" = %z ] || exit 90
wc -c < "$3" | tr -d ' '
MOCK
cat > "$base/mock/installer" <<'MOCK'
#!/bin/sh
echo called >> "$TEST_ROOT/calls"
target=$4
case "$2" in "$target/.wsm-InstallAssistant.pkg") ;; *) echo 'Package must be staged on target APFS first' >&2; exit 91;; esac
cmp "$2" "$TEST_ROOT/Install Assistant.pkg" || exit 92
app="$target/Applications/Install macOS Tahoe.app"
mkdir -p "$app/Contents/Resources" "$app/Contents/SharedSupport"
printf '#!/bin/sh\nexit 0\n' > "$app/Contents/Resources/startosinstall"
chmod +x "$app/Contents/Resources/startosinstall"
if [ "${FAIL_PACKAGE:-0}" = 1 ]; then exit 7; fi
MOCK
cat > "$base/mock/cp" <<'MOCK'
#!/bin/sh
[ "${1:-}" != -c ] || shift
[ ! -e "$TEST_ROOT/legacy-pending" ] || { echo 'Concurrent installer copy' >&2; exit 95; }
if [ "${FAIL_COPY:-0}" = 1 ]; then
    printf partial > "$2"
    exit 8
fi
/usr/bin/cp "$@"
MOCK
chmod +x "$base/mock/"*
cat > "$base/mock/ps" <<'MOCK'
#!/bin/sh
if [ "${WAIT_OLD_COPY:-0}" = 1 ] && [ ! -e "$TEST_ROOT/legacy-signaled" ]; then
    touch "$TEST_ROOT/legacy-signaled" "$TEST_ROOT/legacy-pending"
    printf '/bin/cp -fc %s/Install Assistant.pkg %s/Macintosh HDApplications/Install macOS Tahoe.app/Contents/SharedSupport/SharedSupport.dmg\n' "$TEST_ROOT" "$TEST_ROOT"
else
    rm -f "$TEST_ROOT/legacy-pending"
fi
exit 0
MOCK
cat > "$base/mock/sleep" <<'MOCK'
#!/bin/sh
echo waited >> "$TEST_ROOT/waited"
MOCK
chmod +x "$base/mock/ps" "$base/mock/sleep"
target="$base/Macintosh HD"
package="$base/Install Assistant.pkg"
mkdir -p "$target"
printf 'complete test package contents' > "$package"
app="$target/Applications/Install macOS Tahoe.app"
support="$app/Contents/SharedSupport/SharedSupport.dmg"
marker="$target/Applications/.wsm-install-assistant-incomplete"
sh "$script" "$target" "$package"
cmp "$package" "$support"
[ ! -e "$marker" ]
[ ! -e "${target}Applications" ]
sh "$script" "$target" "$package"
[ "$(wc -l < "$base/calls")" = 1 ]
# A truncated previous copy must be repaired, even with a valid executable.
printf short > "$support"
WAIT_OLD_COPY=1 sh "$script" "$target" "$package"
test "$(cat "$base/waited")" = waited
cmp "$package" "$support"
[ "$(wc -l < "$base/calls")" = 2 ]
# A package failure cannot be hidden by its partially created executable.
touch "$marker"
if FAIL_PACKAGE=1 sh "$script" "$target" "$package"; then echo 'FAIL: package error ignored'; exit 1; fi
[ -e "$marker" ]
[ ! -e "${target}Applications" ]
# Retry must rerun the package while its incomplete marker remains.
sh "$script" "$target" "$package"
[ "$(wc -l < "$base/calls")" = 4 ]
[ ! -e "$marker" ]
printf short > "$support"
if FAIL_COPY=1 sh "$script" "$target" "$package"; then echo 'FAIL: copy error ignored'; exit 1; fi
[ -e "$marker" ]
[ ! -e "$support.wsm-part" ]
[ "$(cat "$support")" = short ]
sh "$script" "$target" "$package"
cmp "$package" "$support"
[ ! -e "$marker" ]
echo 'PASS: complete reuse, truncated repair, package failure, interrupted copy and retry'
