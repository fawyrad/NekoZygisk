#!/system/bin/sh

set -e

# Moved to /data/adb/service.d/nekozygisk.sh
# Resets module.prop and removes provider marker when NekoZygisk is disabled.

MODDIR=/data/adb/modules/nekozygisk

if [ ! -f "$MODDIR/disable" ]; then
  exit 0
fi

if [ ! -f /data/adb/modules/zygisksu/module.prop ]; then
  rm -rf /data/adb/modules/zygisksu 2>/dev/null || true
fi

cp "$MODDIR/module.prop.bak" "$MODDIR/module.prop"

exit 0
