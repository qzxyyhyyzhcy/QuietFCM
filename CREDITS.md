# 实现与参考

QuietFCM 的 C 代码、脚本和测试独立编写。以下项目用于核对公开接口与比较设计，未复制其源码、二进制或第三方模块。

- [dingwen07/hyperos-fcm-fix · v0.3.1 · GPL-3.0](https://github.com/dingwen07/hyperos-fcm-fix/tree/v0.3.1)。参考其 [Greezer 调查](https://github.com/dingwen07/hyperos-fcm-fix/blob/v0.3.1/docs/xiaomi-hyperos-gms-fcm-greezer-investigation.md) 和 [FCM 连接判据](https://github.com/dingwen07/hyperos-fcm-fix/blob/v0.3.1/app/src/main/java/net/extrawdw/apps/miuisucks/powerkeeper/FcmSocketProbe.kt)。本项目不在探测不可用时发广播，也不修改游戏白名单或 Greezer 全局开关。
- [ReedGAOOO/FCMGuard-HyperOS · v2.0.1 · MIT](https://github.com/ReedGAOOO/FCMGuard-HyperOS/blob/v2.0.1/app/src/main/java/com/reed/fcmguard/GuardService.java)。参考按需修复白名单与非唤醒式兜底检查的思路。这里用系统设置文件的元数据变化作为提示，不读取 XML 内容。
- [E3N-glotm/HyperOS-Millet-Guard · v2.1.4 · MIT](https://github.com/E3N-glotm/HyperOS-Millet-Guard/blob/v2.1.4/module/bin/fcm_guard.sh)。参考区分 GMS 正常退避和负数重连计时的诊断思路。没有照搬主动网络测试、心跳或代理处理。
- [E3N-glotm/HyperOS-FCM-Unified-Guard · v0.4.2 · MIT](https://github.com/E3N-glotm/HyperOS-FCM-Unified-Guard/blob/v0.4.2/module/bin/fcm_network_state.sh)。参考核对当前默认网络的实际验证状态，避免把历史验证标志当成当前联网。
- [KernelSU 模块开发指南](https://kernelsu.org/guide/module.html)、[Linux timerfd](https://man7.org/linux/man-pages/man2/timerfd_create.2.html)、[rtnetlink](https://man7.org/linux/man-pages/man7/rtnetlink.7.html)、[Google FCM 网络要求](https://firebase.google.com/docs/cloud-messaging/network-configuration?hl=zh-cn)。

ARM64 可执行文件使用 Zig 0.13.0 的 musl 工具链静态编译。运行库许可见 LICENSE。用户手机上的系统组件仅在本地核对兼容性，未附带在任何发布包中。
