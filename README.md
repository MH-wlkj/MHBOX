# MHBOX

极简跨平台代理客户端，采用类 **Shadowrocket** 交互风格，底层基于 **sing-box v1.14+** 内核。

- **Windows 端（主推）**：位于 [`win32_native/`](win32_native/)，采用 **纯 Win32 C++17 + 双缓冲 GDI** 重写，单主程序仅 **~500 KB**，静默托盘私有提交仅 **~2 MB**，零第三方 UI 引擎依赖。
- **Android 端**：基于 **Flutter + Kotlin `VpnService` + `hev-socks5-tunnel` + `sing-box`**，内置纯离线 ZXing 扫码与相册二维码识别。

## 下载与安装

前往 [**GitHub Releases（最新版本）**](https://github.com/MH-wlkj/MHBOX/releases/latest) 直接下载：

- **Windows 10/11 (x64)**：`MHBOX-Setup-1.2.4-x64.exe`
  - 一键向导安装，自动部署 `MHBOX.exe`、`sing-box.exe`、`wintun.dll` 及中国大陆规则集（`.srs`），并在桌面自动创建 **MHBOX** 快捷方式。
  - 默认安装至当前用户目录，无需管理员权限即可读写配置；如需开启 **虚拟网卡 (TUN)** 模式，可在软件内一键 UAC 提权重启。
- **Android (arm64-v8a, Android 10+)**：`MHBOX-android-arm64.apk`
  - 直接安装 APK 即可使用，支持扫码/相册识别/剪贴板导入节点与订阅。

> **应用内自动更新（v1.1.0+）**：安装 `v1.1.0` 后，双端启动时会自动静默检查 GitHub Releases 最新版本；有新版本时在首页或「设置 → 检查更新」点击即可**应用内一键下载并原地升级**，无需再手动去网页下载安装包。

## 核心特性

- **多协议与链式代理**：VLESS（含 Reality / XTLS Vision）、VMess、Trojan、Shadowsocks（SIP002 & Legacy）、Hysteria2（`hysteria2://` / `hy2://`）、**落地 SOCKS5**（直接粘贴 `IP:端口:用户名:密码` 自动识别，创建时可直选前置代理）及 Base64 批量订阅；支持最多 4 跳链式前置中转代理（`detour`，带环路检测）。
- **Shadowrocket 蓝白视觉**：Windows 端基于 **GDI+** 全矢量抗锯齿重绘，Android 端配备圆角彩色图标块与纯白导航栏；支持点击节点延迟单独刷新测速。
- **类 Shadowrocket 极简路由**：全局路由支持「配置 / 代理 / 直连」三模式切换；Windows 端独立开关 **虚拟网卡 (TUN)**（支持 Mixed / System / gVisor 三种协议栈）。
- **国内外精准分流**：内置 `geosite-private.srs`、`geosite-cn.srs`、`geoip-cn.srs` 官方规则集与阿里 DNS (`223.5.5.5`) / 远端 DoH 双分流，支持在「配置」页在线更新规则集与管理自定义规则。
- **实用桌面集成**：单实例唤醒、Win11 深色标题栏与圆角、系统托盘动态右键菜单、开机自启（静默托盘）、快捷键 `Ctrl+F` / `Esc` / `Ctrl+V`、PowerShell 终端代理命令一键复制、Win32 Job Object 防止孤儿进程。
- **实时监控与测速**：并发 TCP 延迟测速、真连接延迟测试、按延迟排序、实时速率与累计流量统计、内核日志查看与复制。

## 源码构建说明

> 因体积与许可限制，本仓库不包含预编译内核二进制文件。构建前请自行准备 `sing-box`、`wintun.dll`、`hev-socks5-tunnel.aar` 及 `.srs` 规则集。

### 1. Windows 纯 Win32 C++ 客户端

```powershell
# 将 sing-box.exe、wintun.dll 放入 core/windows/
# 将 geosite-private.srs、geosite-cn.srs、geoip-cn.srs 放入 core/windows/rules/
cmake -S win32_native -B win32_native/build -G "Visual Studio 17 2022" -A x64
cmake --build win32_native/build --config Release --parallel
```

使用 Inno Setup 6 编译 [`win32_native/installer/MHBOX.iss`](win32_native/installer/MHBOX.iss) 即可生成 `dist/MHBOX-Setup-1.2.4-x64.exe`。

### 2. Android 客户端

```powershell
# 将 lib_singbox.so (android-arm64) 放入 android/app/src/main/jniLibs/arm64-v8a/
# 将 hev-socks5-tunnel.aar 放入 android/app/libs/
# 将 *.srs 放入 android/app/src/main/assets/rules/
flutter pub get
flutter build apk --release --target-platform android-arm64
```
