//--------------------------------------------------------------------------------------------------
// File		: cpexpr.cpp
// Desc		: #if と #elif の式を計算する
//--------------------------------------------------------------------------------------------------
#include "cpexpr.h"
#include "lib/sjis/sjisenc.h"

#define	CP_DEPTH_MAX		(256)		// かっこと単項演算子の入れ子の上限

namespace c62dev {
namespace cp {

struct CPVALUE {
	u32		value;
	bool	isUnsigned;
};

// 読んでいる途中の式 
struct CPREADER {
	const std::vector<CPTOKEN>	*tokens;
	size_t			pos;
	u32				depth;
	u32				skip;		// 0 でなければ、選ばれなかった側（計算のエラーを出さない）
	std::string		*err;
};

// 二項演算子。強く結び付くほど、level が大きい
static const struct CPBINARY {
	const char	*text;
	int			level;
} Binaries[] = {
	{ "||",	1 },	{ "&&",	2 },	{ "|",	3 },	{ "^",	4 },	{ "&",	5 },
	{ "==",	6 },	{ "!=",	6 },	{ "<",	7 },	{ ">",	7 },	{ "<=",	7 },	{ ">=",	7 },
	{ "<<",	8 },	{ ">>",	8 },	{ "+",	9 },	{ "-",	9 },	{ "*",	10 },	{ "/",	10 },	{ "%",	10 },
};

static bool ReadConditional(CPREADER *r, CPVALUE *v);

//--------------------------------------------------------------------------------------------------
// SetError
// Desc		: エラーの理由を入れる（先に入ったものを残す）
// Param	: 読んでいる式
//			: 理由
// Return	: false
//--------------------------------------------------------------------------------------------------
static bool SetError(CPREADER *r, const char *msg)
{
	if (r->err->empty()) {
		*r->err = msg;
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// Accept
// Desc		: 次のトークンが、この記号なら読む
// Param	: 読んでいる式
//			: 記号
// Return	: 読んだら true
//--------------------------------------------------------------------------------------------------
static bool Accept(CPREADER *r, const char *text)
{
	if ((r->pos < r->tokens->size()) && ((*r->tokens)[r->pos].kind == CPTOK_PUNCT) && ((*r->tokens)[r->pos].text == text)) {
		r->pos++;
		return (true);
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// DigitValue
// Desc		: 数字の値
// Param	: 文字
// Return	: 値。数字でなければ 99
//--------------------------------------------------------------------------------------------------
static u32 DigitValue(char c)
{
	if ((c >= '0') && (c <= '9')) {
		return ((u32)(c - '0'));
	}
	c = (char)(c | 0x20);
	return (((c >= 'a') && (c <= 'f')) ? (u32)(c - 'a' + 10) : 99);
}
//--------------------------------------------------------------------------------------------------
// ReadNumber
// Desc		: 整数を読む
// Param	: 読んでいる式
//			: 数の文字
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadNumber(CPREADER *r, const std::string *text, CPVALUE *v)
{
	u32 radix = 10;
	size_t i = 0;
	if ((*text)[0] == '0') {
		bool hex = (text->size() > 2) && (((*text)[1] | 0x20) == 'x');
		radix = hex ? 16 : 8;
		i = hex ? 2 : 0;
	}
	u64 n = 0;
	size_t top = i;
	for (; (i < text->size()) && (DigitValue((*text)[i]) < radix); i++) {
		n = n * radix + DigitValue((*text)[i]);
		if (n > 0xFFFFFFFFu) {
			return (SetError(r, "integer constant too large"));
		}
	}
	bool isUnsigned = (n > 0x7FFFFFFF);
	bool ok = (i > top);
	for (; i < text->size(); i++) {
		char c = (char)((*text)[i] | 0x20);
		isUnsigned = isUnsigned || (c == 'u');
		ok = ok && ((c == 'u') || (c == 'l'));
	}
	v->value = (u32)n;
	v->isUnsigned = isUnsigned;
	return (ok ? true : SetError(r, "illegal number in #if"));
}
//--------------------------------------------------------------------------------------------------
// ReadChar
// Desc		: 文字定数を読む
// Param	: 読んでいる式
//			: 引用符も入った文字
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadChar(CPREADER *r, const std::string *text, CPVALUE *v)
{
	std::string body = text->substr(1, text->size() - 2);
	std::string bytes;
	for (size_t i = 0; i < body.size();) {
		if (body[i] != '\\') {
			// \ の手前までを、まとめて Shift-JIS にする 
			size_t end = body.find('\\', i);
			std::string part = body.substr(i, (end == std::string::npos) ? std::string::npos : (end - i));
			if (!sjis::appendFromUtf8(&part, &bytes)) {
				return (SetError(r, "illegal character constant"));
			}
			i += part.size();
			continue;
		}
		i++;
		char c = (i < body.size()) ? body[i] : 0;
		if (DigitValue(c) < 8) {
			u32 n = 0;
			for (int k = 0; (k < 3) && (i < body.size()) && (DigitValue(body[i]) < 8); k++, i++) {
				n = n * 8 + DigitValue(body[i]);
			}
			bytes.push_back((char)n);
			continue;
		}
		i++;
		if (c == 'x') {
			u32 n = 0;
			for (; (i < body.size()) && (DigitValue(body[i]) < 16); i++) {
				n = n * 16 + DigitValue(body[i]);
			}
			bytes.push_back((char)n);
			continue;
		}
		static const char From[] = "abfnrtv";
		static const char To[] = "\a\b\f\n\r\t\v";
		size_t at = std::string(From).find(c);
		bytes.push_back((at != std::string::npos) ? To[at] : c);
	}
	if (bytes.empty()) {
		return (SetError(r, "empty character constant"));
	}
	v->value = 0;
	for (size_t i = 0; i < bytes.size(); i++) {
		v->value = (v->value << 8) | (u8)bytes[i];
	}
	if (bytes.size() == 1) {
		v->value = (u32)(s32)(s8)bytes[0];
	}
	v->isUnsigned = false;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadUnary
// Desc		: 単項と、かっこ、数、文字定数、名前を読む
// Param	: 読んでいる式
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadUnary(CPREADER *r, CPVALUE *v)
{
	static const char *const Ops[] = { "+", "-", "!", "~" };
	if (r->depth >= CP_DEPTH_MAX) {
		return (SetError(r, "expression too long"));
	}
	for (size_t i = 0; i < sizeof(Ops) / sizeof(Ops[0]); i++) {
		if (!Accept(r, Ops[i])) {
			continue;
		}
		r->depth++;
		if (!ReadUnary(r, v)) {
			return (false);
		}
		r->depth--;
		switch (Ops[i][0]) {
		case '-':
			v->value = 0u - v->value;
			break;
		case '~':
			v->value = ~v->value;
			break;
		case '!':
			v->value = (v->value == 0) ? 1 : 0;
			v->isUnsigned = false;
			break;
		default:
			break;
		}
		return (true);
	}
	if (Accept(r, "(")) {
		r->depth++;
		if (!ReadConditional(r, v)) {
			return (false);
		}
		r->depth--;
		return (Accept(r, ")") ? true : SetError(r, "syntax error in #if"));
	}
	if (r->pos >= r->tokens->size()) {
		return (SetError(r, "syntax error in #if"));
	}
	const CPTOKEN *t = &(*r->tokens)[r->pos];
	r->pos++;
	v->value = 0;
	v->isUnsigned = false;
	switch (t->kind) {
	case CPTOK_NAME:
		return (true);
	case CPTOK_NUMBER:
		return (ReadNumber(r, &t->text, v));
	case CPTOK_CHAR:
		return (ReadChar(r, &t->text, v));
	default:
		return (SetError(r, "syntax error in #if"));
	}
}
//--------------------------------------------------------------------------------------------------
// Calculate
// Desc		: 二項演算をする（&& と
// Param	: 
//			: は除く）
//			: 読んでいる式
//			: 演算子
//			: 左（結果も入る）
//			: 右
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Calculate(CPREADER *r, const std::string *op, CPVALUE *a, const CPVALUE *b)
{
	u32 x = a->value;
	u32 y = b->value;
	if ((*op == "<<") || (*op == ">>")) {
		y &= 31;
		a->value = (*op == "<<") ? (x << y) : (a->isUnsigned ? (x >> y) : (u32)((s32)x >> y));
		return (true);
	}
	bool isUnsigned = a->isUnsigned || b->isUnsigned;
	if ((*op == "/") || (*op == "%")) {
		bool divide = (*op == "/");
		a->isUnsigned = isUnsigned;
		if (y == 0) {
			return ((r->skip != 0) ? true : SetError(r, "division by zero in #if"));
		}
		if (isUnsigned) {
			a->value = divide ? (x / y) : (x % y);
		}
		else if (y == 0xFFFFFFFFu) {
			// 0x80000000 / -1 で、止まらないように 
			a->value = divide ? (0u - x) : 0;
		}
		else {
			a->value = (u32)(divide ? ((s32)x / (s32)y) : ((s32)x % (s32)y));
		}
		return (true);
	}
	a->isUnsigned = isUnsigned;
	if (*op == "+") {
		a->value = x + y;
	}
	else if (*op == "-") {
		a->value = x - y;
	}
	else if (*op == "*") {
		a->value = x * y;
	}
	else if (*op == "&") {
		a->value = x & y;
	}
	else if (*op == "^") {
		a->value = x ^ y;
	}
	else if (*op == "|") {
		a->value = x | y;
	}
	else {
		bool less = isUnsigned ? (x < y) : ((s32)x < (s32)y);
		bool same = (x == y);
		bool result = (*op == "==") ? same : ((*op == "!=") ? !same : ((*op == "<") ? less : ((*op == ">=") ? !less
			: ((*op == "<=") ? (less || same) : !(less || same)))));
		a->value = result ? 1 : 0;
		a->isUnsigned = false;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadBinary
// Desc		: 二項演算を読む
// Param	: 読んでいる式
//			: これより弱い演算子は読まない
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadBinary(CPREADER *r, int level, CPVALUE *v)
{
	if (!ReadUnary(r, v)) {
		return (false);
	}
	while (r->pos < r->tokens->size()) {
		const CPTOKEN *t = &(*r->tokens)[r->pos];
		int found = 0;
		for (size_t i = 0; i < sizeof(Binaries) / sizeof(Binaries[0]); i++) {
			found = ((t->kind == CPTOK_PUNCT) && (t->text == Binaries[i].text)) ? Binaries[i].level : found;
		}
		if ((found == 0) || (found < level)) {
			return (true);
		}
		r->pos++;
		bool logical = (found <= 2);
		bool decided = logical && ((v->value != 0) == (found == 1));		// 右を見なくても決まる 
		CPVALUE right;
		r->skip += decided ? 1 : 0;
		bool ok = ReadBinary(r, found + 1, &right);
		r->skip -= decided ? 1 : 0;
		if (!ok) {
			return (false);
		}
		if (logical) {
			v->value = (decided ? (found == 1) : (right.value != 0)) ? 1 : 0;
			v->isUnsigned = false;
		}
		else if (!Calculate(r, &t->text, v, &right)) {
			return (false);
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadConditional
// Desc		: ?: を読む
// Param	: 読んでいる式
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadConditional(CPREADER *r, CPVALUE *v)
{
	if (!ReadBinary(r, 1, v)) {
		return (false);
	}
	if (!Accept(r, "?")) {
		return (true);
	}
	if (r->depth >= CP_DEPTH_MAX) {
		return (SetError(r, "expression too long"));
	}
	bool first = (v->value != 0);
	CPVALUE a;
	CPVALUE b;
	r->depth++;
	r->skip += first ? 0 : 1;
	bool ok = ReadConditional(r, &a);
	r->skip -= first ? 0 : 1;
	if (!ok) {
		return (false);
	}
	if (!Accept(r, ":")) {
		return (SetError(r, "syntax error in #if"));
	}
	r->skip += first ? 1 : 0;
	ok = ReadConditional(r, &b);
	r->skip -= first ? 1 : 0;
	r->depth--;
	v->value = first ? a.value : b.value;
	v->isUnsigned = a.isUnsigned || b.isUnsigned;
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// evaluate
// Desc		: 式を計算する
// Param	: 式
//			: 0 でなければ true になる結果の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool evaluate(const std::vector<CPTOKEN> *tokens, bool *result, std::string *err)
{
	CPREADER r = { tokens, 0, 0, 0, err };
	CPVALUE v = { 0, false };
	err->clear();
	if (!ReadConditional(&r, &v)) {
		return (false);
	}
	*result = (v.value != 0);
	return ((r.pos == tokens->size()) ? true : SetError(&r, "syntax error in #if"));
}

}	// cp
}	// c62dev
