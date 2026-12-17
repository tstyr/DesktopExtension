# DesktopExtension v0.1.0-alpha.4

Windows 11 x64 向けのネイティブ・デスクトップ拡張です。ベクターアイコンの可変カプセル、重なり検出付き Dock、フレームレスの検索・アプリ一覧、日本語のサイドバー設定を備えます。[要求・検証台帳](docs/requirements.md)

トップバーと Dock は半透明の素材と連続した角丸で描画します。設定はサイドバーと独立したスクロール領域を持ち、端をドラッグしてサイズを変えられます。「外観」ではガラスとソフト半透明、ライト・ダーク・システム連動、壁紙からのアクセント取得を選べます。 [描画とレイアウト](docs/alpha4-rendering.md)

時計をクリックすると、その真下に月間カレンダーが開きます。CPU/RAM 使用率からは Windows のタスク マネージャーを開けます。 [トップバーの詳細](docs/topbar-dropdown.md)

## 共同開発の入口

- 初めて参加する場合は、現行の仕様、実装場所、確認済みの動作、残件をまとめた [引き継ぎガイド](docs/handoff.md) を読んでください。
- 配布版は [GitHub Releases](https://github.com/tstyr/DesktopExtension/releases) にあります。開発は `main` から作業ブランチを作り、Issue と Pull Request で進めます。 [開発ガイド](CONTRIBUTING.md) · [Issues](https://github.com/tstyr/DesktopExtension/issues)

## 起動

ポータブル ZIP を展開して DesktopExtension.exe を実行します。初回はバーと Dock を作成し、復旧ガードの起動確認後に標準タスクバーを隠します。バーの右クリックと「操作」パネルから設定を開けます。Ctrl+Alt+Space はアプリ検索です。

動画は設定の「壁紙」から選びます。既定では通常作業中と最大化中も再生し、判別できた全画面ゲームで停止します。「全画面で停止する実行ファイル名」にゲームの .exe 名を指定できます。全画面ブラウザー等は、登録した停止条件に該当する場合に停止します。

通知は設定の「通知」で連携を有効にします。Windows が通知アクセスを許可した場合に表示します。永続履歴を別途有効にすると、同じ Windows ユーザーで復号できる形式で保存します。通知本文は診断ログに出力しません。天気を有効にし、市区町村を設定すると Open-Meteo に地名と予報地点の座標を送信します。

標準タスクバーを出したまま試す場合は PowerShell で次を実行します。

```powershell
.\DesktopExtension.exe --keep-taskbar --settings
```

検索画面を直接開くには DesktopExtension.exe --open search を使います。壁紙ギャラリーではサムネイルを選んで「適用」を押すか、同じサムネイルをもう一度選びます。

外観ページは `DesktopExtension.exe --open settings-appearance` で直接開けます。設定のウィンドウサイズは端のドラッグ、または Alt+Space の「サイズ変更」で調整できます。

## 復旧

Ctrl+Alt+Shift+F12、バーの右クリック、設定の「互換性・復旧」から標準タスクバーを一時表示できます。UI が使えない場合は次を実行します。

```powershell
Start-Process .\DesktopExtension.exe -ArgumentList '--restore-windows' -Wait
```

設定を読み込まずに起動するには --safe-mode を使用します。通常終了、設定破損、アンインストールは [復旧手順](docs/recovery.md) を参照してください。

## ビルド

確認環境は Visual Studio 2022 Build Tools 17.14、MSVC 14.44.35207、Windows SDK 10.0.26100.0、CMake 4.4.4 です。C++20、Win32、C++/WinRT、Media Foundation を使用します。MSVC ランタイムは静的リンクです。

```powershell
cmake --preset win-x64
cmake --build --preset release --parallel
.\work\vs2022\Release\DesktopExtension.exe --keep-taskbar
```

cmake --build --preset debug で Debug を生成できます。tests/Smoke.ps1 は対話デスクトップ上でタスクバーと動画の試験を実行します。 [alpha.4 実機検証](docs/alpha4-validation.md)

## パッケージと署名

alpha.4 の配布成果物はポータブル ZIP と単体の x64 Release 版です。packaging/Build-Msix.ps1 は開発用 MSIX の生成に使用できます。このマシンでは alpha.1 の未署名アプリ登録が 0x80073D2B で拒否されました。署名済み MSIX の登録と削除は未検証です。

実用配布用の MSIX を作る場合は、配布環境で信頼される署名証明書の Subject を -Publisher に指定して再生成し、SDK の SignTool で SHA-256 署名します。そのパッケージを Add-AppxPackage で検証してください。署名済み版でのインストール・削除試験は未実施です。 [Microsoft の未署名 MSIX ガイド](https://learn.microsoft.com/windows/msix/package/unsigned-package)

## 記録

- [初期仕様 v1.0](docs/specification.md) · [alpha.2 仕様](docs/alpha2-specification.md) · [alpha.3 仕様](docs/alpha3-specification.md) · [要求・検証台帳](docs/requirements.md)
- [alpha.4 仕様](docs/alpha4-specification.md) · [変更履歴](CHANGELOG.md) · [alpha.4 実機検証](docs/alpha4-validation.md) · [alpha.4 性能比較](docs/alpha4-performance.md)
- [環境](docs/environment.md) · [設計](docs/design.md) · [M0 API 検証](docs/m0.md)
- [alpha.1 受け入れ試験](docs/validation.md) · [alpha.2 性能比較](docs/alpha2-performance.md) · [復旧](docs/recovery.md) · [既知の制約](docs/known-issues.md) · [ライセンス](docs/licenses.md)
