{
  description = "Homelab Display firmware development";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/6b316287bae2ee04c9b93c8c858d930fd07d7338";
  inputs.lvgl = {
    url = "github:lvgl/lvgl/v9.3.0";
    flake = false;
  };
  inputs.core-json = {
    url = "github:FreeRTOS/coreJSON/v3.3.1";
    flake = false;
  };
  inputs.cube-u5 = {
    url = "github:STMicroelectronics/STM32CubeU5/v1.9.0";
    flake = false;
  };
  # The CubeU5 archive omits the CMSIS device submodule. Match its gitlink.
  inputs.cmsis-u5 = {
    url = "github:STMicroelectronics/cmsis_device_u5/624374fa1e21ca195d6f2102ac0caaa50d0ea4c8";
    flake = false;
  };
  inputs.hal-u5 = {
    url = "github:STMicroelectronics/stm32u5xx_hal_driver/2552682ee5a0d6f826a6435750fc9267be65868b";
    flake = false;
  };
  # Match the STM32CubeU5 BSP example's display and touch submodules.
  inputs.dk2-bsp = {
    url = "github:STMicroelectronics/stm32u5g9j-dk2-bsp/30d203dbbab42b8dd4bed5f04c1df12455324e1c";
    flake = false;
  };
  inputs.bsp-common = {
    url = "github:STMicroelectronics/stm32-bsp-Common/cf3581ba46e88944b604f6961505559b9efdac56";
    flake = false;
  };
  inputs.gt911 = {
    url = "github:STMicroelectronics/stm32-gt911/09249dc65e7947b9a3093b14ab8fcaab6feae419";
    flake = false;
  };
  inputs.rk050hr18 = {
    url = "github:STMicroelectronics/stm32-rk050hr18/acc765cf831ae24faf5c596ba324efc3c08a2644";
    flake = false;
  };

  # Match the submodule revisions used by the NUCLEO-N657X0-Q echo server.
  inputs.cube-n6 = {
    url = "github:STMicroelectronics/STM32CubeN6/v1.4.1";
    flake = false;
  };
  inputs.cmsis-n6 = {
    url = "github:STMicroelectronics/cmsis-device-n6/81fe2fe8d576ec4c55be308ac4504bd580e498e6";
    flake = false;
  };
  inputs.hal-n6 = {
    url = "github:STMicroelectronics/stm32n6xx-hal-driver/d88071ed0adc1991a5daed6f20ab311f80bb33b7";
    flake = false;
  };
  inputs.lan8742 = {
    url = "github:STMicroelectronics/stm32-lan8742/9f365d062b3cfae33859acd50e5df932e815b76a";
    flake = false;
  };
  inputs.netxduo = {
    url = "github:STMicroelectronics/stm32-mw-netxduo/b69efb70496e1c45f15a2bdcd2571ca714cd9b2d";
    flake = false;
  };
  inputs.threadx = {
    url = "github:STMicroelectronics/stm32-mw-threadx/b44bdbbbb5a9e4fb56728d2932236564c89db29a";
    flake = false;
  };

  outputs =
    inputs@{
      nixpkgs,
      cube-u5,
      cmsis-u5,
      hal-u5,
      ...
    }:
    let
      pkgs = import nixpkgs {
        system = "x86_64-linux";
        config.allowUnfreePredicate =
          pkg:
          builtins.elem (nixpkgs.lib.getName pkg) [
            "stm32cubemx"
            "stm32cubeprogrammer"
          ];
      };
      programmer = pkgs.callPackage ./nix/stm32cubeprogrammer.nix { };
      buildEnv = {
        packages = with pkgs; [
          gcc-arm-embedded
          cmake
          ninja
        ];
        STM32CUBE_U5 = cube-u5.outPath;
        CMSIS_DEVICE_U5 = cmsis-u5.outPath;
        STM32_HAL_U5 = hal-u5.outPath;
        CORE_JSON = inputs.core-json.outPath;
        LVGL = inputs.lvgl.outPath;
        DK2_BSP = pkgs.runCommand "dk2-bsp" { } ''
          mkdir -p $out/{Board,Components/gt911}
          ln -s ${inputs.dk2-bsp}/* $out/Board/
          ln -s ${inputs.gt911}/* $out/Components/gt911/
          ln -s ${inputs.bsp-common} $out/Components/Common
          ln -s ${inputs.rk050hr18} $out/Components/rk050hr18
        '';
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
        n6 = pkgs.mkShellNoCC {
          packages = buildEnv.packages ++ [ pkgs.python3 ];
          inherit (buildEnv) CMAKE_GENERATOR CMAKE_EXPORT_COMPILE_COMMANDS CORE_JSON;
          STM32CUBE_N6 = inputs.cube-n6.outPath;
          CMSIS_DEVICE_N6 = inputs.cmsis-n6.outPath;
          STM32_HAL_N6 = inputs.hal-n6.outPath;
          LAN8742 = inputs.lan8742.outPath;
          NETXDUO = inputs.netxduo.outPath;
          THREADX = inputs.threadx.outPath;
        };
        default = mkDevShell [ ];
        hardware =
          (mkDevShell [
            programmer
            pkgs.openocd
            pkgs.stlink
            pkgs.usbutils
            pkgs.picocom
          ]).overrideAttrs
            {
              CUBE_PROGRAMMER_PATH = "${programmer}/bin";
              N6_LOADER = "${programmer}/bin/ExternalLoader/MX25UM51245G_STM32N6570-NUCLEO.stldr";
            };
        simulator = mkDevShell [
          pkgs.pkg-config
          pkgs.SDL2
        ];
      };
    };
}
