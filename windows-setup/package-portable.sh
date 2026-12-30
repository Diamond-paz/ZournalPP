#!/bin/bash
set -euo pipefail

# Portable Windows packaging script for Zournal (no NSIS required).
# Usage: package-portable.sh [<build folder>]
# A path with spaces arrives in pieces if the caller loses the quotes. The first piece would be another folder, and
# <build folder>/dist is deleted below, so do nothing unless this really is a build folder.
if [ $# -gt 1 ]; then
    echo "Expected one build folder, but got $#: $*" >&2
    echo "Put a path that contains spaces in quotes, or go to the repository and use: package-portable.sh build" >&2
    exit 1
fi
build_dir="$(cd "${1:-.}" && pwd)"
if [ ! -f "$build_dir/CMakeCache.txt" ] || [ ! -f "$build_dir/xournalpp.exe" ]; then
    echo "Not a folder in which Zournal++ was built: $build_dir" >&2
    exit 1
fi

setup_dir="$build_dir/dist"
prefix=${MSYSTEM_PREFIX:-/ucrt64}
echo "Packaging portable Zournal into $setup_dir (prefix=$prefix)"

rm -rf "$setup_dir"
mkdir -p "$setup_dir/bin" "$setup_dir/lib" "$setup_dir/share"

echo "Installing CMake targets & resources..."
(cd "$build_dir" && cmake --install . --prefix "$setup_dir")

# Provide Zournal++.exe (primary) and zournal.exe alias alongside xournalpp.exe
if [ -f "$setup_dir/bin/xournalpp.exe" ]; then
    cp "$setup_dir/bin/xournalpp.exe" "$setup_dir/bin/Zournal++.exe"
    cp "$setup_dir/bin/xournalpp.exe" "$setup_dir/bin/zournal.exe"
fi

# Bundle Zournal++ logo PNG & ICO into share/xournalpp/ui/pixmaps/
mkdir -p "$setup_dir/share/xournalpp/ui/pixmaps"
if [ -f "$build_dir/src/win32/xournalpp.ico" ]; then
    cp "$build_dir/src/win32/xournalpp.ico" "$setup_dir/share/xournalpp/ui/pixmaps/zournalpp.ico"
fi
repo_root="$(cd "$build_dir/.."; pwd)"
if [ -f "$repo_root/ui/pixmaps/zournalpp-logo.png" ]; then
    cp "$repo_root/ui/pixmaps/zournalpp-logo.png" "$setup_dir/share/xournalpp/ui/pixmaps/zournalpp-logo.png"
fi

echo "Copying runtime DLL dependencies..."
ldd "$build_dir/xournalpp.exe" | grep -o "${prefix}.*\.dll" | sort -u | while read -r dll; do
    cp -u "$dll" "$setup_dir/bin/"
done
ldd "$build_dir/xournalpp.exe" | grep -Eo 'lib(ssl|crypto)[^\.]*\.dll' | sort -u | while read -r dll; do
    [ -f "${prefix}/bin/${dll}" ] && cp -u "${prefix}/bin/${dll}" "$setup_dir/bin/"
done

echo "Copying gdk-pixbuf loaders & dependencies..."
cp -r "$prefix/lib/gdk-pixbuf-2.0" "$setup_dir/lib/"
find "$prefix/lib/gdk-pixbuf-2.0" -type f -name "*.dll" -exec strings {} \; | grep "^lib.*\.dll$" | grep -v "libpixbufloader" | sort -u | while read -r dll; do
    [ -f "$prefix/bin/$dll" ] && cp -u "$prefix/bin/$dll" "$setup_dir/bin/"
done

echo "Copying GTK / GLib / Poppler / GtkSourceView / Fontconfig / QPDF runtime assets..."
cp -r "$prefix/share/icons" "$setup_dir/share/"
cp -r "$prefix/share/glib-2.0" "$setup_dir/share/"
# GTK opens every cursor file of the Adwaita theme during the program start and then replaces those below by the cursors
# of Windows (see default_cursors in gdk/win32/gdkcursor-win32.c), so they only cost time.
for cursor in col-resize crosshair default e-resize ew-resize help n-resize ne-resize nesw-resize not-allowed ns-resize \
              nw-resize nwse-resize pointer progress row-resize s-resize se-resize sw-resize text w-resize wait; do
    rm -f "$setup_dir/share/icons/Adwaita/cursors/$cursor".{cur,ani}
done
[ -d "$prefix/share/poppler" ] && cp -r "$prefix/share/poppler" "$setup_dir/share/"
[ -d "$prefix/share/gtksourceview-4" ] && cp -r "$prefix/share/gtksourceview-4" "$setup_dir/share/"
if [ -d "$prefix/etc/fonts" ]; then
    mkdir -p "$setup_dir/etc"
    cp -r "$prefix/etc/fonts" "$setup_dir/etc/"
fi

for helper in gspawn-win64-helper.exe gspawn-win64-helper-console.exe gdbus.exe; do
    [ -f "$prefix/bin/$helper" ] && cp -u "$prefix/bin/$helper" "$setup_dir/bin/"
done

for qpdf_dll in "$prefix"/bin/libqpdf*.dll; do
    [ -f "$qpdf_dll" ] && cp -u "$qpdf_dll" "$setup_dir/bin/"
done

# Ensure toolbar.ini and pagetemplates.ini exist under share/xournalpp/ui/
if [ -f "$build_dir/resources-templates/toolbar.ini" ] && [ ! -f "$setup_dir/share/xournalpp/ui/toolbar.ini" ]; then
    cp "$build_dir/resources-templates/toolbar.ini" "$setup_dir/share/xournalpp/ui/toolbar.ini"
fi
if [ -f "$build_dir/resources-templates/pagetemplates.ini" ] && [ ! -f "$setup_dir/share/xournalpp/ui/pagetemplates.ini" ]; then
    cp "$build_dir/resources-templates/pagetemplates.ini" "$setup_dir/share/xournalpp/ui/pagetemplates.ini"
fi

echo "Portable Zournal packaged successfully at $setup_dir"
