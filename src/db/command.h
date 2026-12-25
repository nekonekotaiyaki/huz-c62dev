//--------------------------------------------------------------------------------------------------
// File		: command.h
// Desc		: huzdb のコマンド。書式は FXDB.TXT（第3章、第4章）に合わせる
//
// 【対応するもの】
//   d[size] [<range>]        メモリの表示。size は b、h、w
//   y <filename>             .ex を読み込む（プログラムとシンボル）。続けて g と打てば、先頭から動く
//   y@ <filename>            シンボルだけを読み込む（.ex か、リンカーの -y のシンボルファイル）
//   r <filename>             .ex のプログラムだけを読み込む
//   r@ <filename> [address]  バイナリを読み込む（address を省略すると 0。FXDB.TXT のとおり）
//   rg [address]             実行する。CTRL+C で止める。address を省略すると __start、なければ main から
//                            （main のときは、sp をゼロページの終わり 0x7E00 にする）
//   g [address]              続きから（または address から）実行する。CTRL+C で止める
//   p [name]                 シンボルの一覧。name には * ? [x..y] が使える
//   xa                       全レジスタの表示
//   rst                      リセット
//   q                        終了
//   g、rg で動いているプログラムが pio_putchar、pio_putstr で表示した文字は、その場で表示する
//   コマンドは ; で区切って、1行に複数書ける
//   range は「start l長さ」か「start end」（end を含む）。数値は16進。% は2進、\ は8進、@ は10進
//   アドレスには、シンボルも書ける（main、.main）。16進数としても読める名前（add など）は、「.」を付ける
// 【CAUTION】
//   - d の表示の形は、実機の FXDB の画面（バイト表示）に合わせた。h、w の並べ方、範囲を省略したときの長さ（0x100）は推測
//   - xa の表示の形は、独自。FXDB にある表示の形は確認していない
//   - 読み込みの表示の形は、FXDB.EXE の中の文字列に合わせた。[ ] の中がセグメント名なのは推測
//   - y が PC（と sp）を先頭に合わせるのは、「y list1.ex」「g」で実行する、市販の本の説明から。決め方は rg と同じにした。
//     r と y@ は、合わせない（FXDB の動きは未確認）
//   - p の並びは、名前順にした（FXDB の並びは未確認）
//   - main から始めるときの sp は、FXDB.TXT では 0xe00 と、スタック 32256（0x7E00）バイトの2つの書き方がある。
//     後ろを採った（システム領域が 0x7E00 から始まるため）。main が終わると中断する動きは、まだない。lp を変えないので、
//     リセットの直後なら、ROM の待ちのループに戻る。それ以外では、どこに戻るか決まらない
//   - rg で割り込みベクタを初期化する動きは、まだない
//   - プログラムが表示した文字の文字コードは、変換しない（Shift-JIS の漢字は、UTF-8 の端末では化ける）
//   - 式、レジスタ名、ソースの行でのアドレス指定、rg の終了アドレス、g のブレークポイントは、まだない
//   - q のとき、プログラムが止まっていたら、再開してから終わる（次につないだときに、止められるように）。独自の動き
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_COMMAND_H__
#define	__C62DEV_DB_COMMAND_H__

#include "symbol.h"
#include "target.h"
#include <stdio.h>
#include <string>

namespace c62dev {
namespace db {

class Command {
public:
	Command(Target *target, FILE *out);
	virtual ~Command();

	// 1行を実行する。終了のコマンドなら false
	bool execute(const std::string &line);

	// 直前の execute() で、失敗したコマンドがあったか
	bool failed() const;

	// CTRL+C が押された（シグナルの中から呼んでよい）
	static void interrupt();
	static bool takeInterrupt();

private:
	bool ExecuteOne(const std::string &text);
	void Dump(u32 unit, const std::vector<std::string> *args);
	bool ParseAddress(const std::string &text, u32 *address);
	bool FindEntry(u32 *address, const u32 **sp) const;
	void ReadProgram(bool isProgram, bool isSymbol, const std::vector<std::string> *args);
	void ReadBinary(const std::vector<std::string> *args);
	void Go(bool isRun, const std::vector<std::string> *args);
	void PrintSymbols(const std::vector<std::string> *args);
	void PrintRegs();
	void PrintText();
	void Error(const std::string &message);

	Target		*mTarget;
	FILE		*mOut;
	SymbolTable	mSymbols;
	u32			mDumpAddress;	// 範囲を省略した d の、次のアドレス
	bool		mFailed;
	bool		mLineOpen;		// プログラムの表示が、行の途中で終わっている
};

// 数値を読む。16進。% は2進、\ は8進、@ は10進。読めなければ false
bool parseNumber(const std::string &text, u32 *value);

}	// db
}	// c62dev

#endif	// __C62DEV_DB_COMMAND_H__
