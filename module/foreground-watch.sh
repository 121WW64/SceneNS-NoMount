#!/system/bin/sh
# Publish the real foreground package; reject non-package strings and overlays.
DATA=/data/adb/systemrw
FILES=/data/user/0/com.omarea.vtools/files
FG=$FILES/foreground
GEN=$FILES/foreground_rev
INTERVAL_PREF=/data/user/0/com.scenens.foreground/shared_prefs/scenens.xml
INTERVAL_FILE=/data/local/tmp/scenens_interval
FAKE_FILE=/data/local/tmp/scenens_fake_accessibility
FAKE_PERSIST=/data/adb/systemrw/fake_accessibility
RESTART_STATE=/data/adb/systemrw/scene_restart_state
RESTART_ACK=/data/local/tmp/scenens_restart_ack
SCREEN_ON_FILE=/data/local/tmp/scenens_screen_on
mkdir -p "$FILES" 2>/dev/null
last_screen=""
if [ ! -f "$FAKE_PERSIST" ]; then
  printf '0\n' > "$FAKE_PERSIST" 2>/dev/null
fi
if [ ! -f "$FAKE_FILE" ]; then
  cat "$FAKE_PERSIST" > "$FAKE_FILE" 2>/dev/null || printf '0\n' > "$FAKE_FILE" 2>/dev/null
fi
chmod 0644 "$FAKE_FILE" "$FAKE_PERSIST" 2>/dev/null

is_valid_pkg() {
  case "$1" in
    ""|*[!A-Za-z0-9._]*|.*|*..*|*.) return 1 ;;
    *.*) return 0 ;;
    *) return 1 ;;
  esac
}

# Wake the Scene app process without starting an AccessibilityService.
# A manually started AccessibilityService is not bound by the system, so it
# reports itself as disconnected and Scene shows a false failure toast.
# Run it in the background so a slow service start never stalls foreground
# sampling.
wake_scene() {
  cmd activity start-service -n com.omarea.vtools/.services.EditorFileService >/dev/null 2>&1 &
  (
    sleep 1
    if ! pidof com.omarea.vtools >/dev/null 2>&1; then
      # Exported provider fallback: starts the app process without UI/notification.
      content query --uri content://com.omarea.vtools.SceneFreezeProvider >/dev/null 2>&1
    fi
  ) &
}

mark_screen_on() {
  date +%s%N > "$SCREEN_ON_FILE" 2>/dev/null
  chmod 0644 "$SCREEN_ON_FILE" 2>/dev/null
}

while :; do
  if [ -f "$INTERVAL_PREF" ]; then
    fake=$(sed -n 's/.*name="fake_accessibility"[^>]*value="\([^"]*\)".*/\1/p' "$INTERVAL_PREF" | head -1)
    case "$fake" in true|TRUE|1) fake=1 ;; *) fake=0 ;; esac
    if [ "$fake" != "$(cat "$FAKE_FILE" 2>/dev/null)" ]; then
      printf '%s\n' "$fake" > "$FAKE_FILE" 2>/dev/null
      chmod 0644 "$FAKE_FILE" 2>/dev/null
    fi
    if [ "$fake" != "$(cat "$FAKE_PERSIST" 2>/dev/null)" ]; then
      printf '%s\n' "$fake" > "$FAKE_PERSIST" 2>/dev/null
      chmod 0644 "$FAKE_PERSIST" 2>/dev/null
    fi
    restart=$(sed -n 's/.*name="restart_scene"[^>]*value="\([0-9]*\)".*/\1/p' "$INTERVAL_PREF" | head -1)
    if [ -n "$restart" ] && [ "$restart" != "$(cat "$RESTART_STATE" 2>/dev/null)" ]; then
      printf '%s\n' "$restart" > "$RESTART_STATE" 2>/dev/null
      printf '%s\n' "$restart" > "$RESTART_ACK" 2>/dev/null
      chmod 0644 "$RESTART_ACK" 2>/dev/null
      am force-stop com.omarea.vtools >/dev/null 2>&1
      i=0
      while [ -n "$(pidof com.omarea.vtools)" ] && [ "$i" -lt 3 ]; do
        sleep 1; i=$((i+1))
      done
      sleep 3
      wake_scene
    fi
    interval=$(sed -n 's/.*name="interval_seconds"[^>]*value="\([0-9.]*\)".*/\1/p' "$INTERVAL_PREF" | head -1)
    if [ -n "$interval" ] && [ "$interval" != "$(cat "$INTERVAL_FILE" 2>/dev/null)" ]; then
      printf '%s\n' "$interval" > "$INTERVAL_FILE" 2>/dev/null
      chmod 0644 "$INTERVAL_FILE" 2>/dev/null
    fi
  fi
  screen=$(dumpsys power 2>/dev/null | sed -n 's/.*mWakefulness=//p' | head -1)
  force_gen=0
  if [ "$screen" = "Awake" ] && [ "$last_screen" != "Awake" ]; then
    force_gen=1
    mark_screen_on
    wake_scene
  fi
  last_screen=$screen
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
  oldpkg=$(cat "$FG" 2>/dev/null)
  if [ "$pkg" != "$oldpkg" ] || [ "$force_gen" = "1" ]; then
    printf '%s\n' "$pkg" > "$FG.tmp" 2>/dev/null
    chmod 0644 "$FG.tmp" 2>/dev/null
    chown 10343:10343 "$FG.tmp" 2>/dev/null
    mv -f "$FG.tmp" "$FG" 2>/dev/null
    date +%s%N > "$GEN.tmp" 2>/dev/null
    chmod 0644 "$GEN.tmp" 2>/dev/null
    chown 10343:10343 "$GEN.tmp" 2>/dev/null
    mv -f "$GEN.tmp" "$GEN" 2>/dev/null
  fi
  sleep 0.5
done
