# Homelab Display

自宅サーバーの様子を、Grafanaを開かずにひと目で確認できる5インチの常設ディスプレイ。既存のPrometheusから読み取った値を、2枚のSTM32ボードで1台の表示端末として描画する。

**現在地**　秒付きのフリップ時計、3台の CPU・メモリ使用率、直近15分の推移、実行中の Nix CI を表示する。[ロードマップ](docs/roadmap.md) に進捗をまとめている。N6 は Prometheus の VIP 経由でデータを取得し、U5 は UART で受信した実測値を表示する。表示の目的と範囲は [コンセプト](docs/concept.md) を参照。

## 実データ画面

N6 の [gateway](firmware/n6/gateway.c) が約30秒ごとに3台分をまとめて照会し、別スレッドが約2秒ごとに最新の6項目を送る。U5 は [USART2 の受信割り込み](firmware/u5/receiver.c) でデータを蓄え、有効なフレームの値だけを反映する。CPU とメモリは独立して取得状態と観測時刻を保持する。

起動時は[フリップ時計](display/flip.c)に日本時間を24時間表記で秒まで表示する。初回同期までは `--:--:--` を表示する。[U5 の時計](display/wall_clock.c)は N6 から届く NTP 時刻を優先する。専用フレームが6.5秒間届かない場合や旧版の N6 では、Prometheus の観測時刻と経過時間の和を使う。どちらも届かなくなった場合は U5 のタイマーで時刻を進め、受信が再開したらずれを補正する。

全画面で下部の `Homelab`、`Clock`、`Nix CI` からそれぞれ監視一覧、時計、CI の実行状況へ移動できる。時計の数字をタップしても一覧が開く。一覧・詳細・Nix CI で60秒間操作がないと自動で時計に戻る。時計の表示中も履歴と CI の受信を続ける。

一覧で行をタップすると、CPU とメモリの詳細が開く。下部の `Homelab` で一覧に戻る。グラフは過去15分、縦軸は 0〜100%。[履歴](display/history.c) は指標ごとに最大31点を RAM に保持し、同じ観測時刻の再送は追加しない。45秒を超える間隔は線を切る。再起動後は新しく届いたデータから履歴を作る。

すべての指標が UART から届いているとき、一覧の上部中央には `#436・Success` のように最新の Forgejo Actions 実行を表示する。結果に応じて表示色が変わる。CI の番号や状態を取得できないときは `CI unavailable` を表示する。

下部の `Nix CI` で、実行番号、試行回数、ジョブ名、種別、処理名、経過時間を確認できる。件数はジョブ本体や並列ビルドを含む処理の総数。同じジョブの処理も別々に数える。N6 が処理名から `/nix/store/<ハッシュ>-` と末尾の `.drv` を取り除き、`linux-6.18.22` のように表示する。経過時間が長い順に最大12件を4件ずつ表示し、`Next` でページを循環する。

U5 は設置方向に合わせて画面とタッチ座標を180度回転する。Linux シミュレータは通常の向きで表示する。

| 信号 | [N6](https://www.st.com/resource/en/user_manual/um3417-stm32n6-nucleo144-board-mb1940-stmicroelectronics.pdf#page=32) | [U5](https://www.st.com/resource/en/user_manual/um3223-discovery-kit-with-stm32u5g9zj-mcu-stmicroelectronics.pdf#page=24) |
|---|---|---|
| 片方向 UART（115200 8N1） | D1、CN13-2、PD8、USART3 TX | D0、CN6-1、PA3、USART2 RX |
| 共通 GND | CN5-6 | CN5-6 |

各ボードは USB 給電で、電源ピン同士は接続しない。ログ出力は両方とも USART1 の ST-LINK 仮想シリアルポートを使う。

```sh
nix develop path:.#build --command bash -ec '
  cmake -S . -B build/live -DU5_LIVE=ON -DCMAKE_BUILD_TYPE=MinSizeRel
  cmake --build build/live
'
```

実データ版は `build/live/u5.bin`。対象は [telemetry.c](common/telemetry.c) の `nodes` に定義した `ryzen`、`rock3b`、`cubiea5e`。識別子は [N6 のクエリ](firmware/n6/configure_gateway.py) と固定エンドポイントの選択条件に対応する。

### CdS による自動調光

実データ版では全画面で CdS による自動調光が動作する。Homelab と Nix CI の右上にある輝度ボタンをタップすると、自動から手動20%に切り替わる。以降は20%刻みで100%まで上がり、次のタップで自動に戻る。

3.3 V 動作の CdS モジュールを [U5 の CN1](https://www.st.com/resource/en/user_manual/um3223-discovery-kit-with-stm32u5g9zj-mcu-stmicroelectronics.pdf#page=25) に接続する。VCC は6番（VDD）、GND は13番、AO は14番（PC0、ADC1_IN1）。AO の入力範囲は 0〜3.3 V。DO は使わない。

[ADC](firmware/u5/ambient.c) は約100 ms ごとに12ビットで読み取る。今回のモジュールは明るいほど出力が低い。[調光設定](display/backlight.c) は ADC 値500以下で100%、3,400以上で5%とし、その間は ADC 値の対数に沿って輝度を変える。自動調光ではフィルター後の ADC 値が3,900以上で消灯し、3,650以下で再点灯する。移動平均と小さな変化を無視する処理でちらつきを抑える。U5 の USART1 ログに ADC 値、輝度、モードを出力する。

ADC の初期化失敗や読み取りの連続失敗時は自動モードの輝度を80%に戻す。AO の断線は ADC 値だけでは判定できないため、モジュールを外して使う場合は手動で調整する。

### 通信と更新停止

[共通のフレーム処理](common/snapshot.c) はバージョン、指標と単位（CPU またはメモリ使用率の 0.01% 刻み）、取得状態、値の有無、値、評価・観測時刻、経過時間、ノード識別子を送受信する。数値はリトルエンディアン。CRC-16/CCITT-FALSE を付け、境界の `0x7e` とエスケープの `0x7d` は本文中でエスケープする。途中からの受信や破損時は次の完全なフレームで復帰する。

指標ごとに有効なフレームが6.5秒途切れると通信途絶として扱う。元の観測から90秒以上経過すると `Stale` を表示する。取得失敗中も前回値を保持し、同じ観測時刻の再受信で経過時間を巻き戻さない。初回取得前は `--` と表示する。一覧の経過時間は取得済みの指標のうち古い方を示す。

CI は約5秒ごとに照会し、総数と表示対象の処理を1フレームで送る。Grafana の「実行中の CI」と同じく、直近30秒以内にハートビートがある処理を対象とする。`Waiting` は初回受信前、`Idle` は取得成功で0件、`Unavailable` は取得失敗、`Stale` は最後の成功フレームから15秒以上更新がない状態を示す。

時刻フレームはバージョン1、種別4、状態 `FETCH_OK` の各1バイトと、送信時点の UTC の Unix ミリ秒（8バイト）、CRC（2バイト）からなる。N6 は NTP 同期後、約2秒ごとにノードのデータに先立って送る。時刻フレームはノードや CI の受信時刻を更新しない。

## サンプル画面

[共通画面](display/dashboard.c) は実データ版とサンプル版で共用し、LVGL 9.3.0 で 800×480 の RGB565 バッファに描画する。監視一覧の上部にある `Normal`、`Missing`、`Stale` をクリックまたはタップすると、[サンプル](display/demo.c)が切り替わる。欠測は `--`、更新停止は薄くした前回値と経過時間で示す。

### Linux シミュレータ

```sh
nix develop path:.#simulator --command bash -ec '
  cmake -S simulator -B build/simulator -DCMAKE_BUILD_TYPE=Release
  cmake --build build/simulator
  ctest --test-dir build/simulator --output-on-failure
  build/simulator/simulator
'
```

時計は起動時の PC の時刻を日本時間で表示し、以後は SDL のタイマーで進む。SDL2 のウィンドウは Esc で閉じる。CTest はウィンドウを開かずにボタンの押下と解放を試し、`build/simulator/` に各状態の BMP を保存する。

### U5 サンプル版

```sh
nix develop path:.#build --command bash -ec '
  cmake -S . -B build/panel -DU5_DISPLAY=ON -DCMAKE_BUILD_TYPE=MinSizeRel
  cmake --build build/panel
'
```

書き込み用イメージは `build/panel/u5.bin`。STM32CubeU5 の DK2 用 BSP で LTDC と GT911 を初期化する。フレームバッファは `0x200C0000` から 768,000 バイトを使い、スタックとアプリケーションのデータはその下の 768 KiB に収める。LVGL の描画結果を32行分のバッファから回転してフレームバッファに転送する。

## U5 のビルド

既定のビルドは Phase 1 の LED 点滅と UART 出力の確認用。画面版とは出力先を分けている。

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

以下は Phase 1 のエコー版を開発モード（JP2 が 2–3）のリセット直後に書き込んだ例。**書き込みは指定ボードの既存の起動イメージを上書きする。** `N6_SERIAL` は `STM32_Programmer_CLI -l stlink` で確認した NUCLEO-N657X0-Q のシリアル番号。

```sh
python3 firmware/n6/boot_image.py build/n6/n6-echo.bin build/n6/n6-echo-boot.bin &&
  STM32_Programmer_CLI -c port=SWD sn="${N6_SERIAL:?}" ap=1 mode=HotPlug freq=3300 \
    -el "$N6_LOADER" -w build/n6/n6-echo-boot.bin 0x70000000 -v
```

Phase 1 のイメージは 81,600 バイトで、消去対象は先頭 2 セクタ（計 128 KiB）。書き込み時の照合に加え、読み戻した内容も一致した。JP1 と JP2 をともに 1–2 にした外部 Flash 起動モードで、電源再投入後にデバッガを接続せず、DHCP による IP アドレス取得と TCP 6000 番での 3 件のエコー応答を確認した。

## N6 のデータ取得

### 常設版

常設版の N6 は DHCP 取得後に [Cloudflare の公開 NTP](https://developers.cloudflare.com/time-services/ntp/usage/)（`162.159.200.1`、UDP 123）と [SNTP](firmware/n6/sntp.c) で同期する。成功時は15分後、失敗時は2分後に再試行する。同期に失敗すると時刻フレームの送信を止める。同期先は CMake の `NTP_IPV4` で変更でき、空文字列で無効になる。既定値は `DISPLAY_PROXY=ON` のときだけ設定する。

Prometheus の VIP（`192.168.11.235:9092`）を持つノードの Caddy が `GET /display/v1/nodes` と `GET /display/v1/ci` に対してそれぞれ固定クエリを実行する。`GET /display/v1/ci-run` は `nixos-config` の `main` の最新実行番号と状態を返す。設定は別リポジトリ `nixos-config` の `modules/system/server/prometheus.nix` と `modules/system/server/ha/prometheus.nix` にある。Prometheus は localhost 限定のまま、N6 からの通信を LAN アドレスと MAC アドレスで制限している。N6 の DHCP 予約は `192.168.11.151`（`00:80:e0:00:10:00`）。平文 HTTP のため信頼できる LAN 内で使用する。

```sh
nix develop path:.#n6 --command cmake -S firmware/n6 -B build/standalone \
  -DCMAKE_BUILD_TYPE=MinSizeRel -DPROMETHEUS_IPV4=192.168.11.235 \
  -DPROMETHEUS_PORT=9092 -DDISPLAY_PROXY=ON
nix develop path:.#n6 --command cmake --build build/standalone
nix develop path:.#n6 --command python3 firmware/n6/boot_image.py \
  build/standalone/n6-gateway.bin build/standalone/n6-gateway-boot.bin
```

RAM 実行用は `n6-gateway.bin`、外部 Flash 用は `n6-gateway-boot.bin`。後者は上の [外部 Flash 起動](#n6-の外部-flash-起動)と同じローダー、アドレスを使用する。NTP 対応版の検証時は 103,456 バイトの書き込みと読み戻しが一致した。

### Prometheus 直接接続・開発用中継

`PROMETHEUS_IPV4` を指定すると [gateway.c](firmware/n6/gateway.c) が組み込まれる。`DISPLAY_PROXY=OFF`（既定）では Prometheus の HTTP API に直接接続し、ノードの指標だけを取得する。CI 画面のデータ取得は `DISPLAY_PROXY=ON` の常設版で有効になる。標準ポートは 9090、`PROMETHEUS_JOB` は既定で `node`。生成した GET パスは `build/gateway/nodes.path` に出力する。

```sh
nix develop path:.#n6 --command cmake -S firmware/n6 -B build/gateway \
  -DCMAKE_BUILD_TYPE=MinSizeRel -DPROMETHEUS_IPV4="${HTTP_IP:?}" \
  -DPROMETHEUS_PORT="${HTTP_PORT:-9090}"
nix develop path:.#n6 --command cmake --build build/gateway
nix develop path:.#hardware --command openocd \
  -c 'set image build/gateway/n6-gateway.bin' -f firmware/n6/ram.cfg
```

ThreadX と NetX Duo で DHCP を取得し、約30秒ごとに照会する。CPU 使用率は直近5分の idle の増加率を全コアで平均して求め、観測時刻には各コアの最新サンプルのうち最も古い時刻を使う。メモリ使用率は `100 × (1 − MemAvailable / MemTotal)`、観測時刻は MemAvailable のサンプル時刻。初回の経過時間はクエリ評価時刻と観測時刻の差から求める。

### データ取得の検証

[共通の状態管理](common/telemetry.c) と [coreJSON を使った応答解析](firmware/n6/prometheus.c) の PC テストは実機なしで実行できる。

```sh
nix develop path:. --command bash -ec '
  cmake -S tests -B build/tests
  cmake --build build/tests
  ctest --test-dir build/tests --output-on-failure
'
```

Phase 2・3 の検証では開発 PC で一時中継した。常設版には不要。再現用の [relay.py](tests/relay.py) は、上記ビルドの `HTTP_IP`（開発 PC の LAN アドレス）と `HTTP_PORT` で待ち受ける。RAM ロード前に別の端末で起動する。

```sh
nix develop path:. --command python3 tests/relay.py \
  --listen "${HTTP_IP:?}" --port "${HTTP_PORT:-9090}" \
  --client "${N6_IP:?}" --ssh "${PROMETHEUS_SSH_HOST:?}"
```

指定した N6 の IPv4 アドレスと生成済みの GET パスだけを許可し、実データ、空の結果、不正な JSON、応答遅延、実データの順に試す。実データは既存の SSH 接続設定で接続先の `127.0.0.1:9090` から取得する。中継は 5 回の照会または約 3 分で終了する。`--live-seconds 600` の指定時は実データのみを最大10分間中継する。実機の出力は `ok → empty → invalid → timeout → ok` と遷移し、最後の成功まで前回の値と観測時刻を保持した。

## データの流れ

```mermaid
flowchart LR
    P["既存のPrometheus"] --> C["Prometheus VIP の Caddy"]
    C -->|"固定クエリの応答"| N["NUCLEO-N657X0-Q"]
    N -->|"UART"| U["STM32U5G9J-DK2"]
    U --> L["800×480 タッチ画面"]
```

| 担当 | 役割 |
|---|---|
| N6（Gateway） | オンボードEthernetでPrometheusを定期照会し、JSONから表示用の値と鮮度を取り出す |
| U5（Display） | 受信した値を保持し、画面描画・タッチ操作・更新停止の表示を担当する |
| Linuxシミュレータ | U5と同じ表示ロジックにテストデータを渡し、PC上で画面を確認する |

UARTは筐体内の2枚を接続する。外部接続は給電と有線LANで、W5500や各サーバーへの個別配線は使わない。開発PCを外した状態で、電源再投入から一覧の表示と更新まで確認した。

## 開発方針

- NixOS上でNix Flake、Arm GNU Toolchain、CMake、Ninjaを使う。ホスト側のUSB権限とSTの書き込みツールは通常のビルド環境から分離する。
- CとSTM32Cube HAL/BSPを基本とする。画面はLVGL、LinuxシミュレータはSDL2を使う。N6はThreadXとNetX Duoを使う。
- MCU固有の初期化、通信形式、表示ロジックを分ける。CubeMXを使う場合は設定と生成コードを管理し、再生成でアプリケーションが失われないようにする。
- 既存のPrometheusのURL、認証情報、ジョブ名やラベルは環境ごとに設定する。実際の認証情報をGitに含めない。

## 参考資料

[STM32CubeU5](https://github.com/STMicroelectronics/STM32CubeU5) · [STM32CubeN6](https://github.com/STMicroelectronics/STM32CubeN6) · [STM32CubeCLT](https://www.st.com/en/development-tools/stm32cubeclt.html) · [Prometheus HTTP API](https://prometheus.io/docs/prometheus/latest/querying/api/)
