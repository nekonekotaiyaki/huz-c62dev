//--------------------------------------------------------------------------------------------------
// File		: message.h
// Desc		: huzc のエラーと警告。番号と、集めておくところ
//
// 出典: FXCC.TXT の8章。77 と 78 は、説明書になく、実物の fxcc が出すもの
//
// 番号の意味は、fxcc と同じ。文は、自分で書いた。100 からの番号は、huzc だけのもの
// 警告の 10 と 11 は、-W2 から出す（fxcc と同じ）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_MESSAGE_H__
#define	__C62DEV_C_MESSAGE_H__

#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace c {

enum CErrorNumber {
	CERR_CHARACTER = 0,			// 使えない文字
	CERR_PREPROCESSOR = 1,		// 残っている # の行
	CERR_STRING = 3,			// 文字列が閉じていない
	CERR_UNDEFINED = 4,			// 関数の中で、宣言していない名前
	CERR_NUMBER = 5,			// 数の書き方
	CERR_STORAGE = 7,			// 記憶クラス
	CERR_DUPLICATED = 10,		// 2回定義した
	CERR_INCOMPLETE = 11,		// 中身のない構造体
	CERR_MANY_INIT = 13,		// 初期値が多い
	CERR_DECLARATION = 14,		// 宣言
	CERR_REDECLARED = 15,		// 前の宣言と合わない
	CERR_BREAK = 17,
	CERR_CONTINUE = 18,
	CERR_FIELD_WIDTH = 19,		// ビットフィールドの幅
	CERR_FIELD_TYPE = 20,		// ビットフィールドの型
	CERR_LABEL = 23,			// goto の先がない
	CERR_CASE = 25,
	CERR_DEFAULT = 26,
	CERR_MULTI_DEFAULT = 28,
	CERR_CONST_REQUIRED = 29,	// 配列の大きさなどが、定数でない
	CERR_OPERAND = 30,			// 演算できない型
	CERR_VOID_FUNCTION = 31,	// void の関数から、値を返した
	CERR_VOID_VALUE = 32,		// 条件に、値がない
	CERR_REGISTER = 34,			// レジスタに入らない変数
	CERR_DUPLICATE_CASE = 35,
	CERR_INITIALIZE = 36,		// 初期化できない
	CERR_STRUCT = 38,			// 構造体にはできない演算
	CERR_POINTER_CONV = 39,		// ポインタと実数の変換
	CERR_STRUCT_REF = 40,		// . と -> の左
	CERR_MEMBER = 41,			// メンバーがない
	CERR_FEW_ARGS = 42,
	CERR_MANY_ARGS = 43,
	CERR_TAG = 44,				// タグを2回定義した
	CERR_PARAM_STORAGE = 45,	// 引数の記憶クラス
	CERR_VOID_PARAM = 46,
	CERR_VOID_VARIABLE = 47,
	CERR_CONST = 49,			// const に代入した
	CERR_INDIRECT = 50,			// * の相手
	CERR_ADDRESS = 51,			// & の相手
	CERR_REGISTER_ADDRESS = 52,	// レジスタに & を使った
	CERR_CALL = 53,				// 関数でないものを呼んだ
	CERR_LVALUE = 54,			// 代入できない
	CERR_FLOAT = 55,			// 実数にはできない演算
	CERR_POINTER = 56,			// ポインタにはできない演算
	CERR_VOID_EXPR = 57,		// 式の中に、値がない
	CERR_STRUCT_TYPE = 58,		// 違う構造体の代入
	CERR_PARAM_DEFINE = 59,		// 引数の一覧にない名前
	CERR_PARAM_COUNT = 61,		// 前の宣言と、引数の数が違う
	CERR_CONST_EXPR = 62,		// case が定数でない
	CERR_TAG_KIND = 63,			// struct のタグを、union に使ったなど
	CERR_INIT_OVERFLOW = 64,	// 1つの変数に、初期値が2つ以上
	CERR_PARAM_NAME = 65,		// 引数の名前がない
	CERR_TYPE = 66,				// 型の組み合わせ
	CERR_REGSAVE = 68,			// 関数の外の regsave
	CERR_REGISTER_USED = 69,	// 同じレジスタを、2つの変数に使った
	CERR_UNDEFINED_GLOBAL = 70,	// 関数の外で、宣言していない名前
	CERR_ZERO = 71,				// zero の変数の初期化
	CERR_SEGMENT = 72,			// セグメントを2回定義した
	CERR_NO_SEGMENT = 73,		// 定義していないセグメント
	CERR_NEGATIVE_ARRAY = 74,
	CERR_CAST = 75,
	CERR_SIZEOF = 76,
	CERR_PROTOTYPE = 77,		// 前の宣言と、引数の型が違う
	CERR_DUPLICATE_MEMBER = 78,
	CERR_SYNTAX = 99,
	CERR_PRAGMA = 107,			// fxcc では、Fatal の7
	CERR_END_OF_FILE = 103,		// fxcc では、Fatal の3
	CERR_DIVIDE = 110,			// 定数の、0 での割り算（fxcc は止まる）
	CERR_TOO_DEEP = 111,		// 入れ子が深すぎる
	CERR_ENCODING = 112,		// Shift-JIS にない文字
	CERR_REGISTERS = 105,		// 使えるレジスタが足りない。fxcc では、Fatal の5
	CERR_RESERVED = 113			// アセンブラの演算子やレジスタと、同じ名前
};

enum CWarningNumber {
	CWARN_CHARACTER = 0,		// 文字定数が、4文字より長い
	CWARN_RETURN = 1,			// 値を返していない
	CWARN_LABEL = 4,			// 使わないラベル
	CWARN_ARGUMENT = 5,			// 引数の型
	CWARN_TYPE_CONV = 6,		// 整数とポインタの変換
	CWARN_POINTER_CONV = 7,		// 違うものを指すポインタの変換
	CWARN_COMPARE = 8,			// 比較の定数が、範囲の外
	CWARN_STRUCT_ARG = 9,		// 構造体を引数にした
	CWARN_IMPLICIT = 10,		// 宣言していない関数を呼んだ
	CWARN_NO_PROTOTYPE = 11,	// 引数の型が分からない関数を呼んだ
	CWARN_RESERVED = 13,		// 指定できないレジスタ
	CWARN_INTERRUPT = 14,		// void でない interrupt の関数
	CWARN_SIZE = 15,			// 大きさがない
	CWARN_STRING = 16,			// 文字列が、配列に入らない
	CWARN_PRAGMA = 17,			// 知らない #pragma
	CWARN_DOUBLE = 100,			// double を float にした
	CWARN_OVERFLOW = 101		// 定数が、4バイトに入らない
};

struct CMESSAGE {
	bool		warning;
	u32			number;
	std::string	file;
	u32			line;
	std::string	text;
};

class MessageList {
public:
	MessageList();
	virtual ~MessageList();

	// 1 から 3。0 なら、警告を出さない
	void setLevel(u32 level) {
		mLevel = level;
	}
	// 今の場所。これから足すものは、ここのエラーになる
	void setPlace(const std::string *file, u32 line);
	void error(CErrorNumber number, const std::string *name = nullptr);
	void warning(CWarningNumber number, const std::string *name = nullptr);

	u32 errorCount() const {
		return (mErrorCount);
	}
	const std::vector<CMESSAGE> *messages() const {
		return (&mMessages);
	}

private:
	void Add(bool warning, u32 number, const char *text, const std::string *name);

	std::vector<CMESSAGE>	mMessages;
	std::string				mFile;
	u32						mLine;
	u32						mLevel;
	u32						mErrorCount;
};

}	// c
}	// c62dev

#endif	// __C62DEV_C_MESSAGE_H__
