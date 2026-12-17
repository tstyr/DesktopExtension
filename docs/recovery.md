# 復旧手順

Ctrl+Alt+Shift+F12、バーの右クリック、「互換性・復旧」のいずれかで「標準タスクバーを一時表示」を実行します。UI が使えない場合は、ポータブル版の展開先で次を実行します。

```powershell
Start-Process .\DesktopExtension.exe -ArgumentList '--restore-windows' -Wait
```

- alpha.4 の単独復旧コマンドは、復旧記録がない場合も現在の Explorer のタスクバーに表示を要求します。記録がある場合は、記録に一致する Explorer ウィンドウへ表示を要求してから記録を処理します。これにより、先にキューへ入った非表示要求より後に表示要求が届きます。Windows のタスクバー設定は変更しません。 [ShowWindowAsync](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-showwindowasync)
- 通常終了はバーの右クリック「終了」、または DesktopExtension.exe --exit を使います。
- メインプロセスが異常終了したときは、ガードが対象の Explorer ウィンドウを照合して復旧します。ガードも停止した場合は単独の復旧コマンドを実行します。OS の作業領域が残った場合は、復旧とアプリ終了の後にエクスプローラーを再起動するか、サインアウトして戻ってください。
- 設定破損時はアプリを終了し、DesktopExtension.exe --safe-mode --settings を使います。設定フォルダーに settings.json.bak がある場合は、別の場所へコピーしてから「一般」でインポートします。破損した設定は settings.json.invalid-* として保持します。
- settings.json がなく settings.json.bak がある場合は、起動時にバックアップを読み込みます。バックアップも読み込めない場合は、タスクバーを隠す設定と上部領域の予約を無効にして、既定値で起動します。この後の保存で settings.json.bak は上書きされるため、内容を調べるときは先に別の場所へコピーします。手作業で初期状態に戻すときは、アプリを終了してから両方のファイルを移動します。設定画面の「初期化する」も使えます。
- 保存時の置き換えが途中で失敗し、新しいファイルを移動できなかった場合は、保存先に settings.json.tmp-*（書き出しでは、指定したファイル名に .tmp-* を付けた名前）が残ります。手動復旧用で、アプリは自動では読み込まず、削除もしません。使うときは別の場所へコピーし、ファイル名の末尾を .json にしてから「一般」でインポートします。書き込み中の強制終了で残った .tmp-* は、内容が不完全な場合があります。
- ポータブル版は、終了、単独復旧、タスクバーの表示確認、展開先の削除の順で取り除けます。設定フォルダーは %LOCALAPPDATA%\DesktopExtension です。壁紙の原本は参照元に残ります。
- 永続通知履歴を有効にした場合、同じフォルダーに notification-history.dat ができます。設定で永続履歴を無効化すると、そのファイルを削除します。標準通知はこの操作で削除されません。
- 読み込めない notification-history.dat は、次の保存の直前に notification-history.dat.unreadable へ退避します。同じ名前のファイルがある場合は置き換えず、notification-history.dat.unreadable-1 のように番号を付けます。退避ファイルは自動では読み戻しません。それぞれ内容の最終保存から7日を過ぎると次の読み込みか保存で削除し、永続履歴を無効化した場合はすべて削除します。
- 署名済みパッケージではアプリ内の復旧と終了を先に行い、Windows の「インストールされているアプリ」で削除します。MSIX のデータ仮想化と削除後の復元は未検証です。

## 開発プロファイルの復旧

`--dev-profile` で起動しても、単一インスタンスの制御と `%LOCALAPPDATA%\DesktopExtension\taskbar-<セッションID>.state` は配布版と共通です。通常の `--restore-windows` はどちらのモードでも使えます。ガードの診断ログ、設定、履歴は起動時に選んだプロファイルに記録されます。 [開発プロファイル](../CONTRIBUTING.md#開発プロファイル)

開発版を終了するには `DesktopExtension.exe --dev-profile --exit` を使います。標準タスクバーの表示を先に戻したい場合は、同じ EXE の `--restore-windows` を実行します。
