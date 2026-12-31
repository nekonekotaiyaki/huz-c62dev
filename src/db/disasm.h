//--------------------------------------------------------------------------------------------------
// File		: disasm.h
// Desc		: V810 の命令を読む。逆アセンブルの文字列と、次に実行する番地
//
// 出典: 命令の形は、V810 ファミリ ユーザーズマニュアル。命令の名前と表示の形は、FXDB.EXE の中の文字列
//       レジスタの名前は別名（FXDB.TXT の regstyle の初期値）、即値は16進、ディスプレースメントは10進（hexout の初期値）
// 【CAUTION】
//   - 負の即値は、FXDB の表示を確認していない。huzas にそのまま渡せる形（#-$8）にした
//   - 命令でないものは「.dh $1234」と表示する（FXDB は ??? と思われる）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_DISASM_H__
#define	__C62DEV_DB_DISASM_H__

#include "symbol.h"
#include "target.h"
#include <string>

#define	INST_SIZE_MIN		(2)
#define	INST_SIZE_MAX		(4)

namespace c62dev {
namespace db {

// 命令1つ
struct INST {
	u32		address;
	u16		code[2];		// 2つ目は、4バイトの命令だけ
	u32		size;			// 2 か 4
};

// 命令を取り出す。data には、INST_SIZE_MAX バイト入っていること
INST fetchInst(u32 address, const u8 *data);

// 逆アセンブルする。飛び先は、symbols にあれば、名前で表示する
std::string disassemble(const INST *inst, const SymbolTable *symbols);

// サブルーチンを呼ぶ命令（jal）か
bool isCall(const INST *inst);

// 次に実行する番地。regs は、この命令を実行する前のレジスタ
u32 nextAddress(const INST *inst, const TARGETREGS *regs);

}	// db
}	// c62dev

#endif	// __C62DEV_DB_DISASM_H__
