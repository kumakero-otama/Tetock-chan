# Tetock-chan CoreS3 ドリルLED試作

起動すると「Tetock-chan」と「CoreS3 | 140 LEDs」を表示します。画面の
どこでもタップすると、Port AのNeoPixelが先頭から25 ms間隔で赤く点灯し、
全140個の点灯を保持します。もう一度タップすると先頭からやり直します。

本体の電源ボタンを短く押すと、内蔵スピーカーからドレミファソラシドが
鳴ります。LEDの点灯中でも音階を鳴らせます。

DINはPort Aの黄色線（GPIO2）、GNDは黒線を想定しています。
LEDの設定はGRB／800 kHz、試験時の輝度は12/255です。

Arduino IDEで `drill_led_cores3.ino` を開き、EspressifのESP32ボード
パッケージと `M5Unified`（依存ライブラリは `M5GFX`）、
`Adafruit NeoPixel` をインストールします。ボードに `M5CoreS3` を選んで
書き込みます。USBシリアルでは `R` で赤の点灯、`S` で音階の再生、
`?` で画面とタッチの状態を確認できます。
