//--------------------------------------------------------------------------------------------------
// File		: command.h
// Desc		: huzdb のコマンド。書式は FXDB.TXT（第3章、第4章）に合わせる
//
// 【対応するもの】
//   d[size] [<range>]        メモリの表示。size は b、h、w
//   r@ <filename> [address]  バイナリを読み込む（address を省略すると 0。FXDB.TXT のとおり）
//   rg <address>             実行する。CTRL+C で止める
//   g [address]              続きから（または address から）実行する。CTRL+C で止める
//   xa                       全レジスタの表示
//   rst                      リセット
//   q                        終了
//   コマンドは ; で区切って、1行に複数書ける
//   range は「start l長さ」か「start end」（end を含む）。数値は16進。% は2進、\ は8進、@ は10進
// 【CAUTION】
//   - d の表示の形は、実機の FXDB の画面（バイト表示）に合わせた。h、w の並べ方、範囲を省略したときの長さ（0x100）は推測
//   - xa の表示の形は、独自。FXDB にある表示の形は確認していない
//   - 式、シンボル、レジスタ名でのアドレス指定、rg の終了アドレス、g のブレークポイントは、まだない
//   - q のとき、プログラムが止まっていたら、再開してから終わる（次につないだときに、止められるように）。独自の動き
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_COMMAND_H__
#define	__C62DEV_DB_COMMAND_H__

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
	void ReadBinary(const std::vector<std::string> *args);
	void Go(bool isRun, const std::vector<std::string> *args);
	void PrintRegs();
	void Error(const std::string &message);

	Target		*mTarget;
	FILE		*mOut;
	u32			mDumpAddress;	// 範囲を省略した d の、次のアドレス
	bool		mFailed;
};

// 数値を読む。16進。% は2進、\ は8進、@ は10進。読めなければ false
bool parseNumber(const std::string &text, u32 *value);

}	// db
}	// c62dev

#endif	// __C62DEV_DB_COMMAND_H__
