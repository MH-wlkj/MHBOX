import 'dart:io';

import 'package:cupertino_ui/cupertino_ui.dart';
import 'package:flutter/services.dart';
import 'package:material_ui/material_ui.dart';

import '../../models/app_settings.dart';
import '../../services/windows_startup.dart';
import '../../state/app_controller.dart';
import '../widgets/ios_icon_badge.dart';

/// 设置页：端口、系统代理开关、测速 URL、外观主题及内核信息。
class SettingsTab extends StatelessWidget {
  const SettingsTab({super.key, required this.controller});

  final AppController controller;

  Future<void> _editNumberSetting(
    BuildContext context, {
    required String title,
    required int currentValue,
    required ValueChanged<int> onSave,
  }) async {
    final ctrl = TextEditingController(text: currentValue.toString());
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: Text(title),
        content: TextField(
          controller: ctrl,
          keyboardType: TextInputType.number,
          autofocus: true,
          decoration: const InputDecoration(
            isDense: true,
            border: OutlineInputBorder(),
            hintText: '1024 - 65535',
          ),
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('保存'),
          ),
        ],
      ),
    );
    if (confirmed == true) {
      final parsed = int.tryParse(ctrl.text.trim());
      if (parsed != null && parsed >= 1024 && parsed <= 65535) {
        onSave(parsed);
      }
    }
    WidgetsBinding.instance.addPostFrameCallback((_) => ctrl.dispose());
  }

  Future<void> _editTextSetting(
    BuildContext context, {
    required String title,
    required String currentValue,
    required ValueChanged<String> onSave,
  }) async {
    final ctrl = TextEditingController(text: currentValue);
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: Text(title),
        content: TextField(
          controller: ctrl,
          autofocus: true,
          decoration: const InputDecoration(
            isDense: true,
            border: OutlineInputBorder(),
          ),
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('保存'),
          ),
        ],
      ),
    );
    if (confirmed == true && ctrl.text.trim().isNotEmpty) {
      onSave(ctrl.text.trim());
    }
    WidgetsBinding.instance.addPostFrameCallback((_) => ctrl.dispose());
  }

  Future<void> _pickTunStack(BuildContext context) async {
    final selected = await showModalBottomSheet<TunStack>(
      context: context,
      showDragHandle: true,
      builder: (ctx) => SafeArea(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const Padding(
              padding: EdgeInsets.only(bottom: 8),
              child: Text(
                'TUN 协议栈',
                style: TextStyle(fontSize: 16, fontWeight: FontWeight.w600),
              ),
            ),
            for (final stack in TunStack.values)
              ListTile(
                title: Text(stack.label),
                trailing: controller.settings.tunStack == stack
                    ? const Icon(Icons.check, color: Color(0xFF007AFF))
                    : null,
                onTap: () => Navigator.pop(ctx, stack),
              ),
            const SizedBox(height: 8),
          ],
        ),
      ),
    );
    if (selected != null) {
      await controller
          .updateSettings(controller.settings.copyWith(tunStack: selected));
    }
  }

  Future<void> _confirmRelaunchAdmin(BuildContext context) async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('以管理员身份重启'),
        content: const Text('重启后将自动开启虚拟网卡（TUN）并按当前全局路由模式连接。'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(ctx, false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('立即重启'),
          ),
        ],
      ),
    );
    if (confirmed == true) {
      final launched =
          await controller.relaunchAsAdminAndConnect(enableTun: true);
      if (launched) {
        exit(0);
      } else if (context.mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(
            content: Text('已取消或无法获取管理员权限'),
            behavior: SnackBarBehavior.floating,
          ),
        );
      }
    }
  }

  Future<void> _pickThemeMode(BuildContext context) async {
    final selected = await showModalBottomSheet<AppThemeMode>(
      context: context,
      showDragHandle: true,
      builder: (ctx) => SafeArea(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            const Padding(
              padding: EdgeInsets.only(bottom: 8),
              child: Text(
                '外观主题',
                style: TextStyle(fontSize: 16, fontWeight: FontWeight.w600),
              ),
            ),
            for (final mode in AppThemeMode.values)
              ListTile(
                title: Text(mode.label),
                trailing: controller.settings.themeMode == mode
                    ? const Icon(Icons.check, color: Color(0xFF007AFF))
                    : null,
                onTap: () => Navigator.pop(ctx, mode),
              ),
            const SizedBox(height: 8),
          ],
        ),
      ),
    );
    if (selected != null) {
      await controller
          .updateSettings(controller.settings.copyWith(themeMode: selected));
    }
  }

  @override
  Widget build(BuildContext context) {
    final theme = Theme.of(context);
    final s = controller.settings;

    return Scaffold(
      appBar: AppBar(title: const Text('设置')),
      body: ListView(
        padding: const EdgeInsets.fromLTRB(14, 12, 14, 24),
        children: [
          _sectionTitle(theme, '代理与端口'),
          _card(theme, [
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.antenna_radiowaves_left_right,
                color: Color(0xFF007AFF),
              ),
              title: const Text('本地混合代理端口'),
              trailing: Text(
                '${s.mixedPort}',
                style: TextStyle(color: theme.colorScheme.onSurfaceVariant),
              ),
              onTap: () => _editNumberSetting(
                context,
                title: '本地混合代理端口',
                currentValue: s.mixedPort,
                onSave: (v) {
                  if (v == s.clashApiPort) {
                    ScaffoldMessenger.of(context).showSnackBar(
                      const SnackBar(
                        content: Text('混合代理端口与 Clash API 端口不能相同'),
                        behavior: SnackBarBehavior.floating,
                      ),
                    );
                    return;
                  }
                  controller.updateSettings(s.copyWith(mixedPort: v));
                },
              ),
            ),
            _divider(theme),
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.chevron_left_slash_chevron_right,
                color: Color(0xFF32ADE6),
              ),
              title: const Text('Clash API 端口'),
              trailing: Text(
                '${s.clashApiPort}',
                style: TextStyle(color: theme.colorScheme.onSurfaceVariant),
              ),
              onTap: () => _editNumberSetting(
                context,
                title: 'Clash API 端口',
                currentValue: s.clashApiPort,
                onSave: (v) {
                  if (v == s.mixedPort) {
                    ScaffoldMessenger.of(context).showSnackBar(
                      const SnackBar(
                        content: Text('混合代理端口与 Clash API 端口不能相同'),
                        behavior: SnackBarBehavior.floating,
                      ),
                    );
                    return;
                  }
                  controller.updateSettings(s.copyWith(clashApiPort: v));
                },
              ),
            ),
            if (Platform.isWindows) ...[
              _divider(theme),
              SwitchListTile.adaptive(
                dense: true,
                title: const Text('自动设置 Windows 系统代理'),
                subtitle: const Text('连接时接管系统 HTTP 代理，断开时恢复'),
                value: s.autoSystemProxy,
                onChanged: (v) =>
                    controller.updateSettings(s.copyWith(autoSystemProxy: v)),
              ),
            ],
          ]),
          if (Platform.isWindows) ...[
            const SizedBox(height: 16),
            _sectionTitle(theme, '虚拟网卡 (TUN)'),
            _card(theme, [
              ListTile(
                dense: true,
                title: const Text('TUN 协议栈'),
                trailing: Row(
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    Text(
                      s.tunStack.label,
                      style:
                          TextStyle(color: theme.colorScheme.onSurfaceVariant),
                    ),
                    const SizedBox(width: 4),
                    Icon(
                      CupertinoIcons.chevron_right,
                      size: 15,
                      color: theme.colorScheme.onSurfaceVariant,
                    ),
                  ],
                ),
                onTap: () => _pickTunStack(context),
              ),
              _divider(theme),
              SwitchListTile.adaptive(
                dense: true,
                title: const Text('严格路由 (Strict Route)'),
                subtitle: const Text('强制所有流量经虚拟网卡，防止 DNS 泄漏'),
                value: s.tunStrictRoute,
                onChanged: (v) =>
                    controller.updateSettings(s.copyWith(tunStrictRoute: v)),
              ),
              _divider(theme),
              ListTile(
                dense: true,
                title: const Text('管理员权限状态'),
                subtitle: Text(
                  controller.isAdministrator
                      ? '已具备管理员权限'
                      : '普通权限（点击以管理员身份重启）',
                  style: TextStyle(
                    color: controller.isAdministrator
                        ? const Color(0xFF34C759)
                        : const Color(0xFFFF9500),
                  ),
                ),
                trailing: controller.isAdministrator
                    ? const Icon(
                        CupertinoIcons.checkmark_shield_fill,
                        size: 18,
                        color: Color(0xFF34C759),
                      )
                    : const Icon(
                        CupertinoIcons.shield,
                        size: 18,
                        color: Color(0xFFFF9500),
                      ),
                onTap: controller.isAdministrator
                    ? null
                    : () => _confirmRelaunchAdmin(context),
              ),
              _divider(theme),
              ListTile(
                dense: true,
                title: const Text('WinTUN 驱动状态'),
                subtitle: Text(
                  controller.hasWintunDriver ? '已就绪 (wintun.dll)' : '缺失',
                  style: TextStyle(
                    color: controller.hasWintunDriver
                        ? const Color(0xFF34C759)
                        : const Color(0xFFFF3B30),
                  ),
                ),
              ),
            ]),
            const SizedBox(height: 16),
            _sectionTitle(theme, 'Windows 桌面集成'),
            _card(theme, [
              SwitchListTile.adaptive(
                dense: true,
                title: const Text('关闭窗口时最小化到托盘'),
                subtitle: const Text('隐藏到系统托盘并自动压缩内存占用'),
                value: s.minimizeToTray,
                onChanged: (v) =>
                    controller.updateSettings(s.copyWith(minimizeToTray: v)),
              ),
              _divider(theme),
              SwitchListTile.adaptive(
                dense: true,
                title: const Text('轻量托盘模式'),
                subtitle: const Text('隐藏到托盘时销毁 UI 引擎，大幅降低后台内存'),
                value: s.lightweightMode,
                onChanged: s.minimizeToTray
                    ? (v) => controller
                        .updateSettings(s.copyWith(lightweightMode: v))
                    : null,
              ),
              _divider(theme),
              SwitchListTile.adaptive(
                dense: true,
                title: const Text('开机自动启动'),
                subtitle: const Text('开机静默启动到系统托盘'),
                value: s.launchAtStartup,
                onChanged: (v) async {
                  final ok = await controller.setLaunchAtStartup(v);
                  if (!ok && context.mounted) {
                    ScaffoldMessenger.of(context).showSnackBar(
                      const SnackBar(
                        content: Text('更新开机自启设置失败'),
                        behavior: SnackBarBehavior.floating,
                      ),
                    );
                  }
                },
              ),
              _divider(theme),
              SwitchListTile.adaptive(
                dense: true,
                title: const Text('启动时自动连接'),
                subtitle: const Text('打开 MHBOX 后自动连接上次节点'),
                value: s.autoConnectOnStartup,
                onChanged: (v) => controller
                    .updateSettings(s.copyWith(autoConnectOnStartup: v)),
              ),
              _divider(theme),
              ListTile(
                dense: true,
                title: const Text('复制终端代理命令'),
                subtitle: const Text('复制 PowerShell HTTP/HTTPS 代理环境变量'),
                trailing: const Icon(
                  CupertinoIcons.doc_on_doc,
                  size: 16,
                  color: Color(0xFF007AFF),
                ),
                onTap: () {
                  final cmd =
                      WindowsStartup.buildPowerShellProxyCommand(s.mixedPort);
                  Clipboard.setData(ClipboardData(text: cmd));
                  ScaffoldMessenger.of(context).showSnackBar(
                    const SnackBar(
                      content: Text('已复制 PowerShell 代理命令'),
                      behavior: SnackBarBehavior.floating,
                    ),
                  );
                },
              ),
              _divider(theme),
              ListTile(
                dense: true,
                title: const Text('创建桌面快捷方式'),
                subtitle: const Text('在桌面生成 MHBOX.lnk 快捷方式'),
                trailing: const Icon(
                  CupertinoIcons.arrow_up_right_square,
                  size: 16,
                  color: Color(0xFF007AFF),
                ),
                onTap: () async {
                  try {
                    final path = await controller.createDesktopShortcut();
                    if (context.mounted) {
                      ScaffoldMessenger.of(context).showSnackBar(
                        SnackBar(
                          content: Text('已创建快捷方式：$path'),
                          behavior: SnackBarBehavior.floating,
                        ),
                      );
                    }
                  } catch (e) {
                    if (context.mounted) {
                      ScaffoldMessenger.of(context).showSnackBar(
                        SnackBar(
                          content: Text('$e'),
                          behavior: SnackBarBehavior.floating,
                        ),
                      );
                    }
                  }
                },
              ),
            ]),
          ] else ...[
            const SizedBox(height: 16),
            _sectionTitle(theme, 'Android VPN'),
            _card(theme, const [
              ListTile(
                dense: true,
                leading: IosIconBadge(
                  icon: CupertinoIcons.shield_lefthalf_fill,
                  color: Color(0xFF5856D6),
                ),
                title: Text('运行模式'),
                subtitle: Text('Android VpnService (hev-socks5-tunnel + sing-box)'),
              ),
            ]),
          ],
          const SizedBox(height: 16),
          _sectionTitle(theme, '测试与外观'),
          _card(theme, [
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.speedometer,
                color: Color(0xFF34C759),
              ),
              title: const Text('真连接测试 URL'),
              subtitle: Text(
                s.testUrl,
                maxLines: 1,
                overflow: TextOverflow.ellipsis,
              ),
              trailing: Icon(
                CupertinoIcons.chevron_right,
                size: 15,
                color: theme.colorScheme.onSurfaceVariant,
              ),
              onTap: () => _editTextSetting(
                context,
                title: '真连接测试 URL',
                currentValue: s.testUrl,
                onSave: (v) =>
                    controller.updateSettings(s.copyWith(testUrl: v)),
              ),
            ),
            _divider(theme),
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.paintbrush_fill,
                color: Color(0xFF5856D6),
              ),
              title: const Text('外观主题'),
              trailing: Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  Text(
                    s.themeMode.label,
                    style: TextStyle(color: theme.colorScheme.onSurfaceVariant),
                  ),
                  const SizedBox(width: 4),
                  Icon(
                    CupertinoIcons.chevron_right,
                    size: 15,
                    color: theme.colorScheme.onSurfaceVariant,
                  ),
                ],
              ),
              onTap: () => _pickThemeMode(context),
            ),
          ]),
          const SizedBox(height: 16),
          _sectionTitle(theme, '内核与更新'),
          _card(theme, [
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.gear_alt_fill,
                color: Color(0xFF8E8E93),
              ),
              title: const Text('sing-box 版本'),
              subtitle: Text(controller.coreVersion),
            ),
            _divider(theme),
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.folder_fill,
                color: Color(0xFF007AFF),
              ),
              title: const Text('内核路径'),
              subtitle: Text(
                controller.corePath ?? '未检测到 sing-box 内核',
                style: const TextStyle(fontSize: 11.5),
              ),
            ),
            _divider(theme),
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.globe,
                color: Color(0xFF34C759),
              ),
              title: const Text('中国大陆规则集'),
              subtitle: Text(
                controller.ruleSetPaths.isReady
                    ? '已就绪 (geosite-cn / geoip-cn)'
                    : '缺失（请在「配置」页点击更新）',
                style: TextStyle(
                  color: controller.ruleSetPaths.isReady
                      ? const Color(0xFF34C759)
                      : const Color(0xFFFF9500),
                ),
              ),
            ),
            _divider(theme),
            SwitchListTile.adaptive(
              dense: true,
              secondary: const IosIconBadge(
                icon: CupertinoIcons.doc_text_fill,
                color: Color(0xFFFF9500),
              ),
              title: const Text('详细内核日志 (Info)'),
              subtitle: const Text('仅排错时开启，关闭可显著降低 CPU 与内存占用'),
              value: s.verboseLog,
              onChanged: (v) =>
                  controller.updateSettings(s.copyWith(verboseLog: v)),
            ),
            if (Platform.isAndroid) ...[
              _divider(theme),
              ListTile(
                dense: true,
                leading: const IosIconBadge(
                  icon: CupertinoIcons.arrow_up_circle_fill,
                  color: Color(0xFF007AFF),
                ),
                title: const Text('检查更新'),
                subtitle: Text(
                  controller.isDownloadingUpdate
                      ? '正在下载更新 (${(controller.updateProgress * 100).round()}%)...'
                      : (controller.isCheckingUpdate
                          ? '正在检查 GitHub 最新版本...'
                          : (controller.availableUpdate != null
                              ? '发现新版本 v${controller.availableUpdate!.version}，点击立即更新'
                              : '当前已是最新版本 v${controller.appVersion}')),
                  style: TextStyle(
                    color: controller.availableUpdate != null
                        ? const Color(0xFF007AFF)
                        : null,
                  ),
                ),
                trailing: controller.isCheckingUpdate ||
                        controller.isDownloadingUpdate
                    ? const CupertinoActivityIndicator(radius: 8)
                    : Icon(
                        CupertinoIcons.chevron_right,
                        size: 15,
                        color: theme.colorScheme.onSurfaceVariant,
                      ),
                onTap: controller.isCheckingUpdate ||
                        controller.isDownloadingUpdate
                    ? null
                    : () async {
                        if (controller.availableUpdate == null) {
                          final msg = await controller.checkForUpdates();
                          if (context.mounted && msg != null) {
                            ScaffoldMessenger.of(context).showSnackBar(
                              SnackBar(
                                content: Text(msg),
                                behavior: SnackBarBehavior.floating,
                              ),
                            );
                          }
                        }
                        final info = controller.availableUpdate;
                        if (info != null && context.mounted) {
                          final confirmed = await showDialog<bool>(
                            context: context,
                            builder: (ctx) => AlertDialog(
                              title: Text('发现新版本 v${info.version}'),
                              content: SingleChildScrollView(
                                child: Text(
                                  info.notes.isNotEmpty
                                      ? info.notes
                                      : '包含最新功能优化与 Bug 修复，点击立即下载并覆盖升级。',
                                ),
                              ),
                              actions: [
                                TextButton(
                                  onPressed: () => Navigator.pop(ctx, false),
                                  child: const Text('稍后'),
                                ),
                                FilledButton(
                                  onPressed: () => Navigator.pop(ctx, true),
                                  child: const Text('立即更新'),
                                ),
                              ],
                            ),
                          );
                          if (confirmed == true) {
                            final msg =
                                await controller.downloadAndInstallUpdate();
                            if (context.mounted) {
                              ScaffoldMessenger.of(context).showSnackBar(
                                SnackBar(
                                  content: Text(msg),
                                  behavior: SnackBarBehavior.floating,
                                ),
                              );
                            }
                          }
                        }
                      },
              ),
            ],
            _divider(theme),
            ListTile(
              dense: true,
              leading: const IosIconBadge(
                icon: CupertinoIcons.paperplane_fill,
                color: Color(0xFF007AFF),
              ),
              title: const Text('关于 MHBOX'),
              subtitle: Text(
                'Flutter + sing-box 类 Shadowrocket 极简客户端 v${controller.appVersion}',
              ),
            ),
          ]),
        ],
      ),
    );
  }

  Widget _sectionTitle(ThemeData theme, String title) {
    return Padding(
      padding: const EdgeInsets.fromLTRB(6, 0, 6, 6),
      child: Text(
        title,
        style: TextStyle(
          fontSize: 12,
          fontWeight: FontWeight.w600,
          color: theme.colorScheme.onSurfaceVariant,
        ),
      ),
    );
  }

  Widget _card(ThemeData theme, List<Widget> children) {
    return Container(
      decoration: BoxDecoration(
        color: theme.cardColor,
        borderRadius: BorderRadius.circular(14),
      ),
      child: Column(children: children),
    );
  }

  Widget _divider(ThemeData theme) {
    return Divider(height: 0.5, indent: 16, color: theme.dividerColor);
  }
}
