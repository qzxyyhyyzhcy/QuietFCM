#!/system/bin/sh
MODDIR=${0%/*}
cd "$MODDIR" || exit 1
# Normally cleanup already occurred when KernelSU created the remove flag.
if [ -f .qf-gms ] && [ "$(getprop sys.boot_completed)" = 1 ]; then
    ./quietfcm restore
fi
exit 0
