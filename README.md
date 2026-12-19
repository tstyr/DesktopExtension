# DesktopExtension

Windows 11 x64 のデスクトップに、画面上部のカプセル、アプリを切り替える Dock、壁紙やウィジェットを追加する軽量なネイティブ拡張です。Explorer、DWM、Snap、Alt+Tab など Windows 標準のウィンドウ管理と共存します。公開中のプレリリースと次期候補の状況は以下を参照してください。 [v0.1.0-alpha.4](https://github.com/tstyr/DesktopExtension/releases/tag/v0.1.0-alpha.4) · [alpha.5 統合台帳](docs/alpha5-integration.md)

## 主な特徴

- **トップバーと Dock**　コンテンツに合わせて広がるカプセル、曲名・アートと実メディア操作、ウィンドウとの重なりに応じて隠れる Dock。
- **操作と設定**　コントロールセンター、フレームレスの検索とアプリ一覧、日本語の14ページのサイドバー設定。ライト・ダーク・システム連動と壁紙のアクセント色に対応します。
- **天気**　設定した地点の時間別予報と、7日分の最高・最低気温グラフおよび降水確率を表示します。
- **壁紙とウィジェット**　静止画と動画のギャラリー、時計・監視・天気。通常・最大化中は動画を再生し、ゲームとして判別した全画面アプリでは停止します。
- **通知と復旧**　Windows がアクセスを許可した場合に通知を表示します。永続履歴を有効にした場合は同じ Windows ユーザーで復号できる形式で保存します。独立したコマンドと復旧ガードで標準タスクバーを表示できます。 [要求・検証台帳](docs/requirements.md)

時計をクリックすると、その真下に月間カレンダーが開きます。CPU/RAM 使用率からは Windows のタスク マネージャーを開けます。 [トップバーの詳細](docs/topbar-dropdown.md)

## 実画面

alpha.4 の実機検証では、トップバーとメディア展開、Dock、ライト・ダークの設定、リサイズの画面を撮影しました。追跡されている画像は設計資料と製品アイコンです。撮影条件と対象画面は [alpha.4 実機検証](docs/alpha4-validation.md) を参照してください。

## 軽量性

常駐時の目標は、本体と復旧ガードの PWS 合計30 MB以下、平均CPU 0.1%以下、入力準備1秒以内です。計測条件、旧版の測定結果、現行候補を分けて記録しています。 [alpha.5 計測](docs/alpha5-performance.md) · [alpha.4 性能比較](docs/alpha4-performance.md)

## 対応環境

Windows 11 x64 向けです。alpha.4 の画面・操作は Windows 11 Pro 26H2（Build 26300）、1画面、150% DPI・120 Hz で確認しました。100%・125%・200% DPI 相当は形状と入力リージョンの計算を検証しています。 [検証環境](docs/environment.md) · [alpha.4 実機検証](docs/alpha4-validation.md)

## 利用方法

稼働中の旧版を終了し、[GitHub Releases](https://github.com/tstyr/DesktopExtension/releases) の `*-win-x64.zip` を展開します。標準タスクバーを表示したまま初めて試す場合は、展開先で PowerShell を開きます。

```powershell
.\DesktopExtension.exe --keep-taskbar --settings
```

既定設定での通常起動では、復旧ガードを準備した後に標準タスクバーを隠します。バーの右クリックや「操作」パネルから設定を開けます。Ctrl+Alt+Space は検索です。外観・検索は `--open settings-appearance`・`--open search` でも開けます。設定のサイズは端のドラッグまたは Alt+Space の「サイズ変更」で調整します。

壁紙ギャラリーはサムネイルを選んで「適用」を押すか、同じサムネイルをもう一度選びます。「全画面で停止する実行ファイル名」でゲームの .exe 名を指定できます。通知連携は設定の「通知」で選びます。通知本文は診断ログへ出力しません。天気を有効にして市区町村を指定すると、Open-Meteo に地名と予報地点の座標を送信します。

## 復旧方法

**Ctrl+Alt+Shift+F12**、バーの右クリックまたは設定の「互換性・復旧」で標準タスクバーを一時表示できます。UI を使えない場合は、展開先で次を実行します。

```powershell
Start-Process .\DesktopExtension.exe -ArgumentList '--restore-windows' -Wait
```

設定を読み込まずに起動する場合は `--safe-mode` を使用します。通常終了、設定破損、ポータブル版の取り除き方は [復旧手順](docs/recovery.md) を参照してください。

## ビルド方法

Visual Studio 2022 または Build Tools 2022 の MSVC v143、Windows SDK `10.0.26100.0`、CMake 4.2 以上、Ninja を使用します。C++20、Win32、C++/WinRT、Media Foundation を使用し、MSVC ランタイムは静的リンクします。

`x64 Native Tools Command Prompt for VS 2022` から `powershell -NoProfile` を起動し、リポジトリのルートで実行します。

```powershell
cmake --preset win-x64
cmake --build --preset release --parallel
ctest --preset win-x64-release
.\work\ninja\Release\DesktopExtension.exe --dev-profile --keep-taskbar
```

Debug は `cmake --build --preset debug` で生成できます。対話デスクトップを使うスモーク試験と MSIX 開発用パッケージは [開発ガイド](CONTRIBUTING.md) を参照してください。

## 共同開発への参加

[引き継ぎガイド](docs/handoff.md) から、コード構成、開発環境、再現済みの動作を確認してください。Issue ごとに main から作業ブランチを作り、PR でお互いにレビューします。 [開発ガイド](CONTRIBUTING.md) · [AI 共通ルール](AGENTS.md) · [Issues](https://github.com/tstyr/DesktopExtension/issues)

## 開発状況

alpha.4 はポータブル ZIP のプレリリースです。次期開発の優先順位と実機検証待ちは [バックログ](docs/backlog.md) に記録しています。DesktopExtension 本体の公開ライセンスは未決定です。 [変更履歴](CHANGELOG.md) · [要求・検証台帳](docs/requirements.md) · [依存・素材](docs/licenses.md)

## 既知の問題

混在 DPI と複数モニター、HDR、実ゲームやスリープ後の動画、実通知と履歴操作、Explorer 再起動時の復旧、署名済み MSIX の登録・削除は追加の実機検証が必要です。ポータブル版は通知イベントを利用できない環境で約15秒間隔の差分照合を使います。 [既知の問題](docs/known-issues.md) · [alpha.4 仕様](docs/alpha4-specification.md) · [設計](docs/design.md)
