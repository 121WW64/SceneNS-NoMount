#!/system/bin/sh
# Publish the real foreground package; ignore shade/status-bar overlays.
DATA=/data/adb/systemrw
FILES=/data/user/0/com.omarea.vtools/files
FG=$FILES/foreground
mkdir -p "$FILES" 2>/dev/null

while :; do
  pkg=""
  focus=$(dumpsys window 2>/dev/null | sed -n 's/.*mCurrentFocus=Window{[^ ]* u[0-9]* \([^/ ]*\)\/.*/\1/p' | head -1)
  case "$focus" in
    ""|NotificationShade|StatusBar|com.android.systemui)
      ;;
    *)
      pkg="$focus"
      ;;
  esac
  if [ -z "$pkg" ]; then
    pkg=$(dumpsys activity activities 2>/dev/null | sed -n 's/.*ResumedActivity: ActivityRecord{.* u[0-9]* \([^/ ]*\)\/.*/\1/p' | head -1)
  fi
  [ -z "$pkg" ] && pkg=$(dumpsys activity activities 2>/dev/null | sed -n 's/.*Resumed: ActivityRecord{.* u[0-9]* \([^/ ]*\)\/.*/\1/p' | head -1)
  if [ -n "$pkg" ] && [ "$pkg" != "$(cat "$FG" 2>/dev/null)" ]; then
    printf '%s\n' "$pkg" > "$FG.tmp" 2>/dev/null
    chmod 0644 "$FG.tmp" 2>/dev/null
    chown 10343:10343 "$FG.tmp" 2>/dev/null
    mv -f "$FG.tmp" "$FG" 2>/dev/null
  fi
  sleep 1
done
