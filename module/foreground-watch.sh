#!/system/bin/sh
# Publish the real foreground package; reject non-package strings and overlays.
DATA=/data/adb/systemrw
FILES=/data/user/0/com.omarea.vtools/files
FG=$FILES/foreground
mkdir -p "$FILES" 2>/dev/null

is_valid_pkg() {
  case "$1" in
    ""|*[!A-Za-z0-9._]*|.*|*..*|*.) return 1 ;;
    *.*) return 0 ;;
    *) return 1 ;;
  esac
}

while :; do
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
    sleep 1
    continue
  fi
  if [ "$pkg" != "$(cat "$FG" 2>/dev/null)" ]; then
    printf '%s\n' "$pkg" > "$FG.tmp" 2>/dev/null
    chmod 0644 "$FG.tmp" 2>/dev/null
    chown 10343:10343 "$FG.tmp" 2>/dev/null
    mv -f "$FG.tmp" "$FG" 2>/dev/null
  fi
  sleep 1
done
