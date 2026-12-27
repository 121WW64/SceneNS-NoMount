#!/system/bin/sh
# Apply NoMount VFS redirects and Scene integration after boot.
# No overlay, no loop, no mount, no sepolicy changes.
MODDIR=${0%/*}
DATA=/data/adb/systemrw
RULES=$DATA/rules.conf
NM=/data/adb/modules/nomount/bin/nm
LOG=$DATA/systemrw.log
log() { echo "[$(date '+%Y-%m-%d %H:%M:%S')] $*" >> "$LOG"; }

mkdir -p "$DATA" 2>/dev/null

# Stop the legacy shell watcher/supervisor from older versions and remove the
# world-readable /data/local/tmp control files it used.
for pf in /data/local/tmp/scenens_watch.pid /data/local/tmp/scenens_watch_supervisor.pid; do
  p=$(cat "$pf" 2>/dev/null)
  [ -n "$p" ] && kill -9 "$p" 2>/dev/null
  rm -f "$pf"
done
rm -f /data/local/tmp/scenens_foreground \
      /data/local/tmp/scenens_interval \
      /data/local/tmp/scenens_fake_accessibility \
      /data/local/tmp/scenens_screen_on \
      /data/local/tmp/scenens_restart_ack

# Native binder foreground daemon. No shell loop, no dumpsys subprocess.
# Single-instance protection is handled inside scene-fg via flock.
FG_BIN=$MODDIR/bin/scene-fg
if [ -x "$FG_BIN" ]; then
  /bin/setsid "$FG_BIN" --data "$DATA" >/dev/null 2>&1 &
fi

CFG=$DATA/webui.conf
[ -f "$CFG" ] || : > "$CFG"
ensure_key() { grep -q "^$1=" "$CFG" 2>/dev/null || printf '%s=%s\n' "$1" "$2" >> "$CFG"; }
ensure_key autostart 0
ensure_key delay 5
ensure_key wallpaper 0

# Boot auto-start is independent of NoMount readiness.
AUTOSTART=$(sed -n 's/^autostart=//p' "$CFG" 2>/dev/null | tail -1)
DELAY=$(sed -n 's/^delay=//p' "$CFG" 2>/dev/null | tail -1)
case "$DELAY" in ''|*[!0-9]*) DELAY=5 ;; esac
[ "$DELAY" -gt 3600 ] && DELAY=3600
if [ "$AUTOSTART" = "1" ]; then
  (
    i=0
    while [ "$(getprop sys.boot_completed)" != "1" ] && [ "$i" -lt 180 ]; do
      sleep 1; i=$((i+1))
    done
    sleep "$DELAY"
    cmd activity start-service -n com.omarea.vtools/.services.EditorFileService >/dev/null 2>&1
    log "auto-start requested after ${DELAY}s"
  ) &
fi

[ -f "$RULES" ] || { log "rules.conf missing"; exit 1; }

i=0
while [ $i -lt 60 ]; do
  [ -x "$NM" ] && "$NM" version >/dev/null 2>&1 && break
  sleep 1; i=$((i+1))
done
[ -x "$NM" ] || { log "NoMount nm not ready"; exit 1; }

while IFS= read -r line; do
  case "$line" in ''|'#'*) continue ;; esac
  uid=$(echo "$line" | cut -d'|' -f1)
  vpath=$(echo "$line" | cut -d'|' -f2)
  rpath=$(echo "$line" | cut -d'|' -f3)
  case "$uid" in
    all) "$NM" rule add --uid-range all "$vpath" "$rpath" >/dev/null 2>&1 || log "add all $vpath failed" ;;
    *)   "$NM" rule add --uid "$uid" "$vpath" "$rpath" >/dev/null 2>&1 || log "add $uid $vpath failed" ;;
  esac
done < "$RULES"

# Merge former scene_ns function: keep Scene's root shell working without mounts.
SCENE_APP=/data/user/0/com.omarea.vtools
FILES=$SCENE_APP/files
if [ -d "$FILES" ]; then
  cp -f "$MODDIR/bin/scene-ns" "$DATA/scene-ns" 2>/dev/null
  chmod 0755 "$DATA/scene-ns" 2>/dev/null
  cat > "$FILES/scene-su" <<'EOF2'
#!/system/bin/sh
exec /system/bin/su -c "/data/adb/systemrw/scene-ns"
EOF2
  chmod 0755 "$FILES/scene-su" 2>/dev/null
  chown 10343:10343 "$FILES/scene-su" 2>/dev/null
  ctx=$(ls -Z "$FILES/scene-daemon" 2>/dev/null | awk '{print $1}')
  [ -n "$ctx" ] && chcon "$ctx" "$FILES/scene-su" 2>/dev/null
fi

S=/data/adb/ksu/bin/ksu_susfs
if [ -x "$S" ]; then
  "$S" add_sus_path "$DATA" 2>/dev/null
  "$S" add_sus_path "$MODDIR" 2>/dev/null
  "$S" add_sus_path /data/adb/modules_update/systemrw 2>/dev/null
  "$S" add_sus_path /data/adb/scene_ns 2>/dev/null
  "$S" add_sus_path /data/adb/modules/scene_ns 2>/dev/null
  "$S" hide_sus_mnts_for_non_su_procs 1 2>/dev/null
  for l in $(losetup -a 2>/dev/null | grep -E "systemrw|upper.img" | cut -d: -f1); do
    "$S" add_sus_path_loop "$l" 2>/dev/null
  done
fi
log "NoMount rules + Scene shell applied"
exit 0
