//--------------------------------------------------------------------------------------------------
// File		: lexer.cpp
// Desc		: プリプロセッサの字句解析
//--------------------------------------------------------------------------------------------------
#include "lexer.h"
#include <string.h>

#define	CP_CTRL_Z			'\x1A'

namespace c62dev {
namespace cp {

//--------------------------------------------------------------------------------------------------
// IsNameTop
// Desc		: 名前の1文字目に使えるか
// Param	: 文字
// Return	: 使えるなら true
//--------------------------------------------------------------------------------------------------
static bool IsNameTop(char c)
{
	return (((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || (c == '_'));
}
//--------------------------------------------------------------------------------------------------
// IsDigit
// Desc		: 10進の数字か
// Param	: 文字
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsDigit(char c)
{
	return ((c >= '0') && (c <= '9'));
}
//--------------------------------------------------------------------------------------------------
// Lexer
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
Lexer::Lexer()
{
	mNextJoin = 0;
	mPos = 0;
	mLine = 1;
	mBrokenComment = false;
}
//--------------------------------------------------------------------------------------------------
// ~Lexer
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
Lexer::~Lexer()
{
}
//--------------------------------------------------------------------------------------------------
// open
// Desc		: 読むものを決める
// Param	: ソース
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Lexer::open(const std::string *text)
{
	mText.clear();
	mJoins.clear();
	mNextJoin = 0;
	mPos = 0;
	mLine = 1;
	mBrokenComment = false;
	mText.reserve(text->size());
	for (size_t i = (text->compare(0, 3, "\xEF\xBB\xBF") == 0) ? 3 : 0; (i < text->size()) && ((*text)[i] != CP_CTRL_Z); i++) {
		char c = (*text)[i];
		if (c == '\r') {
			continue;
		}
		if ((c == '\n') && !mText.empty() && (mText.back() == '\\')) {
			mText.pop_back();
			mJoins.push_back(mText.size());
			continue;
		}
		mText.push_back(c);
	}
}
//--------------------------------------------------------------------------------------------------
// Advance
// Desc		: 読む位置を進めて、行を数える
// Param	: 文字数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Lexer::Advance(size_t count)
{
	for (size_t i = 0; i < count; i++) {
		if ((mPos < mText.size()) && (mText[mPos] == '\n')) {
			mLine++;
		}
		mPos++;
		while ((mNextJoin < mJoins.size()) && (mJoins[mNextJoin] <= mPos)) {
			mNextJoin++;
			mLine++;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// SkipSpace
// Desc		: 空白とコメントを読む。改行は読まない
// Param	: 読んだ空白を足す先（コメントは空白1つ）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Lexer::SkipSpace(std::string *space)
{
	while (mPos < mText.size()) {
		char c = Peek(0);
		if ((c == ' ') || (c == '\t') || (c == '\f') || (c == '\v')) {
			space->push_back(c);
			Advance(1);
		}
		else if ((c == '/') && (Peek(1) == '/')) {
			size_t end = mText.find('\n', mPos);
			Advance(((end == std::string::npos) ? mText.size() : end) - mPos);
		}
		else if ((c == '/') && (Peek(1) == '*')) {
			size_t end = mText.find("*/", mPos + 2);
			mBrokenComment = (end == std::string::npos);
			Advance((mBrokenComment ? mText.size() : (end + 2)) - mPos);
			space->push_back(' ');
		}
		else {
			return;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// ReadToken
// Desc		: トークンを1つ読む
// Param	: 格納先（space は、入れてある）
//			: #asm の中なら true
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Lexer::ReadToken(CPTOKEN *t, bool assembly)
{
	// 長いものを先に置く 
	static const char *const Puncts[] = {
		"<<=", ">>=", "...", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||",
		"*=", "/=", "%=", "+=", "-=", "&=", "^=", "|=", "##"
	};
	char c = Peek(0);
	size_t n = 1;
	t->line = mLine;
	t->hide = nullptr;
	t->kind = CPTOK_PUNCT;
	if (IsNameTop(c)) {
		t->kind = CPTOK_NAME;
		while (IsNameTop(Peek(n)) || IsDigit(Peek(n))) {
			n++;
		}
	}
	else if (IsDigit(c) || ((c == '.') && IsDigit(Peek(1)))) {
		t->kind = CPTOK_NUMBER;
		bool hex = (c == '0') && ((Peek(1) == 'x') || (Peek(1) == 'X'));
		while (true) {
			char e = Peek(n - 1);
			bool sign = !hex && ((e == 'e') || (e == 'E')) && ((Peek(n) == '+') || (Peek(n) == '-'));
			if (!sign && !IsNameTop(Peek(n)) && !IsDigit(Peek(n)) && (Peek(n) != '.')) {
				break;
			}
			n++;
		}
	}
	else if ((c == '"') || (c == '\'')) {
		while (((mPos + n) < mText.size()) && (Peek(n) != '\n') && (Peek(n) != c)) {
			n += ((Peek(n) == '\\') && ((mPos + n + 1) < mText.size()) && (Peek(n + 1) != '\n')) ? 2 : 1;
		}
		if (((mPos + n) < mText.size()) && (Peek(n) == c)) {
			t->kind = (c == '"') ? CPTOK_STRING : CPTOK_CHAR;
			n++;
		}
		else {
			t->kind = CPTOK_BROKEN;
		}
	}
	else if (assembly && (c == ';')) {
		size_t end = mText.find('\n', mPos);
		n = ((end == std::string::npos) ? mText.size() : end) - mPos;
	}
	else if ((c & 0x80) != 0) {
		// 引用符の外の日本語。まとめて1つにする 
		while ((Peek(n) & 0x80) != 0) {
			n++;
		}
	}
	else {
		for (size_t i = 0; i < sizeof(Puncts) / sizeof(Puncts[0]); i++) {
			if (mText.compare(mPos, strlen(Puncts[i]), Puncts[i]) == 0) {
				n = strlen(Puncts[i]);
				break;
			}
		}
	}
	t->text = mText.substr(mPos, n);
	Advance(n);
}
//--------------------------------------------------------------------------------------------------
// readLine
// Desc		: 1行読む
// Param	: 格納先
//			: #asm の中なら true
// Return	: 行があれば true
//--------------------------------------------------------------------------------------------------
bool Lexer::readLine(std::vector<CPTOKEN> *out, bool assembly)
{
	out->clear();
	if (mPos >= mText.size()) {
		return (false);
	}
	while (true) {
		CPTOKEN t;
		SkipSpace(&t.space);
		if (mPos >= mText.size()) {
			return (true);
		}
		if (Peek(0) == '\n') {
			Advance(1);
			return (true);
		}
		ReadToken(&t, assembly);
		out->push_back(t);
	}
}
//--------------------------------------------------------------------------------------------------
// splitTokens
// Desc		: 文字の並びを、トークンに分ける
// Param	: 文字の並び（改行は入れない）
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void splitTokens(const std::string *text, std::vector<CPTOKEN> *out)
{
	Lexer lexer;
	lexer.open(text);
	lexer.readLine(out, false);
}
//--------------------------------------------------------------------------------------------------
// needSpace
// Desc		: 続けて書くと、別のトークンになってしまうか
// Param	: 前のトークン
//			: 後ろのトークン
// Return	: 間に空白が要るなら true
//--------------------------------------------------------------------------------------------------
bool needSpace(const CPTOKEN *a, const CPTOKEN *b)
{
	if (a->text.empty() || b->text.empty()) {
		return (false);
	}
	char last = a->text.back();
	char next = b->text[0];
	if ((a->kind == CPTOK_NAME) || (a->kind == CPTOK_NUMBER)) {
		bool number = (a->kind == CPTOK_NUMBER);
		return ((b->kind == CPTOK_NAME) || (b->kind == CPTOK_NUMBER) || (number && (next == '.'))
			|| (number && ((last == 'e') || (last == 'E')) && ((next == '+') || (next == '-'))));
	}
	if ((a->kind != CPTOK_PUNCT) || ((b->kind != CPTOK_PUNCT) && (b->kind != CPTOK_NUMBER))) {
		return (false);
	}
	if (b->kind == CPTOK_NUMBER) {
		return ((last == '.') && (a->text.size() == 1));
	}
	switch (last) {
	case '+':
	case '&':
	case '|':
	case '#':
	case '.':
		return ((next == last) || ((last != '#') && (last != '.') && (next == '=')));
	case '-':
		return ((next == '-') || (next == '=') || (next == '>'));
	case '<':
	case '>':
		return ((next == last) || (next == '='));
	case '/':
		return ((next == '/') || (next == '*') || (next == '='));
	case '*':
	case '%':
	case '^':
	case '=':
	case '!':
		return (next == '=');
	default:
		return (false);
	}
}

}	// cp
}	// c62dev
