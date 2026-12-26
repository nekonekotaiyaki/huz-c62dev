//--------------------------------------------------------------------------------------------------
// File		: expr.cpp
// Desc		: 式の字句と構文、計算
//--------------------------------------------------------------------------------------------------
#include "expr.h"
#include <stdlib.h>
#include <string.h>
#include "lib/sjis/sjisenc.h"

#define	EXPR_DEPTH_MAX		(256)		// かっこと単項演算子の入れ子の上限
#define	EXPR_CHARS_MAX		(4)			// 文字定数の最大バイト数

namespace c62dev {
namespace as {

// 演算子の表。長いものを先に置く
struct ASOPNAME {
	const char	*name;
	int			level;		// 二項演算子の段（0 が一番後に計算する）。-1 は単項
	AsOperator	op;
};

static const ASOPNAME OpTable[] = {
	{ "||",		0,	ASOP_LOR },
	{ "&&",		1,	ASOP_LAND },
	{ "|",		3,	ASOP_OR },
	{ "^",		3,	ASOP_XOR },
	{ "&",		4,	ASOP_AND },
	{ "==",		2,	ASOP_EQ },
	{ "!=",		2,	ASOP_NE },
	{ "<<",		6,	ASOP_SHL },
	{ ">>",		6,	ASOP_SHR },
	{ "<=",		2,	ASOP_LE },
	{ ">=",		2,	ASOP_GE },
	{ "<",		2,	ASOP_LT },
	{ ">",		2,	ASOP_GT },
	{ "+",		5,	ASOP_ADD },
	{ "-",		5,	ASOP_SUB },
	{ "*",		6,	ASOP_MUL },
	{ "/",		6,	ASOP_DIV },
	{ "%",		6,	ASOP_MOD },
	{ "eq",		2,	ASOP_EQ },
	{ "ne",		2,	ASOP_NE },
	{ "lt",		2,	ASOP_LT },
	{ "le",		2,	ASOP_LE },
	{ "gt",		2,	ASOP_GT },
	{ "ge",		2,	ASOP_GE },
	{ "slt",	2,	ASOP_SLT },
	{ "sle",	2,	ASOP_SLE },
	{ "sgt",	2,	ASOP_SGT },
	{ "sge",	2,	ASOP_SGE },
	{ "mod",	6,	ASOP_MOD },
	{ "lsr",	6,	ASOP_SHR },
	{ "lsl",	6,	ASOP_SHL },
	{ "asr",	6,	ASOP_ASR },
	{ "+",		-1,	ASOP_PLUS },
	{ "-",		-1,	ASOP_NEG },
	{ "!",		-1,	ASOP_LNOT },
	{ "~",		-1,	ASOP_NOT },
	{ "high",	-1,	ASOP_HIGH },
	{ "low",	-1,	ASOP_LOW },
	{ "highw",	-1,	ASOP_HI },
	{ "hi",		-1,	ASOP_HI },
	{ "loww",	-1,	ASOP_LO },
	{ "lo",		-1,	ASOP_LO },
	{ "hi1",	-1,	ASOP_HI1 },
	{ "sbyte",	-1,	ASOP_SBYTE },
	{ "rev",	-1,	ASOP_REV },
};
static const int LevelCount = 7;

//--------------------------------------------------------------------------------------------------
// SetError
// Desc		: エラーの理由を入れる
// Param	: 格納先
//			: 理由
// Return	: false
//--------------------------------------------------------------------------------------------------
static bool SetError(std::string *err, const char *msg)
{
	*err = msg;
	return (false);
}
//--------------------------------------------------------------------------------------------------
// IsNameTop
// Desc		: 名前の1文字目に使えるか
// Param	: 文字 
// Return	: 真偽 
//--------------------------------------------------------------------------------------------------
static bool IsNameTop(char c)
{
	return (((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) || (c == '_') || (c == '?') || (c == '@'));
}
//--------------------------------------------------------------------------------------------------
// IsDigit
// Desc		: 数字か
// Param	: 文字 
// Return	: 真偽 
//--------------------------------------------------------------------------------------------------
static bool IsDigit(char c)
{
	return ((c >= '0') && (c <= '9'));
}
//--------------------------------------------------------------------------------------------------
// IsNameChar
// Desc		: 名前の2文字目以降に使えるか
// Param	: 文字 
// Return	: 真偽 
//--------------------------------------------------------------------------------------------------
static bool IsNameChar(char c)
{
	return (IsNameTop(c) || IsDigit(c));
}
//--------------------------------------------------------------------------------------------------
// Peek
// Desc		: 今の位置の文字
// Param	: 位置
//			: 先の文字数
// Return	: 文字。行の終わりなら 0
//--------------------------------------------------------------------------------------------------
static char Peek(const ASCURSOR *cur, size_t ahead = 0)
{
	size_t p = cur->pos + ahead;
	return ((p < cur->text->size()) ? (*cur->text)[p] : 0);
}
//--------------------------------------------------------------------------------------------------
// DigitValue
// Desc		: 数字の値
// Param	: 文字
// Return	: 値。数字でなければ 99
//--------------------------------------------------------------------------------------------------
static u32 DigitValue(char c)
{
	if (IsDigit(c)) {
		return ((u32)(c - '0'));
	}
	if ((c >= 'a') && (c <= 'f')) {
		return ((u32)(c - 'a' + 10));
	}
	if ((c >= 'A') && (c <= 'F')) {
		return ((u32)(c - 'A' + 10));
	}
	return (99);
}
//--------------------------------------------------------------------------------------------------
// toLower
// Desc		: 英小文字にする
// Param	: 文字列
// Return	: 小文字にしたもの
//--------------------------------------------------------------------------------------------------
std::string toLower(const std::string &text)
{
	std::string s = text;
	for (size_t i = 0; i < s.size(); i++) {
		if ((s[i] >= 'A') && (s[i] <= 'Z')) {
			s[i] = (char)(s[i] - 'A' + 'a');
		}
	}
	return (s);
}
//--------------------------------------------------------------------------------------------------
// isOperatorName
// Desc		: 演算子の名前か
// Param	: 名前
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool isOperatorName(const std::string *name)
{
	std::string s = toLower(*name);
	for (size_t i = 0; i < sizeof(OpTable) / sizeof(OpTable[0]); i++) {
		if (s == OpTable[i].name) {
			return (true);
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// skipSpace
// Desc		: 空白を読み飛ばす
// Param	: 位置
//--------------------------------------------------------------------------------------------------
void skipSpace(ASCURSOR *cur)
{
	while ((Peek(cur) == ' ') || (Peek(cur) == '\t')) {
		cur->pos++;
	}
}
//--------------------------------------------------------------------------------------------------
// atEnd
// Desc		: 行の終わりか
// Param	: 位置
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool atEnd(ASCURSOR *cur)
{
	skipSpace(cur);
	return ((Peek(cur) == 0) || (Peek(cur) == ';'));
}
//--------------------------------------------------------------------------------------------------
// acceptChar
// Desc		: 次の文字が c なら読む
// Param	: 位置
//			: 文字
// Return	: 読んだら true
//--------------------------------------------------------------------------------------------------
bool acceptChar(ASCURSOR *cur, char c)
{
	skipSpace(cur);
	if (Peek(cur) != c) {
		return (false);
	}
	cur->pos++;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// readName
// Desc		: 名前を読む
// Param	: 位置
//			: 格納先
// Return	: 名前があれば true
//--------------------------------------------------------------------------------------------------
bool readName(ASCURSOR *cur, std::string *name)
{
	skipSpace(cur);
	if (!IsNameTop(Peek(cur))) {
		return (false);
	}
	size_t top = cur->pos;
	while (IsNameChar(Peek(cur))) {
		cur->pos++;
	}
	*name = cur->text->substr(top, cur->pos - top);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadEscape
// Desc		: \ の次から読んで、1バイトにする
// Param	: 位置
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void ReadEscape(ASCURSOR *cur, std::string *out)
{
	static const char From[] = "atnbfvr";
	static const char To[] = "\x07\x09\x0A\x08\x0C\x0B\x0D";
	char c = Peek(cur);
	const char *p = (c != 0) ? strchr(From, c) : nullptr;
	if (p != nullptr) {
		out->push_back(To[p - From]);
		cur->pos++;
	}
	else if ((c == 'x') && (DigitValue(Peek(cur, 1)) < 16)) {
		u32 v = 0;
		cur->pos++;
		for (int i = 0; (i < 2) && (DigitValue(Peek(cur)) < 16); i++) {
			v = v * 16 + DigitValue(Peek(cur));
			cur->pos++;
		}
		out->push_back((char)v);
	}
	else if (DigitValue(c) < 8) {
		u32 v = 0;
		for (int i = 0; (i < 3) && (DigitValue(Peek(cur)) < 8); i++) {
			v = v * 8 + DigitValue(Peek(cur));
			cur->pos++;
		}
		out->push_back((char)v);
	}
	// ほかの文字は、\ だけを取り除く（文字は、呼び出し側が普通に読む）
	else if ((c == '\\') || (c == '"') || (c == '\'')) {
		out->push_back(c);
		cur->pos++;
	}
}
//--------------------------------------------------------------------------------------------------
// readString
// Desc		: 引用符で囲んだ文字列を読む
// Param	: 位置（引用符の上）
//			: true なら \ をそのまま残す
//			: 格納先（Shift-JIS）
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool readString(ASCURSOR *cur, bool raw, std::string *out, std::string *err)
{
	out->clear();
	skipSpace(cur);
	char quote = Peek(cur);
	if ((quote != '"') && (quote != '\'')) {
		return (SetError(err, "illegal operand"));
	}
	cur->pos++;

	// エスケープ文字の結果は、変換しない（\x81 などで、Shift-JIS を直接書けるように）
	std::string plain;
	for (;;) {
		char c = Peek(cur);
		bool escape = ((c == '\\') && !raw && !cur->noEscape);
		if ((c == quote) || (c == 0) || escape) {
			if (!sjis::appendFromUtf8(&plain, out)) {
				return (SetError(err, "character not in Shift-JIS"));
			}
			plain.clear();
			if (c == 0) {
				return (SetError(err, "string unterminated"));
			}
			cur->pos++;
			if (c == quote) {
				return (true);
			}
			ReadEscape(cur, out);
			continue;
		}
		plain.push_back(c);
		cur->pos++;
	}
}

//--------------------------------------------------------------------------------------------------
// 値 
//--------------------------------------------------------------------------------------------------
// InitValue
// Desc		: 値を、数 0 にする
// Param	: 値
//--------------------------------------------------------------------------------------------------
static void InitValue(ASVALUE *v)
{
	v->type = ASTYPE_ABS;
	v->value = 0;
	v->seg = 0;
	v->isFloat = false;
	v->isString = false;
	v->text.clear();
	v->terms.clear();
}
//--------------------------------------------------------------------------------------------------
// PushTerm
// Desc		: 計算の手順に、値を積む
// Param	: 式の結果（型と値を入れておく）
//--------------------------------------------------------------------------------------------------
static void PushTerm(ASVALUE *v)
{
	ASTERM t;
	t.isOp = false;
	t.isUnary = false;
	t.op = ASOP_PLUS;
	t.type = v->type;
	t.seg = v->seg;
	t.value = v->value;
	v->terms.push_back(t);
}
//--------------------------------------------------------------------------------------------------
// PushOp
// Desc		: 計算の手順に、演算子を足す
// Param	: 式の結果
//			: 演算子
//			: 単項なら true
//--------------------------------------------------------------------------------------------------
static void PushOp(ASVALUE *v, AsOperator op, bool isUnary)
{
	ASTERM t;
	t.isOp = true;
	t.isUnary = isUnary;
	t.op = op;
	t.type = ASTYPE_ABS;
	t.seg = 0;
	t.value = 0;
	v->terms.push_back(t);
}
//--------------------------------------------------------------------------------------------------
// CalcUnary
// Desc		: 数の単項演算
// Param	: 演算子
//			: 値（結果も入る）
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool CalcUnary(AsOperator op, u32 *v, std::string *err)
{
	u32 a = *v;
	switch (op) {
	case ASOP_PLUS:		break;
	case ASOP_NEG:		*v = 0u - a;	break;
	case ASOP_NOT:		*v = ~a;	break;
	case ASOP_LNOT:		*v = (a == 0) ? 1 : 0;	break;
	case ASOP_HIGH:		*v = (a >> 8) & 0xFF;	break;
	case ASOP_LOW:		*v = a & 0xFF;	break;
	case ASOP_HI:		*v = a >> 16;	break;
	case ASOP_LO:		*v = a & 0xFFFF;	break;
	case ASOP_HI1:		*v = ((a >> 16) + ((a >> 15) & 1)) & 0xFFFF;	break;
	case ASOP_REV:		*v = ((a >> 8) & 0xFF) | ((a & 0xFF) << 8);	break;
	case ASOP_SBYTE:
		if (((s32)a < -128) || ((s32)a > 127)) {
			return (SetError(err, "relative byte out of range"));
		}
		break;
	default:
		return (SetError(err, "illegal expression"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// CalcBinary
// Desc		: 数の二項演算
// Param	: 演算子
//			: 左、右
//			: 結果の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool CalcBinary(AsOperator op, u32 a, u32 b, u32 *out, std::string *err)
{
	s32 sa = (s32)a;
	s32 sb = (s32)b;
	switch (op) {
	case ASOP_MUL:	*out = a * b;	break;
	case ASOP_DIV:
	case ASOP_MOD:
		if (b == 0) {
			return (SetError(err, "division by zero"));
		}
		// 0x80000000 / -1 は、32ビットに収まらない
		if (sb == -1) {
			*out = (op == ASOP_DIV) ? (0u - a) : 0;
		}
		else {
			*out = (u32)((op == ASOP_DIV) ? (sa / sb) : (sa % sb));
		}
		break;
	case ASOP_SHR:	*out = a >> (b & 31);	break;
	case ASOP_SHL:	*out = a << (b & 31);	break;
	case ASOP_ASR:	*out = (u32)((s64)sa >> (b & 31));	break;
	case ASOP_ADD:	*out = a + b;	break;
	case ASOP_SUB:	*out = a - b;	break;
	case ASOP_EQ:	*out = (a == b);	break;
	case ASOP_NE:	*out = (a != b);	break;
	case ASOP_LT:	*out = (a < b);		break;
	case ASOP_LE:	*out = (a <= b);	break;
	case ASOP_GT:	*out = (a > b);		break;
	case ASOP_GE:	*out = (a >= b);	break;
	case ASOP_SLT:	*out = (sa < sb);	break;
	case ASOP_SLE:	*out = (sa <= sb);	break;
	case ASOP_SGT:	*out = (sa > sb);	break;
	case ASOP_SGE:	*out = (sa >= sb);	break;
	case ASOP_AND:	*out = a & b;	break;
	case ASOP_XOR:	*out = a ^ b;	break;
	case ASOP_OR:	*out = a | b;	break;
	case ASOP_LAND:	*out = ((a != 0) && (b != 0));	break;
	case ASOP_LOR:	*out = ((a != 0) || (b != 0));	break;
	default:
		return (SetError(err, "illegal expression"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ApplyUnary
// Desc		: 単項演算
// Param	: 演算子
//			: 値（結果も入る）
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ApplyUnary(AsOperator op, ASVALUE *v, std::string *err)
{
	v->isString = false;
	PushOp(v, op, true);
	if (v->isFloat) {
		if (op == ASOP_NEG) {
			v->value ^= 0x80000000u;
			return (true);
		}
		return ((op == ASOP_PLUS) ? true : SetError(err, "illegal operand"));
	}
	if (v->type == ASTYPE_ABS) {
		return (CalcUnary(op, &v->value, err));
	}
	if (v->type == ASTYPE_REL) {
		if (op == ASOP_PLUS) {
			return (true);
		}
		if ((op == ASOP_NEG) || (op == ASOP_NOT) || (op == ASOP_LNOT)) {
			return (SetError(err, "illegal relative expression"));
		}
	}
	v->type = ASTYPE_EXT;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ApplyBinary
// Desc		: 二項演算。型の決まりは、FXAS.TXT の 2.10 の表と、実物の fxas の動き
// Param	: 演算子
//			: 左（結果も入る）
//			: 右
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ApplyBinary(AsOperator op, ASVALUE *a, const ASVALUE *b, std::string *err)
{
	a->isString = false;
	a->terms.insert(a->terms.end(), b->terms.begin(), b->terms.end());
	PushOp(a, op, false);
	if (a->isFloat || b->isFloat) {
		return (SetError(err, "illegal operand"));
	}
	if ((a->type == ASTYPE_ABS) && (b->type == ASTYPE_ABS)) {
		return (CalcBinary(op, a->value, b->value, &a->value, err));
	}
	if (op == ASOP_LOR) {
		return (SetError(err, "illegal external expression"));
	}

	// ラベルに数を足す、引く。同じセグメントのラベルの差
	bool relA = (a->type == ASTYPE_REL);
	bool relB = (b->type == ASTYPE_REL);
	if ((op == ASOP_ADD) || (op == ASOP_SUB)) {
		if ((op == ASOP_SUB) && relA && relB && (a->seg == b->seg)) {
			a->type = ASTYPE_ABS;
			a->value -= b->value;
			return (true);
		}
		if ((relA && (b->type == ASTYPE_ABS)) || (relB && (a->type == ASTYPE_ABS))) {
			a->seg = relA ? a->seg : b->seg;
			a->type = ASTYPE_REL;
			a->value = (op == ASOP_ADD) ? (a->value + b->value) : (a->value - b->value);
			return (true);
		}
	}
	// ほかの演算に使えるラベルは、「ラベル & 数」と「ラベル シフト 数」。外部シンボルとの演算は、何でもよい 
	else if ((relA || relB) && (a->type != ASTYPE_EXT) && (b->type != ASTYPE_EXT)) {
		bool usable = (op == ASOP_AND) || (op == ASOP_SHR) || (op == ASOP_SHL) || (op == ASOP_ASR);
		if (!usable || relB) {
			return (SetError(err, "illegal relative expression"));
		}
	}
	a->type = ASTYPE_EXT;
	return (true);
}

//--------------------------------------------------------------------------------------------------
// 構文 
//--------------------------------------------------------------------------------------------------
// ParseDigits
// Desc		: 数字の並びを、数にする（_ は飛ばす。32ビットを超えたら、下だけ残す）
// Param	: 数字の並び
//			: 基数
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ParseDigits(const std::string &text, u32 radix, u32 *out)
{
	bool any = false;
	*out = 0;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '_') {
			continue;
		}
		u32 d = DigitValue(text[i]);
		if (d >= radix) {
			return (false);
		}
		*out = *out * radix + d;
		any = true;
	}
	return (any);
}
//--------------------------------------------------------------------------------------------------
// ReadFloat
// Desc		: 浮動小数点数があれば読む。.5 や 1. の形も読む
// Param	: 位置
//			: 値
// Return	: 読んだら true
//--------------------------------------------------------------------------------------------------
static bool ReadFloat(ASCURSOR *cur, ASVALUE *v)
{
	size_t n = 0;
	bool real = false;
	std::string text;
	while (IsDigit(Peek(cur, n)) || (Peek(cur, n) == '_')) {
		n++;
	}
	size_t head = n;
	if (Peek(cur, n) == '.') {
		real = true;
		n++;
		while (IsDigit(Peek(cur, n))) {
			n++;
		}
		if ((head == 0) && (n == 1)) {
			return (false);
		}
	}
	if ((Peek(cur, n) == 'e') || (Peek(cur, n) == 'E')) {
		size_t m = n + 1;
		if ((Peek(cur, m) == '+') || (Peek(cur, m) == '-')) {
			m++;
		}
		size_t top = m;
		while (IsDigit(Peek(cur, m))) {
			m++;
		}
		if ((m > top) && !IsNameChar(Peek(cur, m))) {
			real = true;
			n = m;
		}
	}
	if (!real) {
		return (false);
	}
	for (size_t i = 0; i < n; i++) {
		if (Peek(cur, i) != '_') {
			text.push_back(Peek(cur, i));
		}
	}
	float f = strtof(text.c_str(), nullptr);
	memcpy(&v->value, &f, sizeof(v->value));
	v->isFloat = true;
	cur->pos += n;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadNumber
// Desc		: 数値を読む
// Param	: 位置（数字、$、\、% の上）
//			: 値
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadNumber(ASCURSOR *cur, ASVALUE *v, std::string *err)
{
	char top = Peek(cur);
	if (ReadFloat(cur, v)) {
		PushTerm(v);
		return (true);
	}
	u32 radix = 10;
	if ((top == '$') || (top == '\\') || (top == '%')) {
		radix = (top == '$') ? 16 : ((top == '\\') ? 8 : 2);
		cur->pos++;
	}
	size_t start = cur->pos;
	while (IsNameChar(Peek(cur))) {
		cur->pos++;
	}
	std::string text = toLower(cur->text->substr(start, cur->pos - start));
	if ((radix == 10) && (text.size() >= 2)) {
		char last = text[text.size() - 1];
		if ((text[0] == '0') && ((text[1] == 'x') || (text[1] == 'o'))) {
			radix = (text[1] == 'x') ? 16 : 8;
			text = text.substr(2);
		}
		else if ((last == 'h') || (last == 'q') || (last == 'b')) {
			radix = (last == 'h') ? 16 : ((last == 'q') ? 8 : 2);
			text.resize(text.size() - 1);
		}
	}
	if (!ParseDigits(text, radix, &v->value)) {
		return (SetError(err, "illegal number character"));
	}
	PushTerm(v);
	return (true);
}

static bool ReadLevel(ASCURSOR *cur, int level, int depth, ASVALUE *v, std::string *err);

//--------------------------------------------------------------------------------------------------
// ReadPrimary
// Desc		: 要素を読む
// Param	: 位置
//			: 入れ子の深さ
//			: 値
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadPrimary(ASCURSOR *cur, int depth, ASVALUE *v, std::string *err)
{
	InitValue(v);
	skipSpace(cur);
	char c = Peek(cur);
	if (c == '(') {
		cur->pos++;
		if (!ReadLevel(cur, 0, depth + 1, v, err)) {
			return (false);
		}
		v->isString = false;
		return (acceptChar(cur, ')') ? true : SetError(err, "illegal operand"));
	}
	if ((c == '"') || (c == '\'')) {
		if (!readString(cur, false, &v->text, err)) {
			return (false);
		}
		// 長すぎるかは、文字列のまま使うもの（db など）があるので、使う側が調べる
		for (size_t i = 0; i < v->text.size(); i++) {
			v->value = (v->value << 8) | (u8)v->text[i];
		}
		v->isString = true;
		PushTerm(v);
		return (true);
	}
	if (IsDigit(c) || (c == '$') || (c == '\\') || (c == '%') || ((c == '.') && IsDigit(Peek(cur, 1)))) {
		return (ReadNumber(cur, v, err));
	}
	if ((c == '.') || (c == '*')) {
		cur->pos++;
		v->type = ASTYPE_REL;
		v->seg = cur->seg;
		v->value = cur->offset;
		PushTerm(v);
		return (true);
	}
	std::string name;
	if (!readName(cur, &name)) {
		return (SetError(err, "illegal operand"));
	}
	ASTERM t;
	t.isOp = false;
	t.isUnary = false;
	t.op = ASOP_PLUS;
	t.type = ASTYPE_ABS;
	t.seg = 0;
	t.value = 0;
	if (!cur->lookup(&name, &t, err, cur->user)) {
		return (false);
	}
	v->type = t.type;
	v->seg = t.seg;
	v->value = t.value;
	v->terms.push_back(t);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// FindOp
// Desc		: 今の位置の演算子を探す（空白は飛ばす。位置は変えない）
// Param	: 位置
//			: 二項演算子の段。-1 なら単項
//			: 演算子の長さ（空白を含む）の格納先
// Return	: 表の中の演算子。なければ nullptr
//--------------------------------------------------------------------------------------------------
static const ASOPNAME *FindOp(const ASCURSOR *cur, int level, size_t *size)
{
	size_t skip = 0;
	while ((Peek(cur, skip) == ' ') || (Peek(cur, skip) == '\t')) {
		skip++;
	}
	size_t len = 0;
	if (IsNameTop(Peek(cur, skip))) {
		while (IsNameChar(Peek(cur, skip + len))) {
			len++;
		}
	}
	std::string word = toLower(cur->text->substr((cur->pos + skip < cur->text->size()) ? (cur->pos + skip) : cur->text->size(), (len != 0) ? len : 2));
	for (size_t i = 0; i < sizeof(OpTable) / sizeof(OpTable[0]); i++) {
		const ASOPNAME *o = &OpTable[i];
		size_t n = strlen(o->name);
		if ((level < 0) != (o->level < 0)) {
			continue;
		}
		// 記号は、長いものから順に見て、最初に合ったもの（& と && を間違えない）
		bool hit = (len != 0) ? (word == o->name) : (!IsNameTop(o->name[0]) && (word.compare(0, n, o->name) == 0));
		if (hit) {
			*size = skip + n;
			return ((o->level == level) ? o : nullptr);
		}
	}
	return (nullptr);
}
//--------------------------------------------------------------------------------------------------
// ReadUnary
// Desc		: 単項を読む
// Param	: 位置
//			: 入れ子の深さ
//			: 値
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadUnary(ASCURSOR *cur, int depth, ASVALUE *v, std::string *err)
{
	if (depth > EXPR_DEPTH_MAX) {
		return (SetError(err, "expression too long"));
	}
	size_t size;
	const ASOPNAME *o = FindOp(cur, -1, &size);
	if (o == nullptr) {
		return (ReadPrimary(cur, depth, v, err));
	}
	cur->pos += size;
	if (!ReadUnary(cur, depth + 1, v, err)) {
		return (false);
	}
	if (v->isString && (v->text.size() > EXPR_CHARS_MAX)) {
		return (SetError(err, "string constant too long"));
	}
	return (ApplyUnary(o->op, v, err));
}
//--------------------------------------------------------------------------------------------------
// ReadLevel
// Desc		: 二項演算の、ある段を読む
// Param	: 位置
//			: 段（0 が一番後に計算する）
//			: 入れ子の深さ
//			: 値
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadLevel(ASCURSOR *cur, int level, int depth, ASVALUE *v, std::string *err)
{
	if (level == LevelCount) {
		return (ReadUnary(cur, depth, v, err));
	}
	if (!ReadLevel(cur, level + 1, depth, v, err)) {
		return (false);
	}
	size_t size;
	for (const ASOPNAME *o = FindOp(cur, level, &size); o != nullptr; o = FindOp(cur, level, &size)) {
		ASVALUE right;
		cur->pos += size;
		if (!ReadLevel(cur, level + 1, depth, &right, err)) {
			return (false);
		}
		if ((v->isString && (v->text.size() > EXPR_CHARS_MAX)) || (right.isString && (right.text.size() > EXPR_CHARS_MAX))) {
			return (SetError(err, "string constant too long"));
		}
		if (!ApplyBinary(o->op, v, &right, err)) {
			return (false);
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// readExpr
// Desc		: 式を読んで計算する
// Param	: 位置
//			: 結果の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool readExpr(ASCURSOR *cur, ASVALUE *value, std::string *err)
{
	return (ReadLevel(cur, 0, 0, value, err));
}
//--------------------------------------------------------------------------------------------------
// foldTerms
// Desc		: 計算の手順の中で、数になる部分を、1つの数にまとめる（e1*(2+3) を e1*5 に）
// Param	: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
void foldTerms(ASVALUE *value)
{
	std::vector<ASVALUE> stack;
	std::string err;
	for (size_t i = 0; i < value->terms.size(); i++) {
		const ASTERM *t = &value->terms[i];
		if (!t->isOp) {
			ASVALUE v;
			InitValue(&v);
			v.type = t->type;
			v.seg = t->seg;
			v.value = t->value;
			PushTerm(&v);
			stack.push_back(v);
			continue;
		}
		if (t->isUnary) {
			ApplyUnary(t->op, &stack.back(), &err);
		}
		else {
			ASVALUE right = stack.back();
			stack.pop_back();
			ApplyBinary(t->op, &stack.back(), &right, &err);
		}
		if (stack.back().type == ASTYPE_ABS) {
			stack.back().terms.clear();
			PushTerm(&stack.back());
		}
	}
	value->terms = stack[0].terms;
}
//--------------------------------------------------------------------------------------------------
// setNumber
// Desc		: 値を、数にする
// Param	: 値
//			: 数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void setNumber(ASVALUE *value, u32 number)
{
	InitValue(value);
	value->value = number;
	PushTerm(value);
}
//--------------------------------------------------------------------------------------------------
// negate
// Desc		: 符号を反転する（2の補数）
// Param	: 値（結果も入る）
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool negate(ASVALUE *value, std::string *err)
{
	return (ApplyUnary(ASOP_NEG, value, err));
}
//--------------------------------------------------------------------------------------------------
// calcTerms
// Desc		: 計算の手順（の一部）を計算する
// Param	: 手順
//			: 個数
//			: 結果の格納先（手順は入らない）
// Return	: ちょうど1つの値になれば true
//--------------------------------------------------------------------------------------------------
bool calcTerms(const ASTERM *terms, size_t count, ASVALUE *value)
{
	std::vector<ASVALUE> stack;
	std::string err;
	for (size_t i = 0; i < count; i++) {
		const ASTERM *t = &terms[i];
		if (!t->isOp) {
			ASVALUE v;
			InitValue(&v);
			v.type = t->type;
			v.seg = t->seg;
			v.value = t->value;
			stack.push_back(v);
			continue;
		}
		if (t->isUnary) {
			if (stack.empty() || !ApplyUnary(t->op, &stack.back(), &err)) {
				return (false);
			}
			continue;
		}
		if (stack.size() < 2) {
			return (false);
		}
		ASVALUE right = stack.back();
		stack.pop_back();
		if (!ApplyBinary(t->op, &stack.back(), &right, &err)) {
			return (false);
		}
	}
	if (stack.size() != 1) {
		return (false);
	}
	*value = stack[0];
	value->terms.clear();
	return (true);
}

}	// as
}	// c62dev
