# c62dev 設計メモ

## 方針
- c62emu と同じく、マニュアル（SDK付属文書、実物）で確認できたことだけを実装する。推測は CAUTION とし、各ヘッダ冒頭に一覧する。
- ROM、書籍サンプル、SDK のバイナリは、このリポジトリに置かない。テストは、コードで組んだバイト列で行う。
  実物との照合は、環境変数 `C62DEV_SAMPLES` にフォルダーを入れたときだけ動く（ローカル専用）。
- fxld（PC側ローダ）のソースは、ファイル形式の事実の確認だけに使い、コードは写さない（ライセンス不明）。
- 作るもの: huzlk（リンカー）、huzdb（FXDB互換のホスト側デバッガ）、共通ライブラリ。cc、cp、as は作らない
  （fxcc -c と fxas は DOSBox で動く見込み。fxlk はボードチェックで動かないため、huzlk で置き換える）。

## ディレクトリ
- `src/common` 型定義
- `src/lib/hufile` .o（HuOBJ）と .ex（HuEXE）の読み書き（実装済み）
- 予定: `src/lk`（huzlk）、`src/db`（huzdb）、`src/utility`、`tools`、`test`

## hufile
ファイル形式は `src/lib/hufile/hufile.h` の冒頭に書いてある。実物（LIST1.O/EX、_STACK.O、_STARTUP.O、p_entry.o）は
読み込み→書き出しで 1バイトも変わらないことを確認済み。コマンドデータ（リロケーション）は、まだ生のバイトのまま持つ。

## ROM の BIOS 入口（PIOLIB の読み取り結果）
PIOLIB の `___pio_entry` は、r12 = 0xFFF00008 にして `jmp [r12]` で ROM を呼ぶ。r10 = 0x1B、r11 = 関数番号（pio_putstr は 11）、
引数は ra0（r6）。ROM 側に、この入口が必要。

## リロケーション（コマンドデータ）の解読結果
形式と CAUTION は `hufile.h` に書いた。実物（SDK の .A 7本、_STARTUP.O ほか）の、コマンドデータの大半が解釈→書き出しで一致する。
- 対応: フラグ 0x80（種類 0x03 word32、0x05 disp16、0x10 lo、0x17 hi1、0x1B jal）、フラグ 0x81（絶対アドレスの jal）
- 未対応: VLIB.A、VPSGLIB.A の一部（フラグ 0x82、0x84、0x88、0x89 の、式の形に見える記録）。huzlk は、これを含む部品を、エラーにして止める
- _STARTUP.O は、jal 0xFFF0000C（ROM）を2か所で呼ぶ。ROM の 0xFFF0000C にも、入口が要る（BIOS 表 0xFFF00008 の隣）

## ライブラリ（.A）と識別子
- 識別子は 8バイト（"HuOBJ001"、"HuEXE001"、"HuLIB001"）で、その後ろの4バイトは作成日時（1970年からの秒数）だった。
  前に「HuOBJ0010 と 0011」と見ていたのは、日時の先頭バイト（0x30、0x31）が文字の '0'、'1' に見えていただけ。
- .A の形式は `src/lib/hufile/hulib.h` の冒頭に書いた。部品の表、公開シンボルの索引、.o の並び。SDK の .A 7本は、
  読み込み→書き出しで1バイトも変わらない。部品名は31文字まで（表の幅から。SDK の制限は不明）。
