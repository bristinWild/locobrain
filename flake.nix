{
  description = "LocoBrain - Logos ui_qml module (C++ backend + QML view): a private assistant with project memory";

  inputs = {
    # The 0.3 builder generation: what Basecamp 0.4 loads (same pin as Forumer 0.3.0).
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.2";

    # No module inputs: LocoBrain has no build-time dependencies.
    # AI Gateway (ai_gateway_core) is called at runtime through
    # logos.callModuleAsync, and its absence is handled in the UI
    # (see docs/DEVELOPMENT.md, section 3).
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
