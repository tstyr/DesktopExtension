# トップバーと詳細パネル

通常のカプセルはモジュールの順序と寸法を維持する。詳細を開いたタブだけをアクセントで示す。天気、コントロール、監視、壁紙、通知、メディアはバーの中央下に別のウィンドウで表示する。選択中のタブを再度押す、Esc を押す、または外側をクリックすると閉じる。検索と設定は独立したウィンドウで開く。

## 描画と入力

詳細の最終寸法を確保して、開閉中は表示・入力リージョンを更新する。ガラスのピクセルバッファは寸法と素材が変わる時に描画する。通常バーの幅は曲名などの表示内容に応じて変わる。詳細を選択したことによる通常バーの再配置は発生しない。

開閉は `QueryPerformanceCounter` の経過時刻で補間する。モニターのリフレッシュレートから次の更新時刻を求め、高分解能の待機タイマーを使う。処理が遅れた場合は経過時刻に追いつく位置へ更新する。Windows のアニメーション無効またはアプリの「動きを抑える」が有効なら即時に開閉する。 [Windows の待機タイマー](https://learn.microsoft.com/windows/win32/api/synchapi/nf-synchapi-createwaitabletimerexw) · [ウィンドウリージョン](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwindowrgn)

## 検証方法

実行中の DesktopExtension を終了し、全画面アプリを抜けた対話デスクトップで実行する。

```powershell
cmake --preset win-x64
cmake --build --preset release --parallel
./tests/Smoke.ps1 -Case Dropdown
```

この試験は、メディアサービスのない起動で時計と操作ボタンが表示されること、開閉中に全モジュールのウィンドウ座標が変わらないこと、天気への切り替え、閉じる途中の反転と Esc を検査する。`work/smoke/Dropdown.log` の `Dropdown opened` と `Dropdown closed` は、アプリがリージョンを実際に更新した回数と最大間隔。モニターが提示したフレーム数は画面キャプチャや DWM の計測で別途検証する。
