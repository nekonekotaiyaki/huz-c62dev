//--------------------------------------------------------------------------------------------------
// File		: lexer.h
// Desc		: プリプロセッサの字句解析。ソース（UTF-8）を、1行ずつ、トークンに分ける
//
// 出典: ISO/IEC 9899:1990（C90）の 5.1.1.2 と 6.1。実物の fxcp の出力
//
// 【決まり】
//   - \ と改行は、つなげて1行にする。コメントは、空白1つになる。// から行末まで（C90 にはない）も、コメント
//   - コメントが何行も続くときは、終わった行までを1行として返す
//   - Ctrl-Z から後ろは読まない。CR と、先頭の BOM は捨てる
//   - 文字列の中の日本語は、UTF-8 のまま通す
// 【CAUTION】
//   - トライグラフ（??= など）は、fxcp と同じく、置き換えない
//   - 0x1e-N は、C90 では全部で1つの数になるが、16進の数の後ろの + と - は、演算子として分ける（fxcp と同じ結果になる）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_CP_LEXER_H__
#define	__C62DEV_CP_LEXER_H__

#include <memory>
#include <set>
#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace cp {

enum CpTokenKind {
	CPTOK_NAME = 0,
	CPTOK_NUMBER,
	CPTOK_STRING,		// "..."
	CPTOK_CHAR,			// '...'
	CPTOK_PUNCT,		// 演算子と区切り。ほかのどれでもない1文字も
	CPTOK_BROKEN,		// 閉じていない引用符から、行末まで
	CPTOK_EMPTY			// ## の相手が空だったところ。置き換えの途中だけで使う
};

typedef std::shared_ptr<const std::set<std::string>>	CPHIDE;

struct CPTOKEN {
	CpTokenKind		kind;
	std::string		text;
	std::string		space;		// 前にある空白（コメントは空白1つ）
	u32				line;
	CPHIDE			hide;		// このトークンを、置き換えてはいけないマクロの名前。なければ nullptr
};

class Lexer {
public:
	Lexer();
	virtual ~Lexer();

	// 読むものを決める。text は、書き写す
	void open(const std::string *text);

	// 1行読む。もうなければ false。assembly なら、; から行末までを、1つのトークンにする（#asm の中）
	bool readLine(std::vector<CPTOKEN> *out, bool assembly);

	// 次に読む行の番号（1から）
	u32 line() const {
		return (mLine);
	}
	// コメントが閉じないまま、終わった
	bool brokenComment() const {
		return (mBrokenComment);
	}

private:
	char Peek(size_t ahead) const {
		return (((mPos + ahead) < mText.size()) ? mText[mPos + ahead] : 0);
	}
	void Advance(size_t count);
	void SkipSpace(std::string *space);
	void ReadToken(CPTOKEN *t, bool assembly);

	std::string			mText;		// \ と改行をつなげたもの
	std::vector<size_t>	mJoins;		// つなげた場所
	size_t				mNextJoin;
	size_t				mPos;
	u32					mLine;
	bool				mBrokenComment;
};

// 文字の並びを、トークンに分ける（## の結果など）
void splitTokens(const std::string *text, std::vector<CPTOKEN> *out);

// 続けて書くと、別のトークンになってしまうか（+ と + など）
bool needSpace(const CPTOKEN *a, const CPTOKEN *b);

}	// cp
}	// c62dev

#endif	// __C62DEV_CP_LEXER_H__
