{
  description = "LocoBrain - Logos ui_qml module (C++ backend + QML view): a private assistant with project memory";

  inputs = {
    # 0.4.0: the first builder with "backend": "module" (LocoBrain 0.1.3+, see
    # docs/DEVELOPMENT.md, section 9). Basecamp 0.4.1 runs module backends.
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.4.0";

    # No module inputs. AI Gateway (ai_gateway_core) is a dependency, but its
    # source isn't published: its contract is vendored in
    # contracts/ai_gateway_core.lidl (metadata.json, dependency_overrides),
    # which is all the builder needs to generate the typed wrapper.
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
