# Tetock-chan ドリルLED試作

M5Stack BasicのPort Aで70個のアドレス指定RGB NeoPixelを制御するテストです。
DINはPort Aの黄色線（GPIO21）、GNDは黒線を想定しています。白線
（GPIO22）をDINにつないでいる場合はスケッチの `kDataPin` を22に変更してください。
LEDの設定はGRB／800 kHz、試験時の輝度は12/255です。

| ボタン | 動作 |
| --- | --- |
| A | 先頭から白で1個ずつ点灯し、全70個が点灯した状態を保持 |
| B | 先頭から赤で1個ずつ点灯し、全70個が点灯した状態を保持 |
| C | 全70個に虹色のグラデーションを表示し、色を連続的に移動 |

電源投入時は本体の画面に「Tetock-chan」とボタンの案内を表示し、LEDは消灯します。演出の途中でも別のボタンで切り替えられます。
USBシリアル（115200 bps）でも大文字の `A`、`B`、`C` で同じ動作を
呼び出せます。`0` で消灯します。

Arduino IDEで `drill_led_test.ino` を開き、EspressifのESP32ボード
パッケージと `Adafruit NeoPixel`、`M5GFX` ライブラリをインストールし、
ボードに `M5Stack-Core-ESP32` を選んで書き込みます。
