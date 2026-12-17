# alpha.5 検証候補の性能計測

公開版 alpha.4 の実測は別表にあります。以下は2026年12月17日の `main` と alpha.5 統合候補を同じ Windows 11 実機で計測した結果です。 [alpha.4 性能比較](alpha4-performance.md)

## 実機比較

Windows 11 Pro Build 26300、Ryzen 5 PRO 6650H（12論理CPU）、Radeon Graphics、2560×1600、150% DPI、120 Hz。x64 Releaseを順番に起動し、動画停止、パネル収納、復旧ガード停止、通知を無効化したレビュー用起動で10秒待って採取しました。メディアセッションは操作していません。CPUは全論理CPU合計に対する割合です。

| 指標 | `main` `c7d70c0` | alpha.5 統合候補 `f2f9519` |
| --- | ---: | ---: |
| 有効区間／サンプル数 | 33.43秒／8点 | 35.00秒／8点 |
| 本体の平均／ピーク PWS | 22.28／22.30 MiB | 21.85／21.89 MiB |
| アイドル CPU | 0.0390% | 0.0707% |
| 本体の GPU 3D エンジンの最大（各104採取点） | 0% | 0% |
| バー・Dockの入力準備（各1回） | 468 ms | 453 ms |
| 操作パネルのフェード（各1回） | 175.21 ms／21更新 | 175.17 ms／21更新 |
| 上のフェードの最大更新間隔 | 8.84 ms | 8.90 ms |

各版1回の比較です。この試行で候補版のアイドル CPU は基準版より高く、0.1% の目標内でした。GPU は本体のカウンターで、DWM の負荷や瞬間的な表示更新は含みません。

候補の詳細パネルで完了した20遷移のうち、遷移ごとの各統計の最大値は P50 8.44 ms、P95 10.14 ms、P99 10.14 ms、最大間隔 10.14 msでした。トップバー幅変更の1遷移では P50 16.93 ms、最大25.74 msでした。初回描画の準備とフェード時間は別に扱います。これらはアプリの更新時刻で、物理画面への提示・欠落フレーム数は未測定です。

## Windows 実機での比較

1. 専用の Windows 11 セッションで OS ビルド、CPU と GPU、画面数、解像度、DPI、Hz、電源モードを記録します。基準版と候補版を同じ設定、動画、背後のウィンドウ状態で順番に実行します。実メディアや個人設定を避けられる試験ユーザーを使います。
2. 稼働中の DesktopExtension を終了します。付属の測定スクリプトで既存の CPU・PWS・GPU・入力準備時間を比較します。次の例で `$baseline`、`$candidate`、`$video` はそれぞれ alpha.4 EXE、候補 EXE、同じ H.264 試験素材のパスです。
3. 下の計測を終えたら、通常条件で両版の開閉、逆方向の操作、連打、動きの抑制を確認します。必要に応じて60、120、144、240 Hz の実機と、縦横リサイズ中を別条件として記録します。
4. 比較が済んだらアプリを終了し、標準タスクバーと作業領域が戻ったことを確認します。 [復旧手順](recovery.md)

```powershell
.\tests\Measure-Alpha3.ps1 -Baseline $baseline -Candidate $candidate -Video $video -BaselineLabel alpha4 -CandidateLabel candidate -RecoveryBinary $baseline -Conditions idle,h264 -Warmup 8 -Seconds 40 -Destination .\work\alpha5-perf
```

`*-process.csv` のプロセス名と PID でアプリと復旧ガードを識別します。同時刻の PWS を合算し、CPU は同じ採取区間と論理 CPU 数で比較します。入力準備時間は `*-runtime.log` の `Bar and Dock input ready` を使い、アイドルと動画を分けて記録します。候補版の通常時の比較では詳細トレースを無効にしたままにします。

## カプセルの詳細トレース

候補版だけを `--trace-capsule` で起動します。トップバーの幅の遷移と、独立した詳細パネルの開閉・タブ切り替えを計測します。メディアや操作パネルを数回開閉し、途中反転と連打も試します。

```powershell
Start-Process -FilePath $candidate -ArgumentList '--dev-profile','--keep-taskbar','--trace-capsule'
# カプセルを操作し、候補版を通常終了する
$log = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev\diagnostics.log'
.\tests\Read-CapsuleTrace.ps1 -Path $log |
  Export-Csv -LiteralPath .\work\alpha5-perf\capsule-trace.csv -NoTypeInformation -Encoding utf8
```

診断ログには開始・終了のシステム起動後時刻、開始から各更新までの経過、更新数、レイアウト・素材更新・実行された描画ハンドラーの所要時間を数値だけで記録します。各遷移の先頭256更新をメモリに保持し、収束・反転・終了の時点でまとめて書きます。ログがローテーションした場合は `diagnostics.previous.log` と `diagnostics.log` をそれぞれ確認します。最新分だけを測る場合は停止中の検証ユーザーで事前にログを別の場所へ保管してください。

CSV の `Surface` は `bar` がトップバー、`dropdown` が詳細パネルです。更新の開始時刻差で p50、p95、p99、最大を算出します。最初の更新までの待ち時間は別列です。`Samples` が `Updates` より少ない行は結果が途中までです。比較時は `settled` と `retargeted` を分けます。レイアウト時間には素材更新を含めません。同期描画はレイアウト時間と重なる場合があり、最後の更新後に処理される非同期描画は集計範囲外です。DWM の物理画面提示や実際の FPS は画面収録または Windows のイベントトレースから別に確認します。

## 次に切り分ける箇所

| 優先度 | ソースで確認した経路 | 実機で確かめる方法 |
| --- | --- | --- |
| 高 | `layoutBar` は UI スレッドでバーの位置、GDI リージョン、素材、子コントロールを更新する。新たに見える子を同期描画する。 | 間隔が伸びる直前のレイアウト・描画時間と、遷移中の子コントロール可視切替を突き合わせる。 |
| 高 | 待機可能タイマーは外側の Win32 メッセージループが拾う。設定リサイズやメニューのモーダル処理は同じスレッドを使う。 | リサイズ・メニューの前後と、通常操作のタイムラインを分けて示す。 |
| 高 | `GlassSurface::sync` は形状・素材変更時にラスター化と `UpdateLayeredWindow` を行う。DIB 容量を超えると確保する。 | 同一背景で素材更新時間を計り、DIB 拡張、初回と繰り返し、外形の大きさを比較する。 |
| 中 | 定期更新と Windows 通知が同じ UI スレッドを使う。毎回の単一行描画でブラシを作成し、DirectWrite のレイアウトはキャッシュから取得する。 | Windows のイベントトレースで更新の直前に走った処理を確認する。CPU 計測は詳細トレースなしで行う。 |

Cloud の補間テストは60・120・144・240 Hz 相当の入力時刻、フレーム欠落、反転、終了を確認します。画面・リソースの処理時間は Windows 実機で評価します。
