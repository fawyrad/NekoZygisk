#!/system/bin/sh

set -e

MODDIR=${0%/*}
if [ "$ZYGISK_ENABLED" ]; then
  exit 0
fi

cd "$MODDIR"

# Maintain empty zygisksu provider marker so FinaSU/KSU detect external Zygisk
if [ ! -f /data/adb/modules/zygisksu/module.prop ]; then
  mkdir -p /data/adb/modules/zygisksu
  rm -f /data/adb/modules/zygisksu/disable /data/adb/modules/zygisksu/remove
fi

if [ "$(which magisk)" ]; then
  for file in ../*; do
    if [ -d "$file" ] && [ -d "$file/zygisk" ] && ! [ -f "$file/disable" ]; then
      if [ -f "$file/post-fs-data.sh" ]; then
        cd "$file"
        log -p i -t "zygisk-sh" "Manually trigger post-fs-data.sh for $file"

        # INFO: Don't propagate errexit
        set +e

        sh "$(realpath ./post-fs-data.sh)"

        # INFO: Re-enable errexit
        set -e

        cd "$MODDIR"
      fi
    fi
  done
fi

create_sys_perm() {
  mkdir -p $1
  chmod 555 $1
  chcon u:object_r:system_file:s0 $1
}

export TMP_PATH=/data/adb/nekozygisk
NEKO_CONF_BAK=""
STEALTH_APPS_BAK=""
SOFT_APPS_BAK=""
BOOT_FAIL_BAK="0"
if [ -f "$TMP_PATH/neko.conf" ]; then
  NEKO_CONF_BAK="$(cat "$TMP_PATH/neko.conf" 2>/dev/null || true)"
fi
if [ -f "$TMP_PATH/stealth_apps.txt" ]; then
  STEALTH_APPS_BAK="$(cat "$TMP_PATH/stealth_apps.txt" 2>/dev/null || true)"
fi
if [ -f "$TMP_PATH/soft_apps.txt" ]; then
  SOFT_APPS_BAK="$(cat "$TMP_PATH/soft_apps.txt" 2>/dev/null || true)"
fi
if [ -f "$TMP_PATH/boot_fail_count" ]; then
  BOOT_FAIL_BAK="$(cat "$TMP_PATH/boot_fail_count" 2>/dev/null || echo 0)"
fi
rm -rf "$TMP_PATH"

create_sys_perm $TMP_PATH
if [ -n "$NEKO_CONF_BAK" ]; then
  printf '%s\n' "$NEKO_CONF_BAK" > "$TMP_PATH/neko.conf"
  chmod 644 "$TMP_PATH/neko.conf"
fi
if [ -n "$STEALTH_APPS_BAK" ]; then
  printf '%s\n' "$STEALTH_APPS_BAK" > "$TMP_PATH/stealth_apps.txt"
  chmod 644 "$TMP_PATH/stealth_apps.txt"
fi
if [ -n "$SOFT_APPS_BAK" ]; then
  printf '%s\n' "$SOFT_APPS_BAK" > "$TMP_PATH/soft_apps.txt"
  chmod 644 "$TMP_PATH/soft_apps.txt"
fi

# Reset module.prop to its default state before NekoZygisk writes status
cp "$MODDIR/module.prop.bak" "$MODDIR/module.prop"

# Anti-bootloop watchdog (enabled unless ANTI_BOOTLOOP=0 in neko.conf)
ANTI_BL=1
if [ -f "$TMP_PATH/neko.conf" ] && grep -q '^ANTI_BOOTLOOP=0' "$TMP_PATH/neko.conf" 2>/dev/null; then
  ANTI_BL=0
fi
if [ "$ANTI_BL" = "1" ]; then
  case "$BOOT_FAIL_BAK" in
    ''|*[!0-9]*) BOOT_FAIL_BAK=0 ;;
  esac
  NEXT_FAIL=$((BOOT_FAIL_BAK + 1))
  printf '%s\n' "$NEXT_FAIL" > "$TMP_PATH/boot_fail_count"
  chmod 644 "$TMP_PATH/boot_fail_count"
  if [ "$NEXT_FAIL" -ge 3 ]; then
    printf '1\n' > "$TMP_PATH/safe_mode"
    chmod 644 "$TMP_PATH/safe_mode"
    sed -i "s|^description=|description=[⚠️ Safe Mode: anti-bootloop active] |" "$MODDIR/module.prop" 2>/dev/null || true
    log -p w -t "NekoZygisk" "Anti-bootloop Safe Mode triggered after $NEXT_FAIL failed boots; skipping injection"
    exit 0
  fi
fi

# INFO: Utilize the one with the biggest output, as some devices with Tango have the full list
#         in ro.product.cpu.abilist but others only have a subset there, and the full list in
#         ro.system.product.cpu.abilist
CPU_ABIS_PROP1=$(getprop ro.system.product.cpu.abilist)
CPU_ABIS_PROP2=$(getprop ro.product.cpu.abilist)

if [ "${#CPU_ABIS_PROP2}" -gt "${#CPU_ABIS_PROP1}" ]; then
  CPU_ABIS=$CPU_ABIS_PROP2
else
  CPU_ABIS=$CPU_ABIS_PROP1
fi

case ",$CPU_ABIS," in
  *,arm64-v8a*|*,x86_64*)
    ./bin/zygisk-ptrace64 monitor &
    ;;
  *)
    # INFO: Device is 32-bit only
    ./bin/zygisk-ptrace32 monitor &
    ;;
esac

exit 0
