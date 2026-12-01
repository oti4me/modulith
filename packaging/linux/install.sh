#!/bin/sh
# Install Modulith and Modulith FX from this folder (the unpacked Linux download).
#
#   ./install.sh               for you only (no password needed)
#   sudo ./install.sh --system for every user on this computer
#   ./install.sh --uninstall   remove what the first form installed
#   sudo ./install.sh --system --uninstall
#
# For you only, it installs:
#   VST3 plugins     ~/.vst3
#   LV2 plugins      ~/.lv2
#   Standalone apps  ~/.local/bin/modulith and ~/.local/bin/modulith-fx
#   Menu entries     ~/.local/share/applications, with the icon in ~/.local/share/icons
# For every user: /usr/local/lib/vst3, /usr/local/lib/lv2, /usr/local/bin and
# /usr/local/share. Your presets and other files in ~/Music/Modulith are never touched.
#
# Modulith is free software under the GNU GPL, version 3 or later (see LICENSE and NOTICE).
set -eu

here=$(cd "$(dirname "$0")" && pwd)
scope=user
action=install
for arg in "$@"; do
  case "$arg" in
    --system) scope=system ;;
    --uninstall) action=uninstall ;;
    -h|--help) sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "Unknown option: $arg (try --help)" >&2; exit 2 ;;
  esac
done

if [ "$scope" = system ]; then
  if [ "$(id -u)" -ne 0 ]; then
    echo "Installing for every user needs administrator rights: run it with sudo." >&2
    exit 1
  fi
  vst3_dir=/usr/local/lib/vst3
  lv2_dir=/usr/local/lib/lv2
  bin_dir=/usr/local/bin
  share_dir=/usr/local/share
else
  if [ "$(id -u)" -eq 0 ]; then
    echo "Run it without sudo to install for yourself, or add --system to install for every user." >&2
    exit 1
  fi
  : "${HOME:?HOME is not set}"
  vst3_dir="$HOME/.vst3"
  lv2_dir="$HOME/.lv2"
  bin_dir="$HOME/.local/bin"
  share_dir="${XDG_DATA_HOME:-$HOME/.local/share}"
fi
apps_dir="$share_dir/applications"
icon_dir="$share_dir/icons/hicolor/scalable/apps"

# Every path removed below is one of these fixed names inside one of the folders above.
remove() { # folder, name
  if [ -e "$1/$2" ] || [ -L "$1/$2" ]; then
    rm -rf -- "${1:?}/${2:?}"
    echo "Removed $1/$2"
  fi
}

refresh_menus() {
  command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q "$apps_dir" 2>/dev/null || true
  command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t "$share_dir/icons/hicolor" 2>/dev/null || true
}

uninstall() {
  remove "$vst3_dir" "Modulith.vst3"
  remove "$vst3_dir" "Modulith FX.vst3"
  remove "$lv2_dir" "Modulith.lv2"
  remove "$lv2_dir" "Modulith FX.lv2"
  remove "$bin_dir" "modulith"
  remove "$bin_dir" "modulith-fx"
  remove "$apps_dir" "io.github.oti4me.modulith.desktop"
  remove "$apps_dir" "io.github.oti4me.modulith-fx.desktop"
  remove "$icon_dir" "io.github.oti4me.modulith.svg"
}

if [ "$action" = uninstall ]; then
  uninstall
  refresh_menus
  echo "Modulith is uninstalled. Your presets and files in ~/Music/Modulith are still there."
  exit 0
fi

for item in "VST3/Modulith.vst3" "VST3/Modulith FX.vst3" "LV2/Modulith.lv2" "LV2/Modulith FX.lv2" \
            "Standalone/Modulith" "Standalone/Modulith FX" "modulith.svg"; do
  if [ ! -e "$here/$item" ]; then
    echo "Missing $item: run install.sh from inside the unpacked Modulith folder." >&2
    exit 1
  fi
done

# A clean copy each time, so nothing from an older version is left inside the bundles.
uninstall >/dev/null
mkdir -p "$vst3_dir" "$lv2_dir" "$bin_dir" "$apps_dir" "$icon_dir"

cp -R "$here/VST3/Modulith.vst3" "$here/VST3/Modulith FX.vst3" "$vst3_dir/"
echo "Installed the VST3 plugins in $vst3_dir"
cp -R "$here/LV2/Modulith.lv2" "$here/LV2/Modulith FX.lv2" "$lv2_dir/"
echo "Installed the LV2 plugins in $lv2_dir"
cp "$here/Standalone/Modulith" "$bin_dir/modulith"
cp "$here/Standalone/Modulith FX" "$bin_dir/modulith-fx"
chmod 755 "$bin_dir/modulith" "$bin_dir/modulith-fx"
echo "Installed the standalone apps as $bin_dir/modulith and $bin_dir/modulith-fx"
cp "$here/modulith.svg" "$icon_dir/io.github.oti4me.modulith.svg"

desktop_entry() { # file, name, comment, program
  cat > "$apps_dir/$1" <<EOF
[Desktop Entry]
Type=Application
Name=$2
GenericName=Synthesizer
Comment=$3
Exec="$bin_dir/$4"
Icon=io.github.oti4me.modulith
Terminal=false
Categories=AudioVideo;Audio;Music;
Keywords=synth;synthesizer;wavetable;music;
EOF
}
desktop_entry io.github.oti4me.modulith.desktop "Modulith" "Wavetable and modular synthesizer" modulith
desktop_entry io.github.oti4me.modulith-fx.desktop "Modulith FX" "Modulith's lanes, effects and modulation for audio" modulith-fx
refresh_menus
echo "Added Modulith and Modulith FX to the applications menu"

echo
echo "Done. Restart your music software or rescan its plugins to find Modulith."
if [ "$scope" = user ]; then
  case ":$PATH:" in
    *":$bin_dir:"*) ;;
    *) echo "($bin_dir is not on your PATH, so start the apps from the menu, or add it to PATH.)" ;;
  esac
fi
