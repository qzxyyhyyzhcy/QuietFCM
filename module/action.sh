#!/system/bin/sh
MODDIR=${0%/*}
cd "$MODDIR" || exit 1
echo "QuietFCM · 均衡省电  1.0.1 (102)"
echo "────────────────────"
./quietfcm status || { echo "当前目录或设备状态异常，请检查安装及重启状态。"; exit 1; }
if [ -f .qf-log ]; then
    echo
    echo "近期记录  ·  +秒数从当次开机算起"
    /system/bin/tail -n 5 .qf-log
fi
