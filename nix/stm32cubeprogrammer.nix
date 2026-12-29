{
  lib,
  stdenvNoCC,
  stdenv,
  fetchurl,
  unzip,
  patchelf,
  makeWrapper,
  libusb1,
  glib,
  zlib,
  zstd,
  krb5,
  brotli,
}:
stdenvNoCC.mkDerivation (finalAttrs: {
  pname = "stm32cubeprogrammer";
  version = "2.24.0+st.1";
  src = fetchurl {
    url = "https://developer.st.com/bundles/p/programmer-${lib.escapeURL finalAttrs.version}-x86_64-linux.bundle";
    name = "programmer-${finalAttrs.version}-x86_64-linux.bundle";
    hash = "sha256-mnDv4W0rGomlGxsgv5LrO98jMR1iTLOOgBs0Wwn0eUM=";
  };
  nativeBuildInputs = [
    unzip
    patchelf
    makeWrapper
  ];
  # Keep ST's directory layout and leave the MCU loader ELF files untouched.
  dontUnpack = true;
  dontFixup = true;
  installPhase = ''
    unzip -q "$src" -d "$out"
    patchelf --set-interpreter "$(cat ${stdenv.cc}/nix-support/dynamic-linker)" \
      "$out/bin/STM32_Programmer_CLI"
    wrapProgram "$out/bin/STM32_Programmer_CLI" \
      --prefix LD_LIBRARY_PATH : "$out/lib:${
        lib.makeLibraryPath [
          stdenv.cc.cc
          libusb1
          glib
          zlib
          zstd
          krb5
          brotli
        ]
      }"
    "$out/bin/STM32_Programmer_CLI" --version
  '';
  meta = {
    description = "STM32CubeProgrammer CLI and external memory loaders";
    license = lib.licenses.unfree;
    platforms = [ "x86_64-linux" ];
  };
})
