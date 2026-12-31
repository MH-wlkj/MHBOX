import 'dart:io';

import 'package:flutter/services.dart';

/// 与 Windows 原生 runner (`mhbox/desktop`) 通信的桌面集成桥接服务。
/// 支持系统托盘菜单联动、窗口显隐、深色标题栏同步、工作集内存压缩与优雅退出。
class DesktopBridge {
  static const MethodChannel _channel = MethodChannel('mhbox/desktop');

  static void init({
    required void Function(String action, String? value) onTrayAction,
    required void Function(bool visible) onWindowVisibilityChanged,
  }) {
    if (!Platform.isWindows) return;
    _channel.setMethodCallHandler((call) async {
      switch (call.method) {
        case 'onTrayAction':
          final args = call.arguments;
          if (args is Map) {
            final action = args['action']?.toString() ?? '';
            final value = args['value']?.toString();
            if (action.isNotEmpty) {
              onTrayAction(action, value);
            }
          }
        case 'onWindowVisibilityChanged':
          final visible = call.arguments == true;
          onWindowVisibilityChanged(visible);
      }
    });
  }

  static Future<void> updateTrayState({
    required bool isConnected,
    required String routingMode,
    required bool tunMode,
    required String tooltip,
    required bool minimizeToTray,
    required bool lightweightMode,
    required int mixedPort,
  }) async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('updateTrayState', {
        'isConnected': isConnected,
        'routingMode': routingMode,
        'tunMode': tunMode,
        'tooltip': tooltip,
        'minimizeToTray': minimizeToTray,
        'lightweightMode': lightweightMode,
        'mixedPort': mixedPort,
      });
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {
      // 忽略偶发通信异常
    }
  }

  static Future<void> notifyReady() async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('notifyReady');
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {}
  }

  static Future<void> finishBackgroundAction() async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('finishBackgroundAction');
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {}
  }

  static Future<void> setTitleBarDark(bool isDark) async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('setTitleBarDark', {'isDark': isDark});
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {}
  }

  static Future<void> trimMemory() async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('trimMemory');
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {}
  }

  static Future<void> showWindow() async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('showWindow');
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {}
  }

  static Future<void> hideToTray() async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('hideToTray');
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {}
  }

  static Future<void> confirmExit() async {
    if (!Platform.isWindows) return;
    try {
      await _channel.invokeMethod<void>('confirmExit');
    } on MissingPluginException {
      // 单测环境忽略
    } catch (_) {}
  }
}
