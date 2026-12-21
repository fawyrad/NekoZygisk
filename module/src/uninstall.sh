#!/system/bin/sh

set -e

export TMP_PATH=/data/adb/nekozygisk
rm -rf "$TMP_PATH"

rm -f /data/adb/service.d/nekozygisk.sh

# INFO: Only removes if dir is empty
rmdir /data/adb/service.d 2>/dev/null || true

exit 0
