# Homelab Display

自宅サーバーの様子を、Grafanaを開かずにひと目で確認できる5インチの常設ディスプレイ。既存のPrometheusから読み取った値を、2枚のSTM32ボードで1台の表示端末として描画する。

**現在地**　[Phase 0](docs/roadmap.md) 完了。NixOS で U5 向けの最小 ELF を生成し、メモリ配置を確認した。実機での起動は未検証。表示の目的と範囲は [コンセプト](docs/concept.md) を参照。

## U5 のビルド

x86_64 Linux で Flakes が有効な Nix を使う。初回は依存関係の取得にネットワーク接続が必要。リポジトリのルートで以下を実行する。CLI 専用の `build` シェルは CubeMX、IDE、実機、USB 権限を必要としない。

```sh
nix develop path:.#build --command bash -ec '
  cmake -S . -B build/u5 -G Ninja -DCMAKE_BUILD_TYPE=Debug
  cmake --build build/u5
  arm-none-eabi-size build/u5/u5.elf
'
```

デバッグ情報付きの `build/u5/u5.elf`、リンクマップ `build/u5/u5.map`、clangd 用の `build/u5/compile_commands.json` が生成される。direnv で通常の開発シェルを読み込んでいる場合は、上記の引用符内のコマンドをそのまま実行できる。

### 構成と依存関係

[STM32U5G9J-DK2](https://www.st.com/en/evaluation-tools/stm32u5g9j-dk2.html) の STM32U5G9ZJT6Q を対象とする。CubeMX 6.17.0 のボード定義と照合し、[STM32CubeU5 の TrustZone 無効テンプレート](https://github.com/STMicroelectronics/STM32CubeU5/tree/v1.9.0/Projects/STM32U5G9J-DK2/Templates/TrustZoneDisabled) から起動コード、システム初期化、C ライブラリ用のスタブ、内蔵 Flash 用リンカスクリプトを直接使う。CubeMX によるコード生成は行わない。

| 依存関係 | 確認したバージョン |
|---|---|
| Nix | 2.36.1 |
| Arm GNU Toolchain | 15.2.Rel1（GCC 15.2.1） |
| CMake / Ninja | 4.1.2 / 1.13.2 |
| STM32CubeU5 / CMSIS Device U5 | v1.9.0 / v1.4.3 |

Nix 自体を除く依存関係は [flake.nix](flake.nix) と [flake.lock](flake.lock) で固定する。CubeU5 のアーカイブに含まれない CMSIS Device U5 は、同リリースが参照するサブモジュールと同じコミットを取得する。

### 検証結果

- **ビルド**　新しい作業ディレクトリで Debug ビルドに成功。Flash 使用量は 1,076 バイト、RAM はヒープとスタックの予約を含めて 1,568 バイト。
- **PC 上の検査**　ELF のベクタテーブルは `0x08000000`、初期 SP は `0x202F0000`。リセットベクタと ELF のエントリが一致し、通常シェルと CLI 専用シェルから生成した Flash イメージも一致した。ファームウェアの実行テストは未実施。
- **実機**　書き込み・起動ともに未確認。[main.c](firmware/u5/main.c) は初期化後に割り込みを待つ。LED、UART、画面出力は未実装。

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
