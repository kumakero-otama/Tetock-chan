# Tetock-chan CoreS3 ドリルLED・音楽再生

起動すると、添付スケッチに沿った赤い前髪と顔を表示します。
目は小判形か上向きの弧、口はなしまたはW字、頬はなしまたは頬線を使います。
5秒ごとに抽選し、80%で小判形の目・口なし・頬線なしの基本の顔を選びます。
同じ組み合わせが出た場合はその表情を保ちます。表情とは別に、両目が短く視線を移します。

純正StackChanのサーボを使い、起動時は正面から約10°上を向きます。
待機中は5〜10秒のランダムな間隔で、左右±12°、上向き7〜17°の範囲から首の角度を選びます。
曲の再生中は1秒ごとに左右約8°へ交互に首を振り、停止すると正面に戻ってから待機動作を再開します。

- 白い顔の部分をタップすると、内蔵スピーカーで「無限ループのうた」を再生・停止します。
  再生のたびに曲の先頭から始まります。再生中は開始時の表情を保ち、視線は動き続けます。
  右上に2種類の黒い音符を0.5秒ごとに交互に表示します。
- 赤い前髪をタップすると、Port AのNeoPixelが先頭から25 ms間隔で赤く点灯し、
  全140個の点灯を保持します。再度タップすると先頭からやり直します。

DINはPort Aの黄色線（GPIO2）、GNDは黒線です。設定はGRB／800 kHz、輝度は12/255です。

Arduino IDEで `drill_led_cores3.ino` を開き、EspressifのESP32パッケージ、
`M5Unified`（依存ライブラリは `M5GFX`）、`Adafruit NeoPixel` を
インストールします。サーボ用に
[M5StackChan BSP 1.1.1](https://github.com/m5stack/StackChan-BSP/tree/e2f3b02dbe7f28e26a02adc72bef3aa2c545e4a0)
と、その依存ライブラリの `IRremoteESP8266`、`M5Unit-NFC` もインストールします。
ボードに `M5CoreS3` を選び、`PSRAM` を `Disabled` にして書き込みます。
パーティション表はスケッチ内の `partitions.csv` を使用します。

楽曲はCoreS3の16 MBフラッシュ内にある専用パーティションに別途書き込みます。
macOSで、元のMP3を指定して次のように変換・書き込みできます。
`esptool` はESP32パッケージに同梱されているv5以降を使います。

```sh
python3 prepare_song.py "無限ループのうた.mp3" /tmp/tetock-song.wav
esptool --chip esp32s3 --port /dev/cu.usbmodem3101 write-flash 0x610000 /tmp/tetock-song.wav
```

USBシリアルでは `R` がLED点灯、`P` が再生、`S` が停止、`L` がリプレイ、
`?` が画面の状態表示、`M` が首の角度の確認です（単位は0.1°）。

目・口などを個別に描く構成は
[M5Stack公式StackChanのアバター](https://github.com/m5stack/StackChan/tree/main/firmware/main/stackchan/avatar)
を参考にしています。顔は `TetoFace.h` に実装しています。
