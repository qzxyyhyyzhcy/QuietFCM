#!/system/bin/sh
MODDIR=${0%/*}
cd "$MODDIR" || exit 1
[ -f disable ] && exit 0
[ -f remove ] && exit 0
[ -f .qf-pause ] && exit 0
./quietfcm run </dev/null >/dev/null 2>&1 &
exit 0
