import 'dart:ui';

import 'package:material_ui/material_ui.dart';

import 'models/app_settings.dart';
import 'services/desktop_bridge.dart';
import 'state/app_controller.dart';
import 'ui/main_shell.dart';

void main(List<String> args) {
  WidgetsFlutterBinding.ensureInitialized();
  // 收紧图像缓存上限，进一步降低前台与切换页面的内存开销
  PaintingBinding.instance.imageCache.maximumSize = 20;
  PaintingBinding.instance.imageCache.maximumSizeBytes = 8 << 20;

  final autoConnect = args.contains('--auto-connect');
  final startMinimized = args.contains('--minimized');
  final isReattach = args.contains('--reattach');
  final backgroundOnly = args.contains('--background-only');
  runApp(Proxy778App(
    autoConnect: autoConnect,
    startMinimized: startMinimized,
    isReattach: isReattach,
    backgroundOnly: backgroundOnly,
  ));
}

/// MHBOX 应用根组件。
class Proxy778App extends StatefulWidget {
  const Proxy778App({
    super.key,
    this.autoConnect = false,
    this.startMinimized = false,
    this.isReattach = false,
    this.backgroundOnly = false,
  });

  final bool autoConnect;
  final bool startMinimized;
  final bool isReattach;
  final bool backgroundOnly;

  @override
  State<Proxy778App> createState() => _Proxy778AppState();
}

class _Proxy778AppState extends State<Proxy778App> with WidgetsBindingObserver {
  late final AppController _controller;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _controller = AppController();
    _controller.init(
      autoConnect: widget.autoConnect,
      startMinimized: widget.startMinimized,
      isReattach: widget.isReattach,
      backgroundOnly: widget.backgroundOnly,
    );
  }

  @override
  void didChangePlatformBrightness() {
    _syncTitleBarBrightness(_controller.themeModeNotifier.value);
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    _controller.onAppLifecycleChanged(state);
  }

  void _syncTitleBarBrightness(AppThemeMode mode) {
    final isDark = mode == AppThemeMode.dark ||
        (mode == AppThemeMode.system &&
            PlatformDispatcher.instance.platformBrightness == Brightness.dark);
    DesktopBridge.setTitleBarDark(isDark);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _controller.dispose();
    super.dispose();
  }

  ThemeData _buildTheme(Brightness brightness) {
    final isDark = brightness == Brightness.dark;
    const primary = Color(0xFF007AFF);
    final scaffoldBg =
        isDark ? const Color(0xFF000000) : const Color(0xFFF2F2F7);
    final cardColor =
        isDark ? const Color(0xFF1C1C1E) : const Color(0xFFFFFFFF);
    final barColor =
        isDark ? const Color(0xFF161618) : const Color(0xFFFFFFFF);
    final dividerColor =
        isDark ? const Color(0xFF303034) : const Color(0xFFE5E5EA);

    final colorScheme = ColorScheme.fromSeed(
      seedColor: primary,
      brightness: brightness,
      primary: primary,
      surface: cardColor,
    );

    return ThemeData(
      useMaterial3: true,
      brightness: brightness,
      colorScheme: colorScheme,
      scaffoldBackgroundColor: scaffoldBg,
      cardColor: cardColor,
      dividerColor: dividerColor,
      appBarTheme: AppBarTheme(
        backgroundColor: barColor,
        surfaceTintColor: Colors.transparent,
        elevation: 0,
        scrolledUnderElevation: 0,
        centerTitle: false,
        iconTheme: const IconThemeData(color: primary),
        actionsIconTheme: const IconThemeData(color: primary),
        shape: Border(
          bottom: BorderSide(color: dividerColor, width: 0.5),
        ),
        titleTextStyle: TextStyle(
          color: isDark ? Colors.white : const Color(0xFF14161C),
          fontSize: 19,
          fontWeight: FontWeight.w700,
        ),
      ),
      navigationBarTheme: NavigationBarThemeData(
        backgroundColor: barColor,
        indicatorColor:
            isDark ? primary.withValues(alpha: 0.25) : const Color(0xFFE8F2FF),
        height: 62,
        iconTheme: WidgetStateProperty.resolveWith((states) {
          final selected = states.contains(WidgetState.selected);
          return IconThemeData(
            size: 22,
            color: selected
                ? primary
                : (isDark ? const Color(0xFF8E8E93) : const Color(0xFF868A94)),
          );
        }),
        labelTextStyle: WidgetStateProperty.resolveWith((states) {
          final selected = states.contains(WidgetState.selected);
          return TextStyle(
            fontSize: 11,
            fontWeight: selected ? FontWeight.w600 : FontWeight.w500,
            color: selected
                ? primary
                : (isDark ? const Color(0xFF8E8E93) : const Color(0xFF868A94)),
          );
        }),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    return ValueListenableBuilder<AppThemeMode>(
      valueListenable: _controller.themeModeNotifier,
      builder: (context, themeMode, _) {
        _syncTitleBarBrightness(themeMode);
        return MaterialApp(
          title: 'MHBOX',
          debugShowCheckedModeBanner: false,
          themeMode: themeMode.flutterThemeMode,
          theme: _buildTheme(Brightness.light),
          darkTheme: _buildTheme(Brightness.dark),
          home: MainShell(controller: _controller),
        );
      },
    );
  }
}
