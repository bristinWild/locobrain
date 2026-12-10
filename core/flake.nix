{
  description = "LocoBrain Core - Logos core module: memory, chats and the agent door, with or without a window";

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
