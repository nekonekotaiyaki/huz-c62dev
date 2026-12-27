//--------------------------------------------------------------------------------------------------
// File		: parser_expr.cpp
// Desc		: huzc の構文解析のうち、式
//--------------------------------------------------------------------------------------------------
#include "parser.h"

namespace c62dev {
namespace c {

struct BINARYOP {
	const char	*text;
	CNodeOp		op;
	int			level;		// 大きいほど、強く結び付く
};

static const BINARYOP Binaries[] = {
	{ "||",	CNODE_LOGOR,	1 },	{ "&&",	CNODE_LOGAND,	2 },	{ "|",	CNODE_OR,	3 },	{ "^",	CNODE_XOR,	4 },
	{ "&",	CNODE_AND,		5 },	{ "==",	CNODE_EQ,		6 },	{ "!=",	CNODE_NE,	6 },	{ "<",	CNODE_LT,	7 },
	{ ">",	CNODE_GT,		7 },	{ "<=",	CNODE_LE,		7 },	{ ">=",	CNODE_GE,	7 },	{ "<<",	CNODE_SHL,	8 },
	{ ">>",	CNODE_SHR,		8 },	{ "+",	CNODE_ADD,		9 },	{ "-",	CNODE_SUB,	9 },	{ "*",	CNODE_MUL,	10 },
	{ "/",	CNODE_DIV,		10 },	{ "%",	CNODE_MOD,		10 },
};

static const BINARYOP Assigns[] = {
	{ "=",	CNODE_ERROR,	0 },	{ "+=",	CNODE_ADD,	0 },	{ "-=",		CNODE_SUB,	0 },	{ "*=",		CNODE_MUL,	0 },
	{ "/=",	CNODE_DIV,		0 },	{ "%=",	CNODE_MOD,	0 },	{ "<<=",	CNODE_SHL,	0 },	{ ">>=",	CNODE_SHR,	0 },
	{ "&=",	CNODE_AND,		0 },	{ "^=",	CNODE_XOR,	0 },	{ "|=",		CNODE_OR,	0 },
};

//--------------------------------------------------------------------------------------------------
// FindOperator
// Desc		: 演算子の表から探す
// Param	: 表
//			: 表の大きさ
//			: トークン
// Return	: 見つけたもの。なければ nullptr
//--------------------------------------------------------------------------------------------------
template <size_t N>
static const BINARYOP *FindOperator(const BINARYOP (&table)[N], const CTOKEN *t)
{
	for (size_t i = 0; (t->kind == CTOK_PUNCT) && (i < N); i++) {
		if (t->text == table[i].text) {
			return (&table[i]);
		}
	}
	return (nullptr);
}
//--------------------------------------------------------------------------------------------------
// ParseExpression
// Desc		: 式を読む（, も）
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseExpression()
{
	NODE *x = ParseAssignment();
	while (!mPanic && Is(",")) {
		u32 line = Token()->line;
		Advance();
		NODE *right = ParseAssignment();
		Mark(line);
		x = mExpr.comma(x, right);
		MarkHere();
	}
	return (mPanic ? mExpr.failed() : x);
}
//--------------------------------------------------------------------------------------------------
// ParseAssignment
// Desc		: 代入の式を読む
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseAssignment()
{
	NODE *x = mExpr.failed();
	if (Enter()) {
		x = ParseConditional();
		const BINARYOP *op = mPanic ? nullptr : FindOperator(Assigns, Token());
		if (op != nullptr) {
			u32 line = Token()->line;
			Advance();
			NODE *right = ParseAssignment();
			if (!mPanic) {
				Mark(line);
				x = mExpr.assign(op->op, x, right);
				MarkHere();
			}
		}
	}
	Leave();
	return (mPanic ? mExpr.failed() : x);
}
//--------------------------------------------------------------------------------------------------
// ParseConditional
// Desc		: ? : の式を読む
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseConditional()
{
	NODE *cond = ParseBinary(1);
	if (mPanic || !Is("?")) {
		return (cond);
	}
	u32 line = Token()->line;
	Advance();
	NODE *left = ParseExpression();
	if (mPanic || !Expect(":")) {
		return (mExpr.failed());
	}
	NODE *right = mExpr.failed();
	if (Enter()) {
		right = ParseConditional();
	}
	Leave();
	if (mPanic) {
		return (right);
	}
	Mark(line);
	NODE *x = mExpr.conditional(cond, left, right);
	MarkHere();
	return (x);
}
//--------------------------------------------------------------------------------------------------
// ParseBinary
// Desc		: 2つの項の演算を読む
// Param	: これ以上の強さの演算子だけを読む
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseBinary(int level)
{
	NODE *x = ParseCast();
	while (!mPanic) {
		const BINARYOP *op = FindOperator(Binaries, Token());
		if ((op == nullptr) || (op->level < level)) {
			break;
		}
		u32 line = Token()->line;
		Advance();
		NODE *right = ParseBinary(op->level + 1);
		if (mPanic) {
			break;
		}
		Mark(line);
		x = (op->level <= 2) ? mExpr.logical(op->op, x, right) : mExpr.binary(op->op, x, right);
		MarkHere();
	}
	return (mPanic ? mExpr.failed() : x);
}
//--------------------------------------------------------------------------------------------------
// ParseCast
// Desc		: （型）の付いた式を読む
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseCast()
{
	NODE *x = mExpr.failed();
	if (!Enter()) {
		Leave();
		return (x);
	}
	if (Is("(") && IsTypeName(PeekToken(1))) {
		u32 line = Token()->line;
		Advance();
		const CTYPE *type = ParseTypeName();
		if (!mPanic && Expect(")")) {
			x = ParseCast();
			if (!mPanic) {
				Mark(line);
				x = mExpr.cast(type, x);
				MarkHere();
			}
		}
	}
	else {
		x = ParseUnary();
	}
	Leave();
	return (x);
}
//--------------------------------------------------------------------------------------------------
// ParseUnary
// Desc		: 前に付く演算子の式を読む
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseUnary()
{
	static const struct {
		const char	*text;
		CNodeOp		op;
	} Table[] = {
		{ "-", CNODE_NEG }, { "~", CNODE_NOT }, { "!", CNODE_LOGNOT }, { "&", CNODE_ADDRESS }, { "*", CNODE_DEREF }, { "+", CNODE_CAST },
	};
	u32 line = Token()->line;
	if (Is("sizeof")) {
		return (ParseSizeof());
	}
	if (Is("++") || Is("--")) {
		CNodeOp op = Is("++") ? CNODE_ADD : CNODE_SUB;
		Advance();
		NODE *x = mExpr.failed();
		if (Enter()) {
			x = ParseUnary();
		}
		Leave();
		if (mPanic) {
			return (x);
		}
		Mark(line);
		x = mExpr.increment(op, x, false);
		MarkHere();
		return (x);
	}
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		if ((Token()->kind != CTOK_PUNCT) || !Is(Table[i].text)) {
			continue;
		}
		Advance();
		NODE *x = ParseCast();
		if (mPanic) {
			return (x);
		}
		Mark(line);
		if (Table[i].op == CNODE_ADDRESS) {
			x = mExpr.address(x);
		}
		else if (Table[i].op == CNODE_DEREF) {
			x = mExpr.deref(x);
		}
		else if (Table[i].op == CNODE_CAST) {
			// + は、int に広げるだけ。0 を引くのと同じ 
			x = mExpr.value(x);
			if ((x->op != CNODE_ERROR) && isPointer(x->type)) {
				Error(CERR_POINTER);
				x = mExpr.failed();
			}
			else if ((x->op != CNODE_ERROR) && (x->type->kind != CTYPE_FLOAT)) {
				x = mExpr.binary(CNODE_SUB, x, mExpr.integer(mUnit->types.basic(CTYPE_INT), 0));
			}
		}
		else {
			x = mExpr.unary(Table[i].op, x);
		}
		MarkHere();
		return (x);
	}
	return (ParsePostfix(ParsePrimary()));
}
//--------------------------------------------------------------------------------------------------
// ParseSizeof
// Desc		: sizeof を読む
// Param	: なし
// Return	: 式（unsigned int の定数）
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseSizeof()
{
	u32 line = Token()->line;
	const CTYPE *type;
	bool isField = false;
	bool isError = false;
	Advance();
	if (Is("(") && IsTypeName(PeekToken(1))) {
		Advance();
		type = ParseTypeName();
		if (!mPanic) {
			Expect(")");
		}
	}
	else {
		NODE *x = mExpr.failed();
		if (Enter()) {
			x = ParseUnary();
		}
		Leave();
		type = x->type;
		isField = (x->op == CNODE_MEMBER) && (x->bitWidth != 0);
		isError = (x->op == CNODE_ERROR);
	}
	if (mPanic || isError) {
		return (mExpr.failed());
	}
	u32 size = sizeOf(type);
	Mark(line);
	if (type->kind == CTYPE_VOID) {
		mMessages->warning(CWARN_SIZE);
		size = 1;
	}
	else if (!isComplete(type) || isField) {
		Error(((type->kind == CTYPE_RECORD) && !isField) ? CERR_INCOMPLETE : CERR_SIZEOF);
		size = 1;
	}
	NODE *x = mExpr.integer(mUnit->types.basic(CTYPE_UINT), size);
	MarkHere();
	return (x);
}
//--------------------------------------------------------------------------------------------------
// ParsePostfix
// Desc		: 後ろに付く演算子を読む
// Param	: 前の式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParsePostfix(NODE *x)
{
	while (!mPanic) {
		u32 line = Token()->line;
		if (Accept("[")) {
			NODE *sub = ParseExpression();
			if (mPanic || !Expect("]")) {
				break;
			}
			Mark(line);
			x = mExpr.index(x, sub);
		}
		else if (Accept("(")) {
			std::vector<NODE *> args;
			if (!Is(")")) {
				do {
					args.push_back(ParseAssignment());
				} while (!mPanic && Accept(","));
			}
			if (mPanic || !Expect(")")) {
				break;
			}
			Mark(line);
			x = mExpr.call(x, &args);
		}
		else if (Is(".") || Is("->")) {
			bool arrow = Is("->");
			std::string name;
			Advance();
			if (!TakeName(&name)) {
				SyntaxError();
				break;
			}
			Mark(line);
			x = mExpr.member(x, &name, arrow);
		}
		else if (Is("++") || Is("--")) {
			x = mExpr.increment(Is("++") ? CNODE_ADD : CNODE_SUB, x, true);
			Advance();
		}
		else {
			return (x);
		}
		MarkHere();
	}
	return (mExpr.failed());
}
//--------------------------------------------------------------------------------------------------
// StringNode
// Desc		: 文字列の式を作る
// Param	: 中身（Shift-JIS）
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::StringNode(const std::string *bytes)
{
	std::string name;
	const CTYPE *type = mUnit->types.array(mUnit->types.basic(mConfig->unsignedChar ? CTYPE_UCHAR : CTYPE_CHAR), (u32)bytes->size() + 1, false);
	SYMBOL *s = NewSymbol(&name, CSYM_STRING, type);
	INITITEM item = { type, 0, 0, 0, nullptr, *bytes };
	item.bytes.push_back(0);
	s->inits.push_back(item);
	s->storage = CSTORE_STATIC;
	s->defined = true;
	mSerial++;
	s->serial = mSerial;
	mUnit->strings.push_back(s);
	return (mExpr.symbol(s));
}
//--------------------------------------------------------------------------------------------------
// ParsePrimary
// Desc		: 名前、定数、文字列、( ) を読む
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParsePrimary()
{
	const CTOKEN *t = Token();
	NODE *x = nullptr;
	switch (t->kind) {
	case CTOK_INT:
	case CTOK_UINT:
		x = mExpr.integer(mUnit->types.basic((t->kind == CTOK_INT) ? CTYPE_INT : CTYPE_UINT), t->value);
		break;
	case CTOK_FLOAT:
		x = mExpr.number(t->number);
		break;
	case CTOK_STRING:
		x = StringNode(&t->text);
		break;
	case CTOK_NAME:
		return (ParseName());
	default:
		if (!Is("(")) {
			SyntaxError();
			return (mExpr.failed());
		}
		Advance();
		x = ParseExpression();
		if (mPanic || !Expect(")")) {
			return (mExpr.failed());
		}
		return (x);
	}
	Advance();
	return (x);
}
//--------------------------------------------------------------------------------------------------
// ParseName
// Desc		: 式の中の名前を読む
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseName()
{
	std::string name;
	u32 line = Token()->line;
	if (!TakeName(&name)) {
		SyntaxError();
		return (mExpr.failed());
	}
	SYMBOL *s = Find(&name);
	Mark(line);
	if (s == nullptr) {
		if (mFunction == nullptr) {
			Error(CERR_UNDEFINED_GLOBAL, &name);
		}
		else if (Is("(")) {
			// 宣言していない関数。int を返すことにする 
			std::vector<const CTYPE *> none;
			mMessages->warning(CWARN_IMPLICIT, &name);
			std::map<std::string, SYMBOL *>::iterator it = mGlobals.find(name);
			if (it != mGlobals.end()) {
				s = it->second;
			}
			else {
				s = NewSymbol(&name, CSYM_FUNCTION, mUnit->types.function(mUnit->types.basic(CTYPE_INT), &none, false, true));
				s->storage = CSTORE_EXTERN;
				s->global = true;
				s->implicit = true;
				mGlobals[name] = s;
			}
			mScopes[0].names[name] = s;
		}
		else {
			Error(CERR_UNDEFINED, &name);
			// 同じ名前のエラーを、1つの関数で何度も出さない 
			s = NewSymbol(&name, CSYM_VARIABLE, nullptr);
			mScopes[1].names[name] = s;
		}
	}
	else if (s->kind == CSYM_TYPEDEF) {
		MarkHere();
		SyntaxError();
		return (mExpr.failed());
	}
	NODE *x = ((s == nullptr) || (s->type == nullptr)) ? mExpr.failed() : mExpr.symbol(s);
	MarkHere();
	return (x);
}
//--------------------------------------------------------------------------------------------------
// ParseConstant
// Desc		: 整数の定数の式を読む
// Param	: 値の格納先
//			: 定数でないときのエラー
// Return	: 定数なら true
//--------------------------------------------------------------------------------------------------
bool Parser::ParseConstant(s32 *value, CErrorNumber number)
{
	u32 line = Token()->line;
	NODE *x = ParseConditional();
	if (mPanic) {
		return (false);
	}
	CONSTANT c;
	Mark(line);
	if (x->op == CNODE_ERROR) {
		MarkHere();
		return (false);
	}
	bool ok = isInteger(x->type) && mExpr.evaluate(x, &c) && (c.symbol == nullptr) && !c.isFloat;
	if (ok) {
		*value = (s32)c.value;
	}
	else {
		Error(number);
	}
	MarkHere();
	return (ok);
}

}	// c
}	// c62dev
