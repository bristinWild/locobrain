{
  description = "LocoBrain Core - Logos core module (skeleton for 0.4.0)";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.4.0";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
