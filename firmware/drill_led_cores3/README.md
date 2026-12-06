# Tetock-chan CoreS3 ドリルLED・音楽再生

起動すると「Tetock-chan」と「無限ループのうた」を表示します。
「再生」で曲を最初から再生し、「停止」で再生を止めます。
「リプレイ」は再生中でも曲を最初からかけ直します。
音はCoreS3の内蔵スピーカーから出ます。

操作ボタン以外の画面をタップすると、Port AのNeoPixelが先頭から25 ms間隔で
赤く点灯し、全140個の点灯を保持します。再度タップすると先頭からやり直します。
DINはPort Aの黄色線（GPIO2）、GNDは黒線です。設定はGRB／800 kHz、輝度は12/255です。

Arduino IDEで `drill_led_cores3.ino` を開き、EspressifのESP32パッケージ、
`M5Unified`（依存ライブラリは `M5GFX`）、`Adafruit NeoPixel` を
インストールします。ボードに `M5CoreS3` を選び、`PSRAM` を `Disabled` にして書き込みます。
パーティション表はスケッチ内の `partitions.csv` を使用します。

楽曲はCoreS3の16 MBフラッシュ内にある専用パーティションに別途書き込みます。
macOSで、元のMP3を指定して次のように変換・書き込みできます。
`esptool` はESP32パッケージに同梱されているv5以降を使います。

```sh
python3 prepare_song.py "無限ループのうた.mp3" /tmp/tetock-song.wav
esptool --chip esp32s3 --port /dev/cu.usbmodem3101 write-flash 0x610000 /tmp/tetock-song.wav
```

USBシリアルでは `R` がLED点灯、`P` が再生、`S` が停止、`L` がリプレイ、
`?` が状態表示です。
