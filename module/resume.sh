#!/system/bin/sh
cd /data/adb/modules/quiet_fcm || exit 1
[ ! -e disable ] && [ ! -e remove ] || exit 2
if [ -f .qf-pause ] && [ ! -L .qf-pause ]; then
    /system/bin/unlink .qf-pause || exit 3
fi
/system/bin/sh ./boot-completed.sh
