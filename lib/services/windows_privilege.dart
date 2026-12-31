import 'dart:io';

/// 缺少虚拟网卡模式所需的管理员权限异常。
class PrivilegeRequiredException implements Exception {
  const PrivilegeRequiredException(this.message);

  final String message;

  @override
  String toString() => message;
}

/// Windows 管理员权限检测与 UAC 提权重启工具。
class WindowsPrivilege {
  /// 检测当前进程是否以管理员权限运行。
  static Future<bool> isAdministrator() async {
    if (!Platform.isWindows) return true;
    try {
      final result = await Process.run('net.exe', ['session']);
      return result.exitCode == 0;
    } catch (_) {
      return false;
    }
  }

  /// 通过 UAC 请求以管理员身份重新启动当前应用。
  static Future<bool> relaunchAsAdmin({bool autoConnect = false}) async {
    if (!Platform.isWindows) return false;
    final exePath = Platform.resolvedExecutable.replaceAll("'", "''");
    final argClause =
        autoConnect ? " -ArgumentList '--auto-connect'" : '';
    final command =
        "Start-Process -FilePath '$exePath' -Verb RunAs$argClause";
    try {
      final result = await Process.run(
        'powershell.exe',
        ['-NoProfile', '-NonInteractive', '-Command', command],
      );
      return result.exitCode == 0;
    } catch (_) {
      return false;
    }
  }
}
