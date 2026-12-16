# 依存・素材

- Win32、C++/WinRT、Media Foundation、D3D11、Common Controls は Windows の API と SDK を使用。外部ランタイムや OSS のバイナリを同梱していません。
- 実アプリのアイコンは Windows Shell から取得します。各アプリのアイコンファイルは同梱せず、MSIX アイコンはプロジェクトのスクリプトで生成します。
- Open-Meteo の予報データは CC BY 4.0。取得値は日本語ラベルに変換し、温度を表示用に丸めます。無料 API は非商用利用向けです。地名と予報地点の座標を送信します。 [Open-Meteo](https://open-meteo.com/) · [データライセンス](https://open-meteo.com/en/licence) · [利用条件](https://open-meteo.com/en/terms)
- FFmpeg は試験パターンの生成だけに使用し、同梱しません。Lively は Explorer の互換性問題の調査資料です。
