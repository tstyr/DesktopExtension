# 開発ガイド

初回は [引き継ぎガイド](docs/handoff.md) と [要求・検証台帳](docs/requirements.md) を参照してください。基準の配布版は `v0.1.0-alpha.4` です。

## 環境と初回ビルド

- Windows 11 x64、Git、Visual Studio 2022 または Build Tools 2022 の「C++ によるデスクトップ開発」。MSVC v143 x64/x86 と Windows 11 SDK `10.0.26100.0` を選びます。
- CMake 4.2 以上。alpha.4 の実績は CMake 4.4.4、MSVC 14.44.35207 です。 [検証環境](docs/environment.md)
- プロジェクトは C++20 と Windows SDK でビルドします。FFmpeg は動画試験素材を作る場合、Python と Pillow はブランド素材を再生成する場合に使います。

招待を受けて GitHub にサインインしたら、PowerShell で実行します。

```powershell
git clone https://github.com/tstyr/DesktopExtension.git
Set-Location DesktopExtension
cmake --preset win-x64
cmake --build --preset release --parallel
.\work\vs2022\Release\DesktopExtension.exe --keep-taskbar --settings
```

開発版を起動する前に稼働中の DesktopExtension を終了してください。別のコピーと開発版は、同じ Windows ユーザーでは単一インスタンスと `%LOCALAPPDATA%\DesktopExtension` の設定を共有します。開発中のテストで普段の設定を切り離したい場合は、別の Windows ユーザーで確認します。

## Issue からマージまで

1. Issue に現象・目的、対象外、完了条件を書き、担当を決めます。同じファイルや機能を変更する場合は先に相談します。
2. `main` を更新し、Issue ごとに作業ブランチを作ります。例は `fix/42-capsule-frame-time` です。
3. PR を開き、`Closes #42` で Issue を結びます。変更内容、Windows のビルド・DPI・Hz、確認した操作、未検証項目、復旧への影響を記録します。UI 変更には該当箇所の PNG または短い録画を添えます。
4. お互いがレビューし、CI と該当する実機試験の結果を確認して `main` へマージします。共同作業中は `main` への直接 push を避けます。

```powershell
git switch main
git pull --ff-only
git switch -c fix/42-capsule-frame-time
```

## 検証と復旧

| 範囲 | 確認方法 |
|---|---|
| Windows CI | x64 Release をコンパイルし、100・125・150・200%相当の形状と入力リージョンを検査します。 |
| 設定・描画・Dock | Windows 11 の対話デスクトップで、対象ページ、明暗、リサイズ、クリック領域を確認します。 |
| タスクバー・動画 | 対話デスクトップで `tests/Smoke.ps1 -Case Taskbar` / `-Case Video` を実行します。動画試験では H.264 素材と、検証ウィンドウが前面にあることが必要です。 |
| 性能 | `tests/Measure-Alpha3.ps1` で、基準 EXE と候補 EXE を同じ条件で順に計測します。パネルを閉じたアイドルと動画再生は別に記録します。 |

タスクバー試験は標準タスクバーを一時的に隠し、試験用アプリを強制終了する手順を含みます。通常作業を保存してから実施します。復旧は `Ctrl+Alt+Shift+F12` または、ビルドした EXE の `--restore-windows`。設定の影響を避けた起動は `--safe-mode` を使います。 [実機試験の詳細](docs/alpha4-validation.md) · [復旧手順](docs/recovery.md)

## 配布・共有

配布の基準は Git タグと GitHub Releases のプレリリースです。更新時は `CHANGELOG.md`、[要求・検証台帳](docs/requirements.md)、既知の問題、テスト結果を更新します。ローカル生成物は `work/`、配布物は `outputs/` に置きます。

Issue や PR に添付するログと画像は必要な箇所に絞り、通知本文、ファイルの個人パス、地点などを伏せます。設定、通知履歴、署名鍵は各自の環境で管理します。素材と依存条件は [ライセンス資料](docs/licenses.md) を参照してください。プロジェクトの公開ライセンスは二人で決定します。
