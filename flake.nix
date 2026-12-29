{
  description = "Homelab Display firmware development";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/6b316287bae2ee04c9b93c8c858d930fd07d7338";
  inputs.cube-u5 = {
    url = "github:STMicroelectronics/STM32CubeU5/v1.9.0";
    flake = false;
  };
  # The CubeU5 archive omits the CMSIS device submodule. Match its gitlink.
  inputs.cmsis-u5 = {
    url = "github:STMicroelectronics/cmsis_device_u5/624374fa1e21ca195d6f2102ac0caaa50d0ea4c8";
    flake = false;
  };

  outputs =
    {
      nixpkgs,
      cube-u5,
      cmsis-u5,
      ...
    }:
    let
      pkgs = import nixpkgs {
        system = "x86_64-linux";
        config.allowUnfreePredicate = pkg: nixpkgs.lib.getName pkg == "stm32cubemx";
      };
      buildEnv = {
        packages = with pkgs; [
          gcc-arm-embedded
          cmake
          ninja
        ];
        STM32CUBE_U5 = cube-u5.outPath;
        CMSIS_DEVICE_U5 = cmsis-u5.outPath;
        CMAKE_GENERATOR = "Ninja";
        CMAKE_EXPORT_COMPILE_COMMANDS = "ON";
      };

      devTools = with pkgs; [
        stm32cubemx
        ccache
        clang-tools
        cppcheck
        cmake-format
        gcovr
        nixfmt
        (python3.withPackages (ps: [
          ps.pyelftools
          ps.pyserial
        ]))
      ];
      mkDevShell =
        extraPackages:
        pkgs.mkShell (
          buildEnv
          // {
            packages = buildEnv.packages ++ devTools ++ extraPackages;
          }
        );
    in
    {
      formatter.x86_64-linux = pkgs.nixfmt;
      devShells.x86_64-linux = {
        build = pkgs.mkShellNoCC buildEnv;
        default = mkDevShell [ ];
        hardware = mkDevShell [
          pkgs.openocd
          pkgs.stlink
          pkgs.usbutils
          pkgs.picocom
        ];
        simulator = mkDevShell [
          pkgs.pkg-config
          pkgs.SDL2
        ];
      };
    };
}
