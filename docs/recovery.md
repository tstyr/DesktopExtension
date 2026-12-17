# 復旧手順

Ctrl+Alt+Shift+F12、バーの右クリック、「互換性・復旧」のいずれかで「標準タスクバーを一時表示」を実行します。UI が使えない場合は、ポータブル版の展開先で次を実行します。

```powershell
Start-Process .\DesktopExtension.exe -ArgumentList '--restore-windows' -Wait
```

- alpha.4 の単独復旧コマンドは、復旧記録がない場合も現在の Explorer のタスクバーに表示を要求します。記録がある場合は、記録に一致する Explorer ウィンドウへ表示を要求してから記録を処理します。これにより、先にキューへ入った非表示要求より後に表示要求が届きます。Windows のタスクバー設定は変更しません。 [ShowWindowAsync](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-showwindowasync)
- 通常終了はバーの右クリック「終了」、または DesktopExtension.exe --exit を使います。
- メインプロセスが異常終了したときは、ガードが対象の Explorer ウィンドウを照合して復旧します。ガードも停止した場合は単独の復旧コマンドを実行します。OS の作業領域が残った場合は、復旧とアプリ終了の後にエクスプローラーを再起動するか、サインアウトして戻ってください。
- 設定破損時はアプリを終了し、DesktopExtension.exe --safe-mode --settings を使います。設定フォルダーに settings.json.bak がある場合は、別の場所へコピーしてから「一般」でインポートします。破損した設定は settings.json.invalid-* として保持します。
- 復旧記録（`taskbar-<セッションID>.state`）の扱いは次のとおりです。
  - 内容を解釈でき、記録に一致するタスクバーがすべて表示された場合に限り削除します。表示に失敗したトレイがあれば記録を残し、他のトレイの表示は続けます。
  - 破損した記録（空、ヘッダー不一致、途中で切れた行、数値以外や桁あふれ、余分な文字、記録が 0 件など）は、現在のすべてのタスクバーに表示を要求し、表示を確認できた後で `taskbar-<セッションID>.state.invalid-*` に改名して保持します。表示を確認できない間は元の名前で残し、次回の起動や `--restore-windows` で再試行します。
  - ファイルを開けない、または読み取れない場合は記録を変更せず、起動は中止します。`--restore-windows` と UI の一時表示は現在のタスクバーに表示を要求しますが、`--restore-windows` は終了コード 3 を返します。解消しない場合は、タスクバーの表示を確認してから該当ファイルを手動で移動してください。
- ポータブル版は、終了、単独復旧、タスクバーの表示確認、展開先の削除の順で取り除けます。設定フォルダーは %LOCALAPPDATA%\DesktopExtension です。壁紙の原本は参照元に残ります。
- 永続通知履歴を有効にした場合、同じフォルダーに notification-history.dat ができます。設定で永続履歴を無効化すると、そのファイルを削除します。標準通知はこの操作で削除されません。
- 署名済みパッケージではアプリ内の復旧と終了を先に行い、Windows の「インストールされているアプリ」で削除します。MSIX のデータ仮想化と削除後の復元は未検証です。

## 開発プロファイルの復旧

`--dev-profile` で起動しても、単一インスタンスの制御と `%LOCALAPPDATA%\DesktopExtension\taskbar-<セッションID>.state` は配布版と共通です。通常の `--restore-windows` はどちらのモードでも使えます。ガードの診断ログ、設定、履歴は起動時に選んだプロファイルに記録されます。 [開発プロファイル](../CONTRIBUTING.md#開発プロファイル)

開発版を終了するには `DesktopExtension.exe --dev-profile --exit` を使います。標準タスクバーの表示を先に戻したい場合は、同じ EXE の `--restore-windows` を実行します。
