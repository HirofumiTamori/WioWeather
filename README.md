# WioWeather

Wio Terminal を天気表示器にする Arduino スケッチです。Wi-Fi 経由で天気を取得し、現在の天気や3日間の予報を画面に表示します。

## 主な機能

- 現在の天気、気温、湿度、風速と、この先6時間の降水確率を表示
- 今日から3日間の天気予報、最高・最低気温、降水確率を表示
- 体感温度、日の出・日の入り、日照時間、UV指数を表示
- 気象庁アメダスの地点を設定すると、気温・湿度・風速に観測値を使用
- 時刻を NTP で合わせ、夜間は画面のバックライトを自動で暗くする

天気予報には [Open-Meteo](https://open-meteo.com/) を使用します。API キーは不要です。アメダスを設定しない場合や観測値を取得できない場合は、Open-Meteo の値を使用します。時刻は日本標準時です。

## 用意するもの

- Wio Terminal と USB ケーブル
- microSD カード
- インターネットに接続できる Wi-Fi
- Arduino IDE と Wio Terminal 用ボード定義
- ライブラリ: Seeed Arduino rpcWiFi 一式、Seeed Arduino FS、TFT_eSPI、ArduinoJson v7

## セットアップ

1. Arduino IDE に Wio Terminal 用ボード定義と上記のライブラリをインストールします。
2. このリポジトリをダウンロードまたはクローンし、`WioWeather.ino` を開きます。
3. `config.txt.example` を `config.txt` という名前でコピーし、Wi-Fi の SSID とパスワード、表示する地名、緯度・経度を設定します。必要に応じてアメダス地点番号や更新間隔も変更します。
4. `config.txt` を microSD カードのルートに置き、Wio Terminal に挿入します。
5. Arduino IDE でボードに Wio Terminal、ポートに接続先を選び、スケッチを書き込みます。

設定例と各項目の説明は [config.txt.example](config.txt.example) を参照してください。`place` は英数字で指定します。`config.txt` には Wi-Fi パスワードが含まれるため、Git の管理対象から除外しています。

## 操作

- **5方向スイッチの左右**: 現在の天気、3日間の予報、詳細の画面を切り替えます。
- **上ボタン（KEY A）**: 天気をすぐに再取得します。
- 夜間に画面が消灯している場合は、ボタンを押すと30秒間明るくなります。

更新間隔の初期値は15分です。夜間の明るさや時間帯は `config.txt` で変更できます。

## 補助ツール

Wi-Fi の接続確認や天気アイコンのプレビューに使えるツールは [tools/README.md](tools/README.md) を参照してください。
