//--------------------------------------------------------------------------------------------------
// File		: expr.h
// Desc		: huzc の式。型を調べて、構文木を作る。定数は、ここで計算する
//
// 出典: ISO/IEC 9899:1990（C90）の 6.2 と 6.3。FXCC.TXT の 6.3。C90 にないところは、実物の fxcc の動作
//
// 【型】
//   - char と short は、計算の前に int になる（unsigned char と unsigned short も int）。片方が unsigned int なら、unsigned int
//   - float は、引数で渡すときも float のまま（fxcc と同じ。double がないため）
//   - void * の足し算は、1バイト単位（警告を出す）
// 【fxcc と違うところ】
//   - 1[a] のように、整数を左に書いてもよい。関数の番地は &f でも f でも *f でも同じ
//   - 初期値などの定数の式で、? : と && と || と ! と、番地どうしの引き算を使える
//   - unsigned で、32ビットより短いビットフィールドは、C90 のとおり、計算の前に int になる（fxcc は unsigned のまま）
//   - 定数の 0 での割り算はエラーにする（fxcc は止まる）
//   - 構造体どうしの比較と、構造体を条件にするのは、エラーにする（fxcc は、先頭の4バイトだけを見る）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_EXPR_H__
#define	__C62DEV_C_EXPR_H__

#include "ast.h"
#include "message.h"

namespace c62dev {
namespace c {

// 番地か数の定数
struct CONSTANT {
	const SYMBOL	*symbol;	// nullptr なら、数
	u32				value;		// 数か、symbol からのバイト数
	bool			isFloat;
	float			number;
};

enum CConvert {
	CCONV_ASSIGN = 0,	// 代入、初期化、return
	CCONV_ARGUMENT		// 引数
};

class ExprBuilder {
public:
	ExprBuilder(UNIT *unit, MessageList *messages);
	virtual ~ExprBuilder();

	// 今の行。作る NODE に入れる
	void setLine(u32 line) {
		mLine = line;
	}

	NODE *failed();
	NODE *integer(const CTYPE *type, u32 value);
	NODE *number(float value);
	NODE *symbol(SYMBOL *symbol);
	NODE *member(NODE *base, const std::string *name, bool arrow);
	NODE *index(NODE *left, NODE *right);
	NODE *address(NODE *x);
	NODE *deref(NODE *x);
	NODE *cast(const CTYPE *type, NODE *x);
	NODE *unary(CNodeOp op, NODE *x);
	NODE *binary(CNodeOp op, NODE *left, NODE *right);
	NODE *logical(CNodeOp op, NODE *left, NODE *right);
	NODE *conditional(NODE *cond, NODE *left, NODE *right);
	NODE *comma(NODE *left, NODE *right);
	// op が CNODE_ERROR なら、ふつうの代入
	NODE *assign(CNodeOp op, NODE *left, NODE *right);
	// ++ と --。op は CNODE_ADD か CNODE_SUB
	NODE *increment(CNodeOp op, NODE *x, bool postfix);
	NODE *call(NODE *function, std::vector<NODE *> *args);

	// 値にする。配列と関数は、番地になる
	NODE *value(NODE *x);
	// 条件（if、while など）にする
	NODE *condition(NODE *x);
	// 代入できる形に変換する。できなければ、エラーか警告を出す
	NODE *convert(const CTYPE *type, NODE *x, CConvert kind);

	// 定数か。番地の定数でもよい
	bool evaluate(const NODE *x, CONSTANT *out) const;

private:
	NODE *Add(CNodeOp op, const CTYPE *type, NODE *left = nullptr, NODE *right = nullptr, NODE *third = nullptr);
	NODE *Error(CErrorNumber number, const std::string *name = nullptr);
	const CTYPE *Basic(CTypeKind kind) const {
		return (mUnit->types.basic(kind));
	}
	NODE *Cast(const CTYPE *type, NODE *x);
	NODE *Promote(NODE *x);
	const CTYPE *CommonType(NODE *left, NODE *right);
	bool CheckOperand(const NODE *x);
	bool CheckLvalue(const NODE *x, bool initialize);
	NODE *Arithmetic(CNodeOp op, NODE *left, NODE *right);
	NODE *PointerMath(CNodeOp op, NODE *left, NODE *right);
	NODE *Scale(NODE *x, const CTYPE *pointer);
	NODE *Compare(CNodeOp op, NODE *left, NODE *right);
	void CheckRange(CNodeOp op, const NODE *x, const NODE *constant);
	void CheckPointers(const CTYPE *a, const CTYPE *b);
	NODE *CallBuiltin(SYMBOL *symbol, std::vector<NODE *> *args);

	UNIT		*mUnit;
	MessageList	*mMessages;
	u32			mLine;
};

// 値が 0 の、整数の定数か
bool isNull(const NODE *x);

}	// c
}	// c62dev

#endif	// __C62DEV_C_EXPR_H__
