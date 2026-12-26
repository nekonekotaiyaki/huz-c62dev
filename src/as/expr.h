//--------------------------------------------------------------------------------------------------
// File		: expr.h
// Desc		: 式の字句と構文、計算
//
// 出典: FXAS.TXT（2.5 シンボル、2.9 数値定数、2.10 式、2.11 文字列定数、2.12 エスケープ文字）、実物の fxas の出力
//
// 【文法】（手書きの再帰下降。下ほど先に結び付く。同じ段は、左から）
//   式     := 論理積 { "||" 論理積 }
//   論理積 := 比較 { "&&" 比較 }
//   比較   := 和 { ("==" "!=" "<" "<=" ">" ">=" eq ne lt le gt ge slt sle sgt sge) 和 }
//   和     := 積 { ("|" | "^") 積 }
//   積     := 加減 { "&" 加減 }
//   加減   := 乗除 { ("+" | "-") 乗除 }
//   乗除   := 単項 { ("*" "/" "%" mod ">>" lsr "<<" lsl asr) 単項 }
//   単項   := ("+" "-" "!" "~" high low highw hi loww lo hi1 sbyte rev) 単項 | 要素
//   要素   := 数値 | 文字定数 | シンボル | "." | "*" | "(" 式 ")"
//   演算子の名前は、大文字でも小文字でもよい。シンボルは区別する
//
// 【数値】 10進。16進（0x、$、後ろに h）。8進（0o、\、後ろに q）。2進（%、後ろに b）。区切りの _ が使える。
//          32ビットを超えたら、下の32ビットを使う。小数点か指数があれば、単精度の浮動小数点数（値は、そのビット）
// 【型】   Abs（数）、Rel（セグメント番号とオフセット）、Ext（外部シンボルを含むなど、リンクするまで決まらないもの）
//   決まらない式は、計算の手順（後置の並び）を .o に書いて、リンカーが計算する
// 【CAUTION】（資料にないか、資料と違うので、実物の fxas の出力に合わせたもの）
//   - FXAS.TXT の優先順位の表では、比較が & | ^ より先。実物は、& | ^ が先だった（6&2==2 は 1。すべての組み合わせで確認）
//   - シフトの数は、下の5ビットだけを使う（1<<32 は 1）
//   - 比較と論理の結果は、真が 1、偽が 0。< <= > >= と lt le gt ge は、符号なしで比べる
//   - 割り算と剰余は、符号付き（-7/2 は -3、-7 % 3 は -1）
//   - 数 - ラベル は、資料の表のとおり Rel になる。オフセットは「数 - ラベルのオフセット」
//   - 文字定数は、先の文字が上の桁になる（'ab' は 0x6162）。空なら 0
//   - 説明のない文字の前の \ は、取り除く（\z は z）
// 【fxas と違えたもの】
//   - $、0x、% の後ろに数字がないとき、fxas は 0 などにしてしまう。ここではエラーにする
//   - 0b101 の形は、資料にない。fxas は受け付けるが、エラーにする
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_EXPR_H__
#define	__C62DEV_AS_EXPR_H__

#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace as {

// 値の型
enum AsType {
	ASTYPE_ABS = 0,		// 数
	ASTYPE_REL,			// セグメントの中の位置
	ASTYPE_EXT			// リンクするまで決まらない
};

// 演算子。値は、.o の計算の手順に書く番号（実物の fxas の出力から読み取った）
enum AsOperator {
	ASOP_PLUS		= 0x01,
	ASOP_NEG		= 0x02,
	ASOP_NOT		= 0x03,		// ~
	ASOP_HIGH		= 0x04,
	ASOP_LOW		= 0x05,
	ASOP_SBYTE		= 0x06,
	ASOP_REV		= 0x07,
	ASOP_MUL		= 0x08,
	ASOP_DIV		= 0x09,
	ASOP_MOD		= 0x0A,
	ASOP_SHR		= 0x0B,		// >> lsr
	ASOP_SHL		= 0x0C,		// << lsl
	ASOP_ASR		= 0x0D,
	ASOP_ADD		= 0x0E,
	ASOP_SUB		= 0x0F,
	ASOP_EQ			= 0x10,
	ASOP_NE			= 0x11,
	ASOP_LT			= 0x12,
	ASOP_LE			= 0x13,
	ASOP_GT			= 0x14,
	ASOP_GE			= 0x15,
	ASOP_SLT		= 0x16,
	ASOP_SLE		= 0x17,
	ASOP_SGT		= 0x18,
	ASOP_SGE		= 0x19,
	ASOP_AND		= 0x1A,
	ASOP_XOR		= 0x1B,
	ASOP_OR			= 0x1C,
	ASOP_LAND		= 0x1D,		// &&
	ASOP_LNOT		= 0x1F,		// !
	ASOP_HI			= 0x20,
	ASOP_LO			= 0x21,
	ASOP_HI1		= 0x23,
	ASOP_LOR		= 0x100		// ||。.o に書く番号はない（fxas は、決まらない式に使うとエラーにする）
};

// 計算の手順の1つ。値を積むか、演算子
struct ASTERM {
	bool		isOp;
	bool		isUnary;	// 単項演算子（isOp のとき）
	AsOperator	op;
	AsType		type;		// 積む値。ASTYPE_EXT なら value は外部シンボルの番号（呼び出し側が決めたもの）
	u8			seg;
	u32			value;
};

// 式の結果
struct ASVALUE {
	AsType				type;
	u32					value;		// Abs は数、Rel はオフセット
	u8					seg;		// Rel のセグメント番号
	bool				isFloat;	// 浮動小数点数
	bool				isString;	// 文字列だけの式
	std::string			text;		// そのときの文字列（Shift-JIS）
	std::vector<ASTERM>	terms;		// 計算の手順
};

// シンボルの値を調べる関数。term を埋める（isOp は false）。失敗なら false で err に理由
typedef bool (*ASLookupFunc)(const std::string *name, ASTERM *term, std::string *err, void *user);

// 1行を読む位置
struct ASCURSOR {
	const std::string	*text;
	size_t				pos;
	bool				noEscape;	// -e。文字列の \ を、普通の文字にする
	u8					seg;		// 現在位置（. と *）
	u32					offset;
	ASLookupFunc		lookup;
	void				*user;
};

// 空白を読み飛ばす
void skipSpace(ASCURSOR *cur);

// 行の終わりか（; から後ろはコメント）。先に空白を読み飛ばす
bool atEnd(ASCURSOR *cur);

// 次の文字が c なら読んで true。先に空白を読み飛ばす
bool acceptChar(ASCURSOR *cur, char c);

// 名前を読む（英字、_、?、@ で始まる）。なければ false で、位置は変わらない
bool readName(ASCURSOR *cur, std::string *name);

// 引用符で囲んだ文字列を読む（Shift-JIS にする）。raw が true なら、\ をそのまま残す
bool readString(ASCURSOR *cur, bool raw, std::string *out, std::string *err);

// 式を読んで計算する。成功なら true
bool readExpr(ASCURSOR *cur, ASVALUE *value, std::string *err);

// 計算の手順（の一部）を計算する。ちょうど1つの値になれば true（結果に、手順は入らない）
bool calcTerms(const ASTERM *terms, size_t count, ASVALUE *value);

// 計算の手順の中で、数になる部分を、1つの数にまとめる（e1*(2+3) を e1*5 に）
void foldTerms(ASVALUE *value);

// 値を、数にする
void setNumber(ASVALUE *value, u32 number);

// 符号を反転する（2の補数）
bool negate(ASVALUE *value, std::string *err);

// 演算子の名前か（ラベルに使えない）
bool isOperatorName(const std::string *name);

// 英小文字にする
std::string toLower(const std::string &text);

}	// as
}	// c62dev

#endif	// __C62DEV_AS_EXPR_H__
