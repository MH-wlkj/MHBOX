import 'package:material_ui/material_ui.dart';

/// 全局路由模式（对应 Shadowrocket 的「配置 / 代理 / 直连」）。
enum GlobalRoutingMode {
  config,
  proxy,
  direct;

  String get label {
    switch (this) {
      case GlobalRoutingMode.config:
        return '配置';
      case GlobalRoutingMode.proxy:
        return '代理';
      case GlobalRoutingMode.direct:
        return '直连';
    }
  }

  String get description {
    switch (this) {
      case GlobalRoutingMode.config:
        return '根据规则与国内分流自动判断';
      case GlobalRoutingMode.proxy:
        return '全部流量走选中节点（含国内）';
      case GlobalRoutingMode.direct:
        return '全部流量本地直连';
    }
  }

  static GlobalRoutingMode fromName(String value) {
    for (final m in GlobalRoutingMode.values) {
      if (m.name == value) return m;
    }
    return GlobalRoutingMode.config;
  }
}

/// 虚拟网卡（TUN）协议栈类型。
enum TunStack {
  mixed,
  system,
  gvisor;

  String get label {
    switch (this) {
      case TunStack.mixed:
        return '混合 (Mixed)';
      case TunStack.system:
        return '系统 (System)';
      case TunStack.gvisor:
        return 'gVisor';
    }
  }

  static TunStack fromName(String value) {
    for (final s in TunStack.values) {
      if (s.name == value) return s;
    }
    return TunStack.mixed;
  }
}

/// 应用主题模式。
enum AppThemeMode {
  system,
  light,
  dark;

  String get label {
    switch (this) {
      case AppThemeMode.system:
        return '跟随系统';
      case AppThemeMode.light:
        return '浅色';
      case AppThemeMode.dark:
        return '深色';
    }
  }

  ThemeMode get flutterThemeMode {
    switch (this) {
      case AppThemeMode.system:
        return ThemeMode.system;
      case AppThemeMode.light:
        return ThemeMode.light;
      case AppThemeMode.dark:
        return ThemeMode.dark;
    }
  }

  static AppThemeMode fromName(String value) {
    for (final t in AppThemeMode.values) {
      if (t.name == value) return t;
    }
    return AppThemeMode.system;
  }
}

/// 应用偏好设置模型。
class AppSettings {
  const AppSettings({
    this.routingMode = GlobalRoutingMode.config,
    this.tunMode = false,
    this.mixedPort = 17780,
    this.clashApiPort = 17781,
    this.autoSystemProxy = true,
    this.bypassCn = true,
    this.verboseLog = false,
    this.minimizeToTray = true,
    this.lightweightMode = true,
    this.autoConnectOnStartup = false,
    this.launchAtStartup = false,
    this.testUrl = 'http://cp.cloudflare.com/generate_204',
    this.themeMode = AppThemeMode.system,
    this.tunStack = TunStack.mixed,
    this.tunStrictRoute = true,
    this.tunMtu = 9000,
  });

  final GlobalRoutingMode routingMode;
  final bool tunMode;
  final int mixedPort;
  final int clashApiPort;
  final bool autoSystemProxy;
  final bool bypassCn;
  final bool verboseLog;
  final bool minimizeToTray;
  final bool lightweightMode;
  final bool autoConnectOnStartup;
  final bool launchAtStartup;
  final String testUrl;
  final AppThemeMode themeMode;
  final TunStack tunStack;
  final bool tunStrictRoute;
  final int tunMtu;

  AppSettings copyWith({
    GlobalRoutingMode? routingMode,
    bool? tunMode,
    int? mixedPort,
    int? clashApiPort,
    bool? autoSystemProxy,
    bool? bypassCn,
    bool? verboseLog,
    bool? minimizeToTray,
    bool? lightweightMode,
    bool? autoConnectOnStartup,
    bool? launchAtStartup,
    String? testUrl,
    AppThemeMode? themeMode,
    TunStack? tunStack,
    bool? tunStrictRoute,
    int? tunMtu,
  }) {
    return AppSettings(
      routingMode: routingMode ?? this.routingMode,
      tunMode: tunMode ?? this.tunMode,
      mixedPort: mixedPort ?? this.mixedPort,
      clashApiPort: clashApiPort ?? this.clashApiPort,
      autoSystemProxy: autoSystemProxy ?? this.autoSystemProxy,
      bypassCn: bypassCn ?? this.bypassCn,
      verboseLog: verboseLog ?? this.verboseLog,
      minimizeToTray: minimizeToTray ?? this.minimizeToTray,
      lightweightMode: lightweightMode ?? this.lightweightMode,
      autoConnectOnStartup: autoConnectOnStartup ?? this.autoConnectOnStartup,
      launchAtStartup: launchAtStartup ?? this.launchAtStartup,
      testUrl: testUrl ?? this.testUrl,
      themeMode: themeMode ?? this.themeMode,
      tunStack: tunStack ?? this.tunStack,
      tunStrictRoute: tunStrictRoute ?? this.tunStrictRoute,
      tunMtu: tunMtu ?? this.tunMtu,
    );
  }

  Map<String, dynamic> toJson() {
    return {
      'routingMode': routingMode.name,
      'tunMode': tunMode,
      'mixedPort': mixedPort,
      'clashApiPort': clashApiPort,
      'autoSystemProxy': autoSystemProxy,
      'bypassCn': bypassCn,
      'verboseLog': verboseLog,
      'minimizeToTray': minimizeToTray,
      'lightweightMode': lightweightMode,
      'autoConnectOnStartup': autoConnectOnStartup,
      'launchAtStartup': launchAtStartup,
      'testUrl': testUrl,
      'themeMode': themeMode.name,
      'tunStack': tunStack.name,
      'tunStrictRoute': tunStrictRoute,
      'tunMtu': tunMtu,
    };
  }

  factory AppSettings.fromJson(Map<String, dynamic> json) {
    final rawMode = json['routingMode'] as String? ?? 'config';
    // 向后兼容旧版 state.json：将 routingMode='tun' 平滑迁移为 config + tunMode=true
    final isLegacyTun = rawMode == 'tun';
    return AppSettings(
      routingMode: isLegacyTun
          ? GlobalRoutingMode.config
          : GlobalRoutingMode.fromName(rawMode),
      tunMode: isLegacyTun ? true : (json['tunMode'] as bool? ?? false),
      mixedPort: (json['mixedPort'] as num?)?.toInt() ?? 17780,
      clashApiPort: (json['clashApiPort'] as num?)?.toInt() ?? 17781,
      autoSystemProxy: json['autoSystemProxy'] as bool? ?? true,
      bypassCn: json['bypassCn'] as bool? ?? true,
      verboseLog: json['verboseLog'] as bool? ?? false,
      minimizeToTray: json['minimizeToTray'] as bool? ?? true,
      lightweightMode: json['lightweightMode'] as bool? ?? true,
      autoConnectOnStartup: json['autoConnectOnStartup'] as bool? ?? false,
      launchAtStartup: json['launchAtStartup'] as bool? ?? false,
      testUrl: json['testUrl'] as String? ?? 'http://cp.cloudflare.com/generate_204',
      themeMode: AppThemeMode.fromName(json['themeMode'] as String? ?? 'system'),
      tunStack: TunStack.fromName(json['tunStack'] as String? ?? 'mixed'),
      tunStrictRoute: json['tunStrictRoute'] as bool? ?? true,
      tunMtu: (json['tunMtu'] as num?)?.toInt() ?? 9000,
    );
  }
}
