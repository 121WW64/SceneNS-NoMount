#!/system/bin/sh
MODDIR=${0%/*}
chmod 0755 "$MODDIR/service.sh" "$MODDIR/post-fs-data.sh" "$MODDIR/uninstall.sh" 2>/dev/null
exit 0
