#!/usr/bin/env bash
# Package the configured native Linux build; do not install to a system prefix.
set -euo pipefail

if [[ $# != 3 ]]; then
    echo "Usage: $0 <configured Release build dir> <new output dir> <Qt kit prefix>" >&2
    exit 2
fi
build_dir="$(realpath -e -- "$1")"
out_dir="$(realpath -m -- "$2")"
qt_prefix="$(realpath -e -- "$3")"
[[ ! -e "$out_dir" && ! -L "$out_dir" ]] || {
    echo "Refusing to overwrite the output path: $out_dir" >&2; exit 2;
}

qtpaths="$qt_prefix/bin/qtpaths"
if [[ ! -x "$qtpaths" ]]; then qtpaths="$qt_prefix/bin/qtpaths6"; fi
[[ -x "$qtpaths" ]] || { echo "No qtpaths in the supplied Qt kit." >&2; exit 2; }
qt_lib="$(realpath -e -- "$("$qtpaths" --query QT_INSTALL_LIBS)")"
qt_plugins="$(realpath -e -- "$("$qtpaths" --query QT_INSTALL_PLUGINS)")"
[[ -f "$qt_plugins/platforms/libqxcb.so" && -f "$qt_plugins/sqldrivers/libqsqlite.so" ]] || {
    echo "Qt kit lacks XCB and/or SQLite plugins." >&2; exit 2;
}

mkdir -p -- "$(dirname -- "$out_dir")"
stage="$(mktemp -d -- "${out_dir}.tmp.XXXXXX")"
cleanup() { rm -rf -- "$stage"; }
trap cleanup EXIT
mkdir -p -- "$stage/lib" "$stage/plugins"
cmake --install "$build_dir" --prefix "$stage" --config Release
[[ -x "$stage/bin/ExpenseTracker" ]] || { echo "ExpenseTracker executable not installed." >&2; exit 1; }

# Only deploy selected plugins. Keep native platform packages, GL stack,
# glibc, OpenSSL and system libraries as documented host requirements.
for plugin in \
    platforms/libqxcb.so platforms/libqoffscreen.so platforms/libqminimal.so \
    sqldrivers/libqsqlite.so \
    tls/libqopensslbackend.so tls/libqcertonlybackend.so \
    imageformats/libqsvg.so iconengines/libqsvgicon.so; do
    if [[ -f "$qt_plugins/$plugin" ]]; then
        install -D -m 755 -- "$qt_plugins/$plugin" "$stage/plugins/$plugin"
    fi
done

# ldd's loader mode, for this freshly built executable and the trusted Qt kit.
# Collect versioned SONAME copies, not symlinks to files outside the distribution.
scan() {
    local deps name location line resolved
    if ! deps="$(env LC_ALL=C LD_LIBRARY_PATH="$qt_lib" ldd "$1" 2>&1)"; then
        printf 'Unable to inspect runtime dependencies of %s:\n%s\n' "$1" "$deps" >&2
        exit 1
    fi
    while IFS= read -r line; do
        # ldd can return success even when a shared-library version is missing.
        if [[ "$line" == *": version "* && "$line" == *" not found ("* ]]; then
            printf 'Incompatible runtime dependency: %s\n' "$line" >&2
            exit 1
        fi
        [[ "$line" == *" => "* ]] || continue
        name="${line%% => *}"
        name="${name##*[[:space:]]}"
        location="${line#* => }"
        location="${location% (0x*)}"
        if [[ "$location" == "not found" ]]; then
            echo "Unresolved runtime dependency $name for $1" >&2
            exit 1
        fi
        if [[ "$location" = "$qt_lib/"* ]]; then
            resolved="$(realpath -e -- "$location")"
            [[ -f "$stage/lib/$name" ]] || install -m 755 -- "$resolved" "$stage/lib/$name"
        fi
    done <<< "$deps"
}
scan "$stage/bin/ExpenseTracker"
while IFS= read -r -d '' plugin; do scan "$plugin"; done < <(find "$stage/plugins" -type f -print0)

# RPATH for the executable and isolated, relative paths for Qt plugins.
cat > "$stage/bin/qt.conf" <<'QTCONF'
[Paths]
Prefix=..
Libraries=lib
Plugins=plugins
QTCONF
cat > "$stage/ExpenseTracker" <<'LAUNCHER'
#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
unset QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH
export LD_LIBRARY_PATH="$root/lib"
exec "$root/bin/ExpenseTracker" "$@"
LAUNCHER
chmod 755 "$stage/ExpenseTracker"
chmod 755 "$stage"
mv -T --no-clobber -- "$stage" "$out_dir"
[[ ! -e "$stage" ]] || { echo "Output path appeared while packaging." >&2; exit 1; }
trap - EXIT
printf 'Portable Linux directory: %s\n' "$out_dir"
