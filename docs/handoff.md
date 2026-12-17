# DesktopExtension 共同開発の引き継ぎ

Windows 11 x64 の標準デスクトップに、可変カプセル、Dock、壁紙、通知、検索、ウィジェットを加えるネイティブアプリです。`main` が共同開発の入口、`v0.1.0-alpha.4` が動作比較に使う配布版です。 [ソース](https://github.com/tstyr/DesktopExtension) · [配布版](https://github.com/tstyr/DesktopExtension/releases/tag/v0.1.0-alpha.4) · [開発ガイド](../CONTRIBUTING.md)

## 最初に確認すること

1. ポータブル ZIP を展開し、`DesktopExtension.exe --keep-taskbar --settings` で標準タスクバーを表示したまま試します。稼働中の旧版がある場合は先に終了します。
2. トップバー、設定の外観と壁紙、Dock を確認します。復旧のショートカットは **Ctrl+Alt+Shift+F12**。UI に触れないときは `DesktopExtension.exe --restore-windows` を実行します。 [復旧手順](recovery.md)
3. 自分の Windows ビルド・DPI・Hz で Release をビルドして、違いを Issue に書きます。製品の配布 EXE と開発ブランチのビルドは別々に記録します。 [実機検証](alpha4-validation.md)

## 守る動作

- Explorer、DWM、Snap、Alt+Tab などの Windows 標準のウィンドウ管理と共存します。常駐 UI は C++20/Win32 で動作します。
- トップバーは可変幅のカプセル。設定はサイドバー型。Dock は初期状態でウィンドウの重なりに応じて隠れます。
- 動画壁紙は通常作業中と最大化中も再生し、判別した全画面ゲームで停止します。実行ファイル名による停止ルールと、任意の省電力設定があります。
- 標準タスクバーを隠す前に RecoveryGuard を用意します。通常終了、独立した復旧コマンド、ガードによる強制終了後の復旧をそれぞれ確認します。

[初期仕様](specification.md) と [alpha.4 仕様](alpha4-specification.md) が仕様の出発点です。実装・実機確認・残件の区別は [要求台帳](requirements.md) に記録しています。旧版との差分は [変更履歴](../CHANGELOG.md) を参照してください。

## コードの地図

| 変更対象 | 主な入口 |
|---|---|
| 起動・引数・メッセージ・パネル状態 | [`src/main.cpp`](../src/main.cpp)、[`src/lifecycle.inc`](../src/lifecycle.inc) |
| カプセル・コントロール・ガラス | [`src/surface_ui.inc`](../src/surface_ui.inc)、[`src/panels_ui.inc`](../src/panels_ui.inc)、[`src/glass.cpp`](../src/glass.cpp)、[`src/design.cpp`](../src/design.cpp) |
| 設定・共通レイアウト | [`src/settings_ui.inc`](../src/settings_ui.inc)、[`src/settings_layout.inc`](../src/settings_layout.inc) |
| Dock・アイコン | [`src/dock_ui.inc`](../src/dock_ui.inc)、[`src/icon_images.cpp`](../src/icon_images.cpp) |
| 動画壁紙・重なり・全画面判定 | [`src/desktop.cpp`](../src/desktop.cpp)、[`App::policy` のある main.cpp](../src/main.cpp) |
| 復旧・ガード | [`src/recovery.cpp`](../src/recovery.cpp)、[`docs/recovery.md`](recovery.md) |
| メディア・通知・履歴・監視 | [`src/services.cpp`](../src/services.cpp)、[`src/history.cpp`](../src/history.cpp)、[`src/system_data.cpp`](../src/system_data.cpp) |
| ビルド・配布・検証 | [`CMakePresets.json`](../CMakePresets.json)、[`packaging/`](../packaging/)、[`tests/`](../tests/) |

## 現時点の確認と優先順位

alpha.4 は Windows 11・150% DPI・120 Hz で、設定14ページ、リサイズ、明暗、実メディア、Dock、タスクバー復旧、H.264 壁紙を確認しました。全画面の停止試験は登録済みのテスト EXE を使いました。

| 順 | 作業 | 完了の目安 |
|---|---|---|
| 1 | もう一台の Windows 11 で初回ビルド・起動 | 環境、起動、設定、標準タスクバー復旧の結果が揃う。 |
| 2 | アイドルCPUとカプセルのフレーム間隔 | 0.1364% のアイドルCPUと149〜201 msの展開時最大間隔を再現して原因を測り、画質を保ったまま再計測する。 |
| 3 | 実機マトリクス | 100・125・200% DPIの実画面、混在DPI、実ゲームの停止・復帰、スリープ復帰を確認する。 |
| 4 | 通知と復旧の境界条件 | 通知の許可・取消・実履歴、Explorer 再起動からの復旧を検証する。 |

作業の分担例は、片方が設定・描画・性能、もう片方が実機マトリクス・通知・復旧です。Shell 互換、設定の互換性、配布条件は一緒にレビューします。優先順位や担当は [Issues](https://github.com/tstyr/DesktopExtension/issues) で更新します。

ガラスは透過と色・縁・影の合成です。真の背景ぼかしは未実装です。ポータブル版で通知イベントが使えない環境では約15秒間隔の差分取得になります。署名済み MSIX でのインストールと削除は未検証です。 [既知の問題](known-issues.md) · [性能の条件と生データの見方](alpha4-performance.md)

## 友達に送る文面

> DesktopExtension を一緒に開発するために、非公開の GitHub リポジトリを用意しました。招待を承認したら、まず [引き継ぎガイド](https://github.com/tstyr/DesktopExtension/blob/main/docs/handoff.md) と [alpha.4の配布版](https://github.com/tstyr/DesktopExtension/releases/tag/v0.1.0-alpha.4) を見てください。Windows 11 で標準タスクバーを表示したまま試せます。最初にあなたのPCでビルド・起動できるか確認して、DPIや動画壁紙の挙動の違いを [Issues](https://github.com/tstyr/DesktopExtension/issues) に残せると助かります。作業は Issue ごとに分担し、PR でお互いにレビューしましょう。
