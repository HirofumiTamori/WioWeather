# tools/

開発用の補助ツール。Arduino はスケッチ直下と `src/` しかコンパイルしないので、ここは本体のビルドに影響しない。

- **iconsim/**: `WeatherIcons.h` のアイコン一覧を PC で描いて `preview.png` に出す。`sh tools/iconsim/build.sh`
- **WioScan/**: 周りの WiFi を 10 秒ごとにスキャンしてシリアルに出すスケッチ (SSID / 強さ / チャネル)。
- **WioConn/**: WiFi 接続の切り分け用スケッチ。SSID だけ / 2.4GHz の BSSID 指定 / 5GHz の BSSID 指定 の3通りで接続を試す。
  `SSID_` と `PASS_` を書き換えて使い、パスワードを入れたまま保存しないこと。

書き込み例: `arduino-cli compile --fqbn Seeeduino:samd:seeed_wio_terminal -u -p /dev/ttyACM0 tools/WioScan`
