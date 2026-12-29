# Homelab Display

自宅サーバーの様子を、Grafanaを開かずにひと目で確認できる5インチの常設ディスプレイ。既存のPrometheusから読み取った値を、2枚のSTM32ボードで1台の表示端末として描画する。

**現在地**　[Phase 1](docs/roadmap.md) 完了。U5 は内蔵 Flash から起動し、N6 は外部 Flash からの単独起動と Ethernet 通信を確認した。表示の目的と範囲は [コンセプト](docs/concept.md) を参照。

## U5 のビルド

x86_64 Linux で Flakes が有効な Nix を使う。初回は依存関係の取得にネットワーク接続が必要。リポジトリのルートで以下を実行する。CLI 専用の `build` シェルは CubeMX、IDE、実機、USB 権限を必要としない。

```sh
nix develop path:.#build --command bash -ec '
  cmake -S . -B build/u5 -G Ninja -DCMAKE_BUILD_TYPE=Debug
  cmake --build build/u5
  arm-none-eabi-size build/u5/u5.elf
'
```

デバッグ情報付きの `build/u5/u5.elf`、書き込み用の `build/u5/u5.bin`、リンクマップ `build/u5/u5.map`、clangd 用の `build/u5/compile_commands.json` が生成される。direnv で通常の開発シェルを読み込んでいる場合は、上記の引用符内のコマンドをそのまま実行できる。

### 構成と依存関係

[STM32U5G9J-DK2](https://www.st.com/en/evaluation-tools/stm32u5g9j-dk2.html) の STM32U5G9ZJT6Q を対象とする。CubeMX 6.17.0 のボード定義と照合し、[STM32CubeU5 の TrustZone 無効テンプレート](https://github.com/STMicroelectronics/STM32CubeU5/tree/v1.9.0/Projects/STM32U5G9J-DK2/Templates/TrustZoneDisabled) から起動コード、システム初期化、C ライブラリ用のスタブ、内蔵 Flash 用リンカスクリプトを直接使う。CubeMX によるコード生成は行わない。

| 依存関係 | 確認したバージョン |
|---|---|
| Nix | 2.36.1 |
| Arm GNU Toolchain | 15.2.Rel1（GCC 15.2.1） |
| CMake / Ninja | 4.1.2 / 1.13.2 |
| STM32CubeU5 / CMSIS Device U5 | v1.9.0 / v1.4.3 |
| STM32U5 HAL / OpenOCD / stlink | v1.6.3 / 0.12.0 / 1.8.0 |

Nix 自体を除く依存関係は [flake.nix](flake.nix) と [flake.lock](flake.lock) で固定する。Cube のアーカイブに含まれない CMSIS Device や HAL は、各リリースが参照するサブモジュールと同じコミットを取得する。

### 検証結果

- **ビルド**　Phase 1 の Debug ビルドは Flash 15,900 バイト、RAM 1,728 バイト（ヒープとスタックの予約を含む）。
- **PC 上の検査**　ベクタテーブルは `0x08000000`、初期 SP は `0x202F0000`。リセットベクタと ELF のエントリが一致した。
- **実機**　[main.c](firmware/u5/main.c) が緑 LED（LD3、PD4）を約 500 ms ごとに切り替え、USART1（PA9、115200 8N1）から `homelab-display U5` を出力した。ST-LINK の仮想シリアルポートで受信を確認した。

OpenOCD 0.12.0 の Flash ドライバはデバイス ID `0x476` を識別できなかった。書き込みにはシリアル番号を指定した `st-flash` を使用した。内蔵の照合処理が失敗したため、OpenOCD の `dump_image` で先頭から 15,900 バイトを読み戻し、`cmp` で `u5.bin` との完全一致を確認した。

### U5 のデバッグ

実機用シェルは `nix develop path:.#hardware`。環境変数 `U5_SERIAL` と `N6_SERIAL` は、それぞれの ST-LINK の USB シリアル番号を表す。`/dev/serial/by-id/` で仮想シリアルポートと対応付けられる。

```sh
arm-none-eabi-gdb -nx -batch build/u5/u5.elf \
  -ex 'target extended-remote | openocd -f firmware/u5/debug.cfg' \
  -ex 'monitor reset halt' -ex 'hbreak HAL_GPIO_TogglePin' \
  -ex continue -ex 'p/x GPIOx->ODR' -ex continue -ex 'p/x GPIOx->ODR' \
  -ex 'delete breakpoints' -ex detach
```

2 回の停止で GPIOD の出力が `0x00` から `0x10` に変化し、デタッチ後も UART 出力が続いた。

## N6 の RAM 実行

[STM32CubeN6 v1.4.1 の Nx_TCP_Echo_Server](https://github.com/STMicroelectronics/STM32CubeN6/tree/v1.4.1/Projects/NUCLEO-N657X0-Q/Applications/NetXDuo/Nx_TCP_Echo_Server) を使う。CMake は公式プロジェクトからソース一覧を読み、ThreadX、NetX Duo、LAN8742 ドライバを含むイメージを生成する。

```sh
nix develop path:.#n6 --command bash -ec '
  cmake -S firmware/n6 -B build/n6 -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel
  cmake --build build/n6
'
```

実機検証時の構成は JP2（BOOT1）が 2–3 の開発モード、リセット直後の Boot ROM 待機状態、DHCP を利用できる有線 LAN。サンプルは固定 MAC アドレスを使うため、同じ LAN に同じ設定のボードを複数接続できない。

```sh
nix develop path:.#hardware --command openocd -f firmware/n6/ram.cfg
```

この設定は `N6_SERIAL` で選んだボードの AXISRAM2（`0x34180400`）に `build/n6/n6-echo.bin` をロードする。開発モードではリセットで再ロードが必要になる。USART1（115200 8N1）で DHCP による IP アドレス取得を確認し、TCP 6000 番で 3 件の送信内容と応答が一致した。リセットして RAM に再ロードした後も同じ試験に成功した。

## N6 の外部 Flash 起動

`nix develop path:.#hardware` には [ST 公式の CLI バンドル](https://developer.st.com/bundles/)から取得する STM32CubeProgrammer 2.24.0 と、NUCLEO-N657X0-Q 用の外部 Flash ローダー（`$N6_LOADER`）が含まれる。GUI と SigningTool は含まれない。

[boot_image.py](firmware/n6/boot_image.py) は [UM3234 第 4 章](https://www.st.com/resource/en/user_manual/um3234-how-to-proceed-with-boot-rom-on-stm32n6-mcus-stmicroelectronics.pdf#page=32) に沿って、開発用の署名なし v2.3 ヘッダーとチェックサムを生成する。ヘッダーは 576 バイトで、ベクタテーブルをファイル先頭から 1,024 バイトの位置に配置する。この構成は署名を必須とするデバイスには対応しない。

以下は開発モード（JP2 が 2–3）のリセット直後に、実機用シェルで使用した書き込み手順。**書き込みは指定ボードの既存の起動イメージを上書きする。** `N6_SERIAL` は `STM32_Programmer_CLI -l stlink` で確認した NUCLEO-N657X0-Q のシリアル番号。

```sh
python3 firmware/n6/boot_image.py build/n6/n6-echo.bin build/n6/n6-echo-boot.bin &&
  STM32_Programmer_CLI -c port=SWD sn="${N6_SERIAL:?}" ap=1 mode=HotPlug freq=3300 \
    -el "$N6_LOADER" -w build/n6/n6-echo-boot.bin 0x70000000 -v
```

Phase 1 のイメージは 81,600 バイトで、消去対象は先頭 2 セクタ（計 128 KiB）。書き込み時の照合に加え、読み戻した内容も一致した。JP1 と JP2 をともに 1–2 にした外部 Flash 起動モードで、電源再投入後にデバッガを接続せず、DHCP による IP アドレス取得と TCP 6000 番での 3 件のエコー応答を確認した。

## データの流れ

```mermaid
flowchart LR
    P["既存のPrometheus"] -->|"HTTP APIの応答"| N["NUCLEO-N657X0-Q"]
    N -->|"UART"| U["STM32U5G9J-DK2"]
    U --> L["800×480 タッチ画面"]
```

| 担当 | 役割 |
|---|---|
| N6（Gateway） | オンボードEthernetでPrometheusを定期照会し、JSONから表示用の値と鮮度を取り出す |
| U5（Display） | 受信した値を保持し、画面描画・タッチ操作・更新停止の表示を担当する |
| Linuxシミュレータ | U5と同じ表示ロジックにテストデータを渡し、PC上で画面を確認する |

UARTは筐体内の2枚を接続する。外部接続は給電と有線LANを想定し、W5500や各サーバーへの個別配線は使わない。給電方法は実機で確認する。

## 開発方針

- NixOS上でNix Flake、Arm GNU Toolchain、CMake、Ninjaを使う。ホスト側のUSB権限とSTの書き込みツールは通常のビルド環境から分離する。
- CとSTM32Cube HAL/BSPを基本とする。画面はLVGLとSDLを第一候補にする。RTOSとネットワークスタックはN6のEthernet動作を確認してから選ぶ。
- MCU固有の初期化、通信形式、表示ロジックを分ける。CubeMXを使う場合は設定と生成コードを管理し、再生成でアプリケーションが失われないようにする。
- 既存のPrometheusのURL、認証情報、ジョブ名やラベルは環境ごとに設定する。実際の認証情報をGitに含めない。

## 参考資料

[STM32CubeU5](https://github.com/STMicroelectronics/STM32CubeU5) · [STM32CubeN6](https://github.com/STMicroelectronics/STM32CubeN6) · [STM32CubeCLT](https://www.st.com/en/development-tools/stm32cubeclt.html) · [Prometheus HTTP API](https://prometheus.io/docs/prometheus/latest/querying/api/)
