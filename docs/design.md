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
