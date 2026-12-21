#!/system/bin/sh

set -e

# Moved to /data/adb/service.d/nekozygisk.sh
# Resets module.prop when NekoZygisk is disabled.

MODDIR=/data/adb/modules/nekozygisk

if [ ! -f "$MODDIR/disable" ]; then
  exit 0
fi

cp "$MODDIR/module.prop.bak" "$MODDIR/module.prop"

exit 0
