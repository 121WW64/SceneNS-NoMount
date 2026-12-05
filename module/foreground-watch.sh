#!/system/bin/sh
# Publish the real foreground package; reject non-package strings and overlays.
DATA=/data/adb/systemrw
FILES=/data/user/0/com.omarea.vtools/files
FG=$FILES/foreground
INTERVAL_PREF=/data/user/0/com.scenens.foreground/shared_prefs/scenens.xml
INTERVAL_FILE=/data/local/tmp/scenens_interval
FAKE_FILE=/data/local/tmp/scenens_fake_accessibility
RESTART_STATE=/data/adb/systemrw/scene_restart_state
mkdir -p "$FILES" 2>/dev/null
[ -f "$INTERVAL_PREF" ] || printf '0\n' > "$FAKE_FILE" 2>/dev/null

is_valid_pkg() {
  case "$1" in
    ""|*[!A-Za-z0-9._]*|.*|*..*|*.) return 1 ;;
    *.*) return 0 ;;
    *) return 1 ;;
  esac
}

while :; do
  if [ -f "$INTERVAL_PREF" ]; then
    fake=$(sed -n 's/.*name="fake_accessibility"[^>]*value="\([^"]*\)".*/\1/p' "$INTERVAL_PREF" | head -1)
    case "$fake" in true|TRUE|1) fake=1 ;; *) fake=0 ;; esac
    if [ "$fake" != "$(cat "$FAKE_FILE" 2>/dev/null)" ]; then
      printf '%s\n' "$fake" > "$FAKE_FILE" 2>/dev/null
      chmod 0644 "$FAKE_FILE" 2>/dev/null
    fi
    restart=$(sed -n 's/.*name="restart_scene"[^>]*value="\([0-9]*\)".*/\1/p' "$INTERVAL_PREF" | head -1)
    if [ -n "$restart" ] && [ "$restart" != "$(cat "$RESTART_STATE" 2>/dev/null)" ]; then
      printf '%s\n' "$restart" > "$RESTART_STATE" 2>/dev/null
      am force-stop com.omarea.vtools >/dev/null 2>&1
      i=0
      while [ -n "$(pidof com.omarea.vtools)" ] && [ "$i" -lt 3 ]; do
        sleep 1; i=$((i+1))
      done
      sleep 3
      am start -n com.omarea.vtools/.activities.ActivityStartSplash --es port 14754 >/dev/null 2>&1
      sleep 2
      input keyevent 3 >/dev/null 2>&1
    fi
    interval=$(sed -n 's/.*name="interval_seconds"[^>]*value="\([0-9.]*\)".*/\1/p' "$INTERVAL_PREF" | head -1)
    if [ -n "$interval" ] && [ "$interval" != "$(cat "$INTERVAL_FILE" 2>/dev/null)" ]; then
      printf '%s\n' "$interval" > "$INTERVAL_FILE" 2>/dev/null
      chmod 0644 "$INTERVAL_FILE" 2>/dev/null
    fi
  fi
  pkg=""
  focus=$(dumpsys window 2>/dev/null | sed -n 's/.*mCurrentFocus=Window{[^ ]* u[0-9]* \([^/ ]*\)\/.*/\1/p' | head -1)
  case "$focus" in
    ""|NotificationShade|StatusBar|com.android.systemui)
      ;;
    *)
      is_valid_pkg "$focus" && pkg="$focus"
      ;;
  esac
  if [ -z "$pkg" ]; then
    pkg=$(dumpsys activity activities 2>/dev/null | sed -n 's/.*ResumedActivity: ActivityRecord{.* u[0-9]* \([^/ ]*\)\/.*/\1/p' | head -1)
  fi
  if [ -z "$pkg" ]; then
    pkg=$(dumpsys activity activities 2>/dev/null | sed -n 's/.*Resumed: ActivityRecord{.* u[0-9]* \([^/ ]*\)\/.*/\1/p' | head -1)
  fi
  if ! is_valid_pkg "$pkg"; then
    sleep 0.5
    continue
  fi
  if [ "$pkg" != "$(cat "$FG" 2>/dev/null)" ]; then
    printf '%s\n' "$pkg" > "$FG.tmp" 2>/dev/null
    chmod 0644 "$FG.tmp" 2>/dev/null
    chown 10343:10343 "$FG.tmp" 2>/dev/null
    mv -f "$FG.tmp" "$FG" 2>/dev/null
  fi
  sleep 0.5
done
