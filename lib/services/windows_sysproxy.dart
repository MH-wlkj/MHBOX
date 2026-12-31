import 'dart:io';

/// Windows 系统代理设置工具（通过注册表 + WinINet 广播刷新）。
class WindowsSysProxy {
  static const String _regKey =
      r'HKCU\Software\Microsoft\Windows\CurrentVersion\Internet Settings';
  static const String _proxyOverride =
      'localhost;127.*;10.*;172.16.*;172.17.*;172.18.*;172.19.*;'
      '172.20.*;172.21.*;172.22.*;172.23.*;172.24.*;172.25.*;'
      '172.26.*;172.27.*;172.28.*;172.29.*;172.30.*;172.31.*;'
      '192.168.*;<local>';

  /// 启用系统 HTTP 代理并刷新 WinINet 设置。
  static Future<void> enable(String host, int port) async {
    if (!Platform.isWindows) return;
    await _regAdd('ProxyServer', 'REG_SZ', '$host:$port');
    await _regAdd('ProxyOverride', 'REG_SZ', _proxyOverride);
    await _regAdd('ProxyEnable', 'REG_DWORD', '1');
    await _notifyWinINet();
  }

  /// 关闭系统代理并刷新 WinINet 设置。
  static Future<void> disable() async {
    if (!Platform.isWindows) return;
    await _regAdd('ProxyEnable', 'REG_DWORD', '0');
    await _notifyWinINet();
  }

  /// 仅当当前系统代理仍指向本应用管理的端口时将其关闭，避免误关其他代理软件。
  static Future<void> disableIfManaged(Set<int> ports) async {
    if (!Platform.isWindows) return;
    try {
      final result = await Process.run('reg.exe', ['query', _regKey]);
      if (result.exitCode != 0) return;
      final out = result.stdout.toString();
      final enableMatch =
          RegExp(r'ProxyEnable\s+REG_DWORD\s+0x([0-9a-fA-F]+)').firstMatch(out);
      final enabled = enableMatch != null &&
          int.tryParse(enableMatch.group(1)!, radix: 16) == 1;
      if (!enabled) return;

      final serverMatch =
          RegExp(r'ProxyServer\s+REG_SZ\s+([^\r\n]+)').firstMatch(out);
      final server = serverMatch?.group(1)?.trim() ?? '';
      final portMatch = RegExp(r'^127\.0\.0\.1:(\d+)$').firstMatch(server);
      if (portMatch == null) return;
      final port = int.tryParse(portMatch.group(1)!);
      if (port == null) return;

      final isManagedPort =
          ports.contains(port) || (port >= 17780 && port <= 17799);
      if (isManagedPort) {
        await disable();
      }
    } catch (_) {
      // 忽略查询异常
    }
  }

  static Future<void> _regAdd(String name, String type, String value) async {
    await Process.run('reg.exe', [
      'add',
      _regKey,
      '/v',
      name,
      '/t',
      type,
      '/d',
      value,
      '/f',
    ]);
  }

  /// 调用 wininet.dll 的 InternetSetOption 通知浏览器和系统代理设置已变更。
  static Future<void> _notifyWinINet() async {
    const script = r'''
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class WinINetHelper {
  [DllImport("wininet.dll", SetLastError = true)]
  public static extern bool InternetSetOption(IntPtr hInternet, int dwOption, IntPtr lpBuffer, int dwBufferLength);
}
"@
[WinINetHelper]::InternetSetOption([IntPtr]::Zero, 39, [IntPtr]::Zero, 0) | Out-Null
[WinINetHelper]::InternetSetOption([IntPtr]::Zero, 37, [IntPtr]::Zero, 0) | Out-Null
''';
    await Process.run(
      'powershell.exe',
      ['-NoProfile', '-NonInteractive', '-Command', script],
    );
  }
}
