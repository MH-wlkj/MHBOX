import 'package:flutter_test/flutter_test.dart';
import 'package:proxy_778/models/app_settings.dart';
import 'package:proxy_778/models/routing_rule.dart';
import 'package:proxy_778/services/singbox_config_builder.dart';

void main() {
  test('无节点直连模式生成合法配置', () {
    final config = SingBoxConfigBuilder.build(
      selectedNode: null,
      settings: const AppSettings(routingMode: GlobalRoutingMode.direct),
      rules: RoutingRule.defaultPreset(),
    );
    expect(config['route']['final'], 'direct');
    expect(config['route']['default_domain_resolver'], 'dns_local');
  });
}
