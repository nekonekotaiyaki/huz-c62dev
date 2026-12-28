//--------------------------------------------------------------------------------------------------
// File		: emit.h
// Desc		: huzc の出力。1つのファイルを、huzas のソースにする
//
// 出典: 出力の形は、実物の fxcc 1.05 の出力。命令の書き方は、FXAS.TXT
//
// 【並び】 defseg / file / 外の zero と near の変数の宣言 / 変数 / 関数と #asm（書いた順） / 文字列など
// 【セグメント】 初期値のある変数は dseg、ないものは bseg。near なら gdseg と gbseg、zero なら zseg。関数と文字列は cseg
//   名前は、#pragma seg で変わる
// 【CAUTION】
//   - at（r1）は、16ビットに入らないスタックの場所を作るときに使う
//   - アセンブラの演算子（gt、lo など）やレジスタ（sp、r1 など）と同じ名前は、外から見えるならエラーにする。static なら、@L番号 にする
//   - 9ビットに入らない条件分岐は、逆の条件と jr にする。#asm の中の大きさは分からないので、多めに見る
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_EMIT_H__
#define	__C62DEV_C_EMIT_H__

#include "expr.h"
#include "gen.h"

namespace c62dev {
namespace c {

struct TEXTLINE {
	std::string	text;		// 命令。label と分岐なら空
	u32			size;		// バイト数
	int			label;		// ラベルの行か、分岐の行き先。なければ -1
	bool		isBranch;
	int			cond;		// CCond。いつも飛ぶなら -1
	bool		isLong;		// 遠いので、jr を使う
};

class Emitter {
public:
	Emitter(UNIT *unit, MessageList *messages);
	virtual ~Emitter();

	// ソースを作る。mergeStrings なら、同じ文字列を1つにまとめる。エラーがなければ true
	bool run(std::string *out, bool mergeStrings = false);

private:
	// 変数とセグメント
	void Segment(const std::string *name);
	const std::string *DataSegment(const SYMBOL *s) const;
	std::string NameOf(const SYMBOL *s);
	std::string PlaceName(const SYMBOL *s, s32 offset);
	void Variable(const SYMBOL *s, const std::string *segment, u32 align);
	void Data(const SYMBOL *s);
	void Bytes(const std::string *bytes);
	void Variables();
	void Header();
	void MergeStrings();

	// 関数
	void Function(const FUNCTION *f);
	void Cleanup(CODE *code) const;
	void Layout(CODE *code);
	void Inst(const INST *i);
	void Op(u32 size, const std::string &text);
	void Constant(int reg, s32 value);
	void AddTo(int dst, int reg, s32 value);
	std::string MemoryText(const PLACE *place);
	std::string OperandText(const OPERAND *x) const;
	void AddressInst(const INST *i);
	void CalcInst(const INST *i);
	void Compare(const INST *i);
	void CallInst(const INST *i);
	void Prologue(const CODE *code);
	void Epilogue(const CODE *code);
	void Flush();

	UNIT				*mUnit;
	MessageList			*mMessages;
	Generator			mGenerator;
	ExprBuilder			mExpr;
	std::string			*mOut;
	std::map<const SYMBOL *, const SYMBOL *>	mSameStrings;	// 同じ中身の、先に出てきた文字列
	std::string			mSegment;		// 今のセグメント。分からなければ空
	std::vector<TEXTLINE>	mLines;
	const CODE			*mCode;
	s32					mFrameSize;
	s32					mSaveOffset;	// rs0-rs9 と link を退避する場所
};

}	// c
}	// c62dev

#endif	// __C62DEV_C_EMIT_H__
