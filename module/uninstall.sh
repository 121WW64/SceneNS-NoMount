#!/system/bin/sh
DATA=/data/adb/systemrw
RULES=$DATA/rules.conf
NM=/data/adb/modules/nomount/bin/nm
[ -x "$NM" ] || exit 0
[ -f "$RULES" ] || exit 0
while IFS= read -r line; do
  case "$line" in ''|'#'*) continue ;; esac
  uid=$(echo "$line" | cut -d'|' -f1)
  vpath=$(echo "$line" | cut -d'|' -f2)
  case "$uid" in
    all) "$NM" rule del "$vpath" >/dev/null 2>&1 ;;
    *)   "$NM" rule del --uid "$uid" "$vpath" >/dev/null 2>&1 ;;
  esac
done < "$RULES"
exit 0
