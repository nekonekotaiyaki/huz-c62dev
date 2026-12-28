//--------------------------------------------------------------------------------------------------
// File		: gen.h
// Desc		: huzc のコード生成。構文木から、中間の命令を作る
//
// 出典: 関数の呼び方は、実物の fxcc 1.05 の出力。V810 の命令は、V810 ファミリ ユーザーズ・マニュアル アーキテクチャ編
//
// 【関数の呼び方】（SDK のライブラリや、fxcc で作った .o とつなげる）
//   - 引数は、先頭から4つが ra0-ra3。5つ目からと、... に当たる引数は、0(sp) から4バイトずつ
//   - 構造体の引数は、中身を 0(sp) からのところに置く（大きさは4の倍数に切り上げる）。そのあとの引数も、全部スタック
//   - 戻り値は rg0。構造体は、静的な領域に置いて、その番地を rg0 で返す
//   - char と short の引数は、呼ばれた側で切り詰める。戻り値は、呼んだ側で切り詰める
//   - rs0-rs9 は、使ったら元に戻す。ra0-ra3、rg0-rg9、ut は、壊してよい
//   - 引数は、右から順に計算する（fxcc と同じ。C では決まっていない）
// 【fxcc と違うところ】
//   - ... のある関数を呼ぶときも、スタックを必要なだけ取る。構造体の引数は、呼ばれた側が読む場所に置く（fxcc は、どちらも場所を間違える）
//   - signed と unsigned の割り算と掛け算は、C の決まりで選ぶ
//   - 実数の符号の反転は、0 からの引き算ではなく、符号のビットを反転する（0 が -0 になる）
//   - 0x80000000 以上の unsigned を float にすると、正の数になる（fxcc は、負の数になる）
//   - switch の比較は、case が5つ以上なら、半分ずつに分ける
// 【CAUTION】
//   - regsave したレジスタは、return、break、continue、goto で、ブロックの外に出るときにも、元に戻す
//   - #asm は、rg0-rg9、ra0-ra3、ut を壊すものとして扱う。rs0-rs9 を使うなら、#asm の中で元に戻すこと
//   - #asm の中で ra0-ra3 を引数として読めるのは、その前に関数を呼んでいないときだけ
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_GEN_H__
#define	__C62DEV_C_GEN_H__

#include <map>
#include "ir.h"
#include "message.h"

namespace c62dev {
namespace c {

class Generator {
public:
	Generator(UNIT *unit);
	virtual ~Generator();

	// 1つの関数を、中間の命令にする
	void run(const FUNCTION *function, CODE *code);

	// 新しいラベルの番号。ファイルの中で、重ならない
	int newLabel() {
		return (mNextLabel++);
	}
	// 名前のない変数（関数の中の static、文字列、構造体の戻り値の置き場所など）のラベル
	int symbolLabel(const SYMBOL *symbol);

	// 作った、名前のない変数。constants は、書き換えないもの
	const std::vector<SYMBOL *> *constants() const {
		return (&mConstants);
	}
	const std::vector<SYMBOL *> *buffers() const {
		return (&mBuffers);
	}

private:
	// 変数の場所
	struct HOME {
		bool	inReg;
		int		reg;
		PLACE	place;
	};
	// regsave の、退避した場所
	struct SAVE {
		u32		mask;
		int		slot;
		int		outer;		// 外側の SAVE の番号。なければ -1
	};
	// break と continue の行き先
	struct TARGET {
		int		label;
		int		save;
	};
	// 計算し終わった引数
	struct ARGUMENT {
		bool	isRecord;
		bool	inReg;
		int		reg;		// ra の番号か、スタックの場所
		OPERAND	value;
		PLACE	place;
		const CTYPE	*type;
	};

	// 命令を足す（gen.cpp）
	INST *Add(CIrOp op);
	int NewReg() {
		return (mCode->nextReg++);
	}
	OPERAND RegOperand(int reg) const;
	OPERAND Constant(s32 value) const;
	int ToReg(OPERAND x);
	int ToTemp(OPERAND x);
	void Move(int dst, OPERAND x);
	void Label(int label);
	void Jump(int label);
	void BranchIf(CCond cond, bool isFloat, OPERAND a, OPERAND b, int label);
	int Load(const CTYPE *type, const PLACE *place);
	void Store(const CTYPE *type, const PLACE *place, OPERAND x);
	PLACE Reach(const PLACE *place);
	int AddressOf(const PLACE *place);
	PLACE RegPlace(int reg, s32 offset) const;
	PLACE SymbolPlace(SYMBOL *symbol, s32 offset);
	PLACE ConstantPlace(u32 address);
	PLACE FramePlace(u32 size, u32 align);
	int CalcImmediate(CCalc calc, int reg, s32 value);

	// 関数と変数（gen.cpp）
	void SetParams();
	void ReserveRegs(const STMT *s);
	void ReserveNamed(const NODE *x);
	bool IsPromoted(const SYMBOL *s) const;
	SYMBOL *NewHidden(const CTYPE *type, std::vector<SYMBOL *> *list);
	void CopyBlock(PLACE to, PLACE from, u32 size, u32 align);
	void ClearBlock(PLACE to, u32 size, u32 align);
	void InitVariable(const SYMBOL *s);
	void Restore(int from, int to);

	// 文（gen.cpp）
	void Statement(const STMT *s);
	void Block(const STMT *s);
	void Loop(const STMT *s);
	void Switch(const STMT *s);
	void SwitchTree(int reg, const std::vector<const STMT *> *cases, size_t first, size_t last, int other);
	void Return(const STMT *s);
	void FindLabels(const STMT *s, int save, std::map<const STMT *, int> *blocks);

	// 式（gen_expr.cpp）
	OPERAND Value(const NODE *x);
	void Effect(const NODE *x);
	void Branch(const NODE *x, int label, bool when);
	PLACE PlaceOf(const NODE *x);
	PLACE RecordOf(const NODE *x);
	OPERAND Calculate(CNodeOp op, const CTYPE *type, OPERAND a, OPERAND b);
	OPERAND Multiply(OPERAND a, OPERAND b);
	OPERAND Convert(OPERAND x, const CTYPE *from, const CTYPE *to);
	OPERAND Conditional(const NODE *x, bool want);
	OPERAND Truth(const NODE *x);
	OPERAND Assign(const NODE *x, bool want);
	OPERAND Call(const NODE *x);
	OPERAND Builtin(const NODE *x);
	OPERAND ReadLeft(const NODE *x, const PLACE *place);
	OPERAND WriteLeft(const NODE *x, const PLACE *place, OPERAND value, bool want);
	const NODE *SkipNarrow(const NODE *x) const;
	const SYMBOL *RegisterOf(const NODE *x) const;

	UNIT						*mUnit;
	CODE						*mCode;
	const FUNCTION				*mFunction;
	int							mNextLabel;
	std::map<const SYMBOL *, int>	mSymbolLabels;
	std::vector<SYMBOL *>		mConstants;
	std::vector<SYMBOL *>		mBuffers;

	// 1つの関数の状態
	std::map<const SYMBOL *, HOME>	mHomes;
	std::map<std::string, int>		mLabels;		// goto のラベル
	std::map<std::string, int>		mLabelSaves;	// ラベルのあるブロックの、SAVE の番号
	std::map<const STMT *, int>		mCaseLabels;
	std::map<const STMT *, int>		mBlockSaves;
	std::vector<SAVE>			mSaves;
	std::vector<TARGET>			mBreaks;
	std::vector<TARGET>			mContinues;
	int							mSave;			// 今のブロックの SAVE の番号
	int							mReturnLabel;
	u32							mLine;
	SYMBOL						*mResult;		// 構造体の戻り値の置き場所
	std::map<int, bool>			mVariableRegs;	// 変数に使っている仮のレジスタ
};

// 式の中に、関数の呼び出しがあるか
bool hasCall(const NODE *x);

}	// c
}	// c62dev

#endif	// __C62DEV_C_GEN_H__
