#!/system/bin/sh
[ -n "$KSU" ] || abort "需要 KernelSU"
[ "$ARCH" = arm64 ] || abort "需要 ARM64"
[ "$(getprop ro.product.device)" = houji ] || abort "本版仅支持小米 14（houji）"
[ "$(getprop ro.build.version.sdk)" = 37 ] || abort "本版仅支持 Android 17"
case "$(getprop ro.mi.os.version.name)" in
    OS4.*) ;;
    *) abort "本版仅支持 HyperOS 4" ;;
esac
ui_print "QuietFCM · 均衡省电"
ui_print "只维护主用户的 Google Play 服务小米后台白名单"
ui_print "不关闭系统省电，不定时发心跳，不改网络配置"
ui_print "重启后生效。可用「操作」检查守护和连接状态"
# Preserve the ownership marker on a staged module upgrade, not prior logs/PIDs.
old=/data/adb/modules/quiet_fcm
if [ -f "$old/.qf-gms" ] && [ ! -L "$old/.qf-gms" ] && [ ! -s "$old/.qf-gms" ]; then
    touch "$MODPATH/.qf-gms" || abort "无法保存还原标记"
fi
if [ -f "$old/.qf-pause" ]; then
    touch "$MODPATH/.qf-pause" || abort "无法保存暂停标记"
fi
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/quietfcm" 0 0 0755
for f in boot-completed.sh action.sh uninstall.sh resume.sh; do
    set_perm "$MODPATH/$f" 0 0 0755
done
