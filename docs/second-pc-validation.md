# 別の Windows 11 PC での確認

共同開発者は PR #32 の対象コミットと手元の `git rev-parse HEAD` を揃えます。OS ビルド、GPU、表示倍率、解像度、Hz、画面数、接続方式を PR に記録します。 [Issue #1](https://github.com/tstyr/DesktopExtension/issues/1) · [開発ガイド](../CONTRIBUTING.md)

1. Visual Studio 2022 Build Tools の C++ デスクトップ開発、Windows SDK `10.0.26100.0`、CMake 4.2 以上を用意します。以下をクローンしたリポジトリのルートで実行します。

```powershell
cmake --preset win-x64
cmake --build --preset release --parallel
ctest --preset win-x64-release
cmake --build --preset debug --parallel
ctest --test-dir work/vs2022 -C Debug --output-on-failure
```

2. 配布版を通常終了してから `DesktopExtension.exe --dev-profile --keep-taskbar --settings` で起動します。配布版の設定・通知履歴のハッシュを起動前後に記録し、開発版の設定を変更して再起動したときも一致することを確認します。画面キャプチャには個人の通知、位置情報、ファイル名を残さないでください。
3. 利用可能な倍率とHzごとに、トップバー両端のクリック、パネル開閉と途中反転、設定のリサイズ・スクロール、明暗、入力欄、ランチャーのページとフォルダーからの戻りを確認します。明るさスライダーは対応・非対応の両環境で確認します。 [Issue #3](https://github.com/tstyr/DesktopExtension/issues/3)
4. 終了し、`--restore-windows` で標準タスクバーが表示されることを確認します。標準タスクバー非表示とガードの試験は、作業を中断できる環境で開発プロファイルを使って行います。Explorer再起動などは事前に利用者と調整します。 [復旧手順](recovery.md)

```powershell
.\tests\Smoke.ps1 -Case Taskbar -DevelopmentProfile
```

報告には対象 SHA、環境、ビルドと CTest の結果、実機で操作した項目、再現手順、未検証の条件を添えます。実ゲームと検証用 EXE、実際の表示倍率と形状テストは別々に記録します。
