#!/system/bin/sh
# systemrw v2: seed rules only. No overlay, no loop, no mount.
MODDIR=${0%/*}
DATA=/data/adb/systemrw
mkdir -p "$DATA" 2>/dev/null
[ -f "$DATA/rules.conf" ] || cp -f "$MODDIR/rules.conf" "$DATA/rules.conf" 2>/dev/null
[ -f "$DATA/webui.conf" ] || printf '%s\n' 'autostart=0' 'delay=5' 'wallpaper=0' > "$DATA/webui.conf"
exit 0
