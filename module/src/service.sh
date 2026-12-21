#!/system/bin/sh

set -e

DEBUG=@DEBUG@

MODDIR=${0%/*}

if [ "$ZYGISK_ENABLED" ]; then
  sed -i "s|^description=|description=[❌ Disable Magisk's built-in Zygisk] |" "$MODDIR/module.prop"

  exit 0
fi

cd "$MODDIR"

if [ "$(which magisk)" ]; then
  for file in ../*; do
    if [ -d "$file" ] && [ -d "$file/zygisk" ] && ! [ -f "$file/disable" ]; then
      if [ -f "$file/service.sh" ]; then
        cd "$file"
        log -p i -t "zygisk-sh" "Manually trigger service.sh for $file"

        # INFO: Don't propagate errexit
        set +e

        sh "$(realpath ./service.sh)" &

        # INFO: Re-enable errexit
        set -e

        cd "$MODDIR"
      fi
    fi
  done
fi

# Reset anti-bootloop fail counter once Android finishes booting cleanly
(
  i=0
  while [ "$(getprop sys.boot_completed 2>/dev/null)" != "1" ] && [ "$i" -lt 120 ]; do
    sleep 1
    i=$((i + 1))
  done
  sleep 15
  if [ -d /data/adb/nekozygisk ] && [ ! -f /data/adb/nekozygisk/safe_mode ]; then
    printf '0\n' > /data/adb/nekozygisk/boot_fail_count 2>/dev/null || true
    chmod 644 /data/adb/nekozygisk/boot_fail_count 2>/dev/null || true
  fi
) &

exit 0
