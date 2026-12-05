#!/system/bin/sh
# systemrw v2: seed rules only. No overlay, no loop, no mount.
MODDIR=${0%/*}
DATA=/data/adb/systemrw
mkdir -p "$DATA" 2>/dev/null
[ -f "$DATA/rules.conf" ] || cp -f "$MODDIR/rules.conf" "$DATA/rules.conf" 2>/dev/null
[ -f "$DATA/webui.conf" ] || : > "$DATA/webui.conf"
ensure_key() { grep -q "^$1=" "$DATA/webui.conf" 2>/dev/null || printf '%s=%s\n' "$1" "$2" >> "$DATA/webui.conf"; }
ensure_key autostart 0
ensure_key delay 5
ensure_key wallpaper 0
exit 0
