# huz-c62dev

[English](./README.md)

devtools for Huz on HuC62 chipset Emulation System

C のソースから PC-FXGA のプログラム（`.ex`）を作って、エミュレータ `huz` の上でデバッグするための道具です。
当時の開発ツールと、使い方とファイルの形をそろえてあります。DOSBox は要りません。

ファンが作っている、非公式のプロジェクトです。元のハードウェアとソフトウェアの権利を持つ会社とは関係がなく、承認も支援も受けていません。会社名と製品名は、それぞれの持ち主のものです。元の ROM、SDK のバイナリ、マニュアルは、入っていません。

## リポジトリの一覧
| リポジトリ | 中身 | ライセンス |
|---|---|---|
| [huz-c62emu](https://github.com/nekonekotaiyaki/huz-c62emu) | エミュレータ `huz` | GPLv3 以降 |
| [huz-c62manip](https://github.com/nekonekotaiyaki/huz-c62manip) | 設定と起動をする、画面付きのアプリ | GPLv3 以降 |
| [huz-c62env](https://github.com/nekonekotaiyaki/huz-c62env) | ROM、設定のひな形、全部を集める `make_huz.sh` | GPLv3 以降 |
| **huz-c62dev** | 開発ツール（コンパイラー、アセンブラー、リンカー、デバッガー） | GPLv3 以降 |
| [huz-c62sdk](https://github.com/nekonekotaiyaki/huz-c62sdk) | ゲームに入れるライブラリ、ヘッダー、見本のゲーム | zlib |
| [huz-c62tool](https://github.com/nekonekotaiyaki/huz-c62tool) | 画像、音声、動画の変換と、CD のイメージ作り | GPLv3 以降 |

遊ぶときも、ゲームを作るときも、[huz-c62env](https://github.com/nekonekotaiyaki/huz-c62env) から始めてください。`make_huz.sh` が、各リポジトリでできたものを集めて、そのまま使える `huz/` フォルダーを作ります。

## 内容

| ツール | 仕事 | 入力 → 出力 |
|---|---|---|
| `huzcc` | 下の4つを順に呼んで、一度に作る | `.c` `.s` `.o` `.a` → `.ex` |
| `huzcp` | C のプリプロセッサ | `.c` → `.p` |
| `huzc` | C コンパイラー（C90） | `.p` → `.s` |
| `huzas` | V810 のアセンブラー | `.s` → `.o` |
| `huzlk` | リンカー | `.o` `.a` → `.ex` |
| `huzlib` | ライブラリの管理 | `.o` → `.a` |
| `huzdb` | デバッガー。動いている `huz` につなぐ | |

- ソースは UTF-8 で書きます。文字列は、Shift-JIS にして `.o` に入れます（ROM のフォントに合わせるため）
- 標準 C ライブラリはありません。ライブラリは huz-c62sdk にあります
- `long` は `int` と同じ32ビットです

## Build
MSYS2 の UCRT64 のシェルで、gcc / cmake / ninja を用意します。

    pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
    cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -B build
    cmake --build build

`bin/` にできます。テストは `tools/test.sh` です。

## 使い方
`huz/bin` に PATH を通しておきます（huz-c62env の `make_huz.sh` で作った `huz/` フォルダー）。環境変数は要りません。

    huzcc -O game.c -lhuz                     # a.ex ができる
    huzcc -O -o game.ex main.c pad.c -lhuz    # 名前を決めるとき

- `-O` で最適化します。割り込みのハンドラが書き換える変数には、`volatile` を付けてください
- 起動コード（`_startup.o`、`_stack.o`）は、自動で付きます
- 何も付けずに `huzcc` だけを打つと、オプションの一覧が出ます

作った `.ex` は、`huz` を開発の設定（`user/dev.cfg`）で動かしてから、`huzdb` で送ります。

    huzdb
    y game.ex            # 読み込む
    b main               # main で止まるようにする
    rg                   # 実行する
    s                    # 1命令ずつ進める（サブルーチンは、終わるまで）
    l                    # 逆アセンブル
    xa                   # レジスタを見る
    q                    # 終わる（huz を終わらせると、huzdb も次のコマンドで終わる）

`huzdb "y game.ex" rg` のように、コマンドを続けて書くこともできます。コマンドの一覧は、`src/db/command.h` の冒頭にあります。

## 文書
- `docs/design.md` 設計のメモと、確かめ方
- `docs/todo.md` これからの予定
- オプションとエラーの詳しい説明は、各ツールの `src/*/*run.h` の冒頭（`huzlk` は `src/lk/cmdline.h`、`huzdb` は `src/db/command.h`）

## License

GNU General Public License v3.0 以降（GPL-3.0-or-later）。第3版か、それより後の版の、どちらかを選んで、その条件で使えます。無保証です。
全文は [`LICENSE`](./LICENSE) を参照してください。

`include/` のヘッダーだけは、作ったゲームに入るので、zlib License です。全文は [`include/LICENSE`](./include/LICENSE) を参照してください。
このツールで作ったゲームは、どんなライセンスでも配れます。

(C)2026 Huz Project
