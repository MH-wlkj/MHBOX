import 'dart:io';

/// Windows 开机自启、桌面快捷方式与终端代理命令工具。
class WindowsStartup {
  static const String _runKey =
      r'HKCU\Software\Microsoft\Windows\CurrentVersion\Run';
  static const String _valueName = 'MHBOX';

  /// 检测是否已配置开机自动启动。
  static Future<bool> isLaunchAtStartupEnabled() async {
    if (!Platform.isWindows) return false;
    try {
      final result = await Process.run(
        'reg.exe',
        ['query', _runKey, '/v', _valueName],
      );
      return result.exitCode == 0;
    } catch (_) {
      return false;
    }
  }

  /// 设置开机自动启动（静默最小化到系统托盘）。
  static Future<bool> setLaunchAtStartup(bool enabled) async {
    if (!Platform.isWindows) return false;
    try {
      if (enabled) {
        final exe = Platform.resolvedExecutable;
        final result = await Process.run('reg.exe', [
          'add',
          _runKey,
          '/v',
          _valueName,
          '/t',
          'REG_SZ',
          '/d',
          '"$exe" --minimized',
          '/f',
        ]);
        return result.exitCode == 0;
      } else {
        final result = await Process.run('reg.exe', [
          'delete',
          _runKey,
          '/v',
          _valueName,
          '/f',
        ]);
        // 键本来就不存在时 exitCode 可能非 0，复核确认已不存在
        return result.exitCode == 0 || !await isLaunchAtStartupEnabled();
      }
    } catch (_) {
      return false;
    }
  }

  /// 在桌面创建指向当前 MHBOX.exe 的快捷方式。
  static Future<String> createDesktopShortcut({String? targetExePath}) async {
    if (!Platform.isWindows) {
      throw UnsupportedError('仅支持 Windows 平台创建桌面快捷方式');
    }
    final exe = (targetExePath ?? Platform.resolvedExecutable)
        .replaceAll("'", "''");
    final workDir = File(targetExePath ?? Platform.resolvedExecutable)
        .parent
        .path
        .replaceAll("'", "''");
    final script = "\$exe = '$exe'\n"
        "\$workDir = '$workDir'\n"
        r'''
$desktop = [Environment]::GetFolderPath('Desktop')
$lnkPath = Join-Path $desktop 'MHBOX.lnk'
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($lnkPath)
$shortcut.TargetPath = $exe
$shortcut.WorkingDirectory = $workDir
$shortcut.IconLocation = "$exe,0"
$shortcut.Description = 'MHBOX'
$shortcut.Save()
Write-Output $lnkPath
''';
    final result = await Process.run(
      'powershell.exe',
      ['-NoProfile', '-NonInteractive', '-Command', script],
    );
    if (result.exitCode != 0) {
      throw StateError('创建桌面快捷方式失败：${result.stderr}');
    }
    return result.stdout.toString().trim();
  }

  /// 生成适用于 PowerShell 的临时终端代理环境变量命令。
  static String buildPowerShellProxyCommand(int port) {
    return '\$env:HTTP_PROXY="http://127.0.0.1:$port"; '
        '\$env:HTTPS_PROXY="http://127.0.0.1:$port"';
  }
}
