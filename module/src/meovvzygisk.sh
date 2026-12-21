#!/system/bin/sh

set -e

# Moved to /data/adb/service.d/meovvzygisk.sh
# Resets module.prop when MeovvZygisk is disabled.

MODDIR=/data/adb/modules/zygisksu

if [ ! -f "$MODDIR/disable" ]; then
  exit 0
fi

cp "$MODDIR/module.prop.bak" "$MODDIR/module.prop"

exit 0
