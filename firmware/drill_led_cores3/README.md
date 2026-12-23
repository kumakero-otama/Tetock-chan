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

## VOICEPEAK重音テトのセリフをUSBで再生（試作）

MacにVOICEPEAK重音テトをインストール・認証し、CoreS3へこのスケッチを書き込んでください。
楽曲の再生を停止し、Arduinoのシリアルモニタを閉じた状態で実行します。

```sh
python3 -m venv .venv
.venv/bin/python -m pip install pyserial
.venv/bin/python speak.py "こんにちは！重音テトだよ。" --port /dev/cu.usbmodem3101
```

MacでVOICEPEAKの非対話コマンドを呼び出し、WAVを16kHz・モノラル・16bit PCMへ変換します。
通常は低遅延のストリーミング再生を使います。VOICEPEAKが一時WAVに書き足すPCMを生成中から読み取り、
16kHzへ変換しながら8192バイト（約0.256秒）ずつ送信します。本体は3つのバッファを交互に使って
受信と再生を重ねます。PCM全体を本体のRAMに確保しないため、従来の10秒制限もストリーミングには適用されません。
旧来の全量転送を使う場合は `speak.py --buffered "こんにちは！" --port /dev/cu.usbmodem3101` と指定します。
ストリーミングはPython 3.9〜3.12の標準ライブラリ audioop を利用します。
## Wi-Fi経由でセリフを再生

最初の一回だけCoreS3をUSBに接続してネットワークを設定します。
Wi-FiのSSID・パスワードは入力時に本体へ渡し、本体のNVSに保存されます。
Macには接続用トークンとホスト名を保存します。

```sh
.venv/bin/python configure_wifi.py --port /dev/cu.usbmodem3101
.venv/bin/python speak.py "こんにちは！重音テトだよ。"
```

CoreS3とMacが同じネットワークに接続された後はUSBケーブルを抜いても再生できます。
ホスト名が解決しない場合は、設定時に表示されたIPアドレスを `--host` で指定できます。
USB接続で喋らせる場合は `--port` を指定します。
Wi-Fiはローカルネットワーク内の利用を想定し、TCPポート8765を使います。音声・認証トークンの転送は暗号化されていないため、外部へポートを公開しないでください。
楽曲の停止中にセリフを送信します。通常はUSBと同じストリーミング方式を使い、旧来の全量転送も `--buffered` で指定できます。

## ウェイクワード「テトさん」の試作

音声認識の初期試作はMacのマイクで日本語音声を認識し、Wi-Fi経由で本体へ呼びかけを通知します。
本体は素早く上を向き、左右に首を振ってから普段の待機姿勢へ戻ります。
CoreS3内蔵マイクによる録音や、応答会話の認識は次の段階です。

```sh
.venv/bin/python -m pip install 'vosk==0.3.44' sounddevice
mkdir -p "$HOME/.local/share/tetock-chan/models"
curl -fL https://alphacephei.com/vosk/models/vosk-model-small-ja-0.22.zip -o /tmp/vosk-model-small-ja-0.22.zip
unzip /tmp/vosk-model-small-ja-0.22.zip -d "$HOME/.local/share/tetock-chan/models"
.venv/bin/python wake.py
```

Macのマイク利用が初めての場合は、macOSのマイク許可が必要です。
USBを使う場合は `wake.py --usb` （ポートを自動検出）または
`wake.py --port /dev/cu.usbmodem3101` で起動します。聞き取りは実行中のみ行われます。
USB接続が切れても待受を続け、次の呼びかけ時に接続を再確認します。
USBシリアルで `A` を送ると、ウェイクワード反応の動きだけを試すこともできます。


### 音声操作

「テトさん」と呼びかけるとキョロキョロし、10秒以内に次の命令を受け付けます。
「テトさん、ライトをつけて」のように続けて話すこともできます。

- 「ライトをつけて」「ドリルを光らせて」：赤いドリルLEDが順番に点灯
- 「ライトを消して」「ドリルを消して」：点灯アニメーションを止め、全ドリルLEDを消灯
- 「曲かけて」「曲をかけて」：無限ループのうたを再生
- 「曲止めて」「曲を止めて」「止めて」：再生停止

命令を1回実行するとウェイクワードの待受に戻ります。

### 自由な雑談（Mac側の試作）

`talk.py` は限定語彙Voskで「テトさん」と既知の操作を検出し、自由な発話をWhisperで文字起こしします。
確定した操作文を完全一致で照合し、対応する命令を本体に送ります。
その他の発話はChatGPTにログイン済みのCodex CLIを非対話モードで呼び出し、
VOICEPEAKを生成途中からストリーミング再生して返答します。キャラクターは重音テト本人として設定し、
卓上ロボットの身体を使った架空の体験談を話さないようにします。脈絡のない発言や聞き間違いらしい内容は、自然な短い聞き返しで会話をつなぎます。
会話履歴は実行中の直近数往復を保持します。LLMが返答とともに、利用者への問いかけがあり返事を待つべきかを判断します。
問いかけの場合は発声完了後に録音開始音が鳴り、12秒以内にウェイクワードなしで答えられます。
会話が一区切りついた場合や、返事がない場合は待機に戻ります。
確定したウェイクワードで録音開始音が鳴り、12秒以内に話し始めます。話し終わると録音終了音が鳴り、
認識された日本語を画面下部の字幕に表示します。認識結果の信頼度が低いときは字幕で知らせ、LLMへの送信を控えます。

```sh
.venv/bin/python -m pip install 'faster-whisper==1.2.1' webrtcvad-wheels
.venv/bin/python -c 'from faster_whisper import WhisperModel; from pathlib import Path; WhisperModel("large-v3-turbo", device="cpu", compute_type="int8", download_root=str(Path.home()/".local/share/tetock-chan/models/faster-whisper-large-v3-turbo"))'
.venv/bin/python talk.py --usb --debug
```

`--debug` を指定すると文字起こしと返答が表示されます。先にUSB待受の `wake.py` を停止してから起動します。
`--host` で設定済みのWi-Fi本体を指定する方法、`--wav` で録音済み音声を使う実験も用意しています。

macOSでは起動元のマイク許可が必要です。このMacでは、launchctlから起動したプロセスが無音の入力を受け取ったため、
マイク許可のある前面のターミナルから実行しています。実行中はウェイクワードを待ち続けます。


### 2026年12月23日の追加表示・認識改善

- 左上にM5.Powerのバッテリー残量（％）と充電中のマークを表示。2秒ごとに更新。
- 下部にユーザーの文字起こしとテトさんの応答を字幕表示（話者名つき）。長文は2行ごとにページ送り。会話が一区切りついた場合や操作が終わった3秒後に字幕を消す。問いかけへの返事を待つ間はテトさんの字幕を保持する。次の呼びかけ・字幕で消去予約を取り消す。
- 録音開始・終了音を本体のスピーカーから出力。440 Hzと587 Hzの2音を専用チャンネルの小さい音量で鳴らす。
- 既定の雑談用STTは多言語Whisper large-v3-turbo（Apple SiliconではMPS float16）に変更。
  固有名詞のヒント、信頼度の判定と、質問への返事を待つ場面に限定した追加録音で誤反応を減らす。
  小さいモデルを比較するときは `talk.py --whisper-model small --usb`。
