//--------------------------------------------------------------------------------------------------
// File		: parser_stmt.cpp
// Desc		: huzc の構文解析のうち、文
//--------------------------------------------------------------------------------------------------
#include "parser.h"

namespace c62dev {
namespace c {

//--------------------------------------------------------------------------------------------------
// NewStmt
// Desc		: 文を1つ作る
// Param	: 種類
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::NewStmt(CStmtKind kind)
{
	STMT s;
	s.kind = kind;
	s.expr = nullptr;
	s.init = nullptr;
	s.step = nullptr;
	s.body = nullptr;
	s.elseBody = nullptr;
	s.symbol = nullptr;
	s.value = 0;
	s.maskRegs = 0;
	s.saveRegs = 0;
	s.optimize = mOptimize;
	s.line = Token()->line;
	s.file = Token()->file;
	mUnit->stmts.push_back(s);
	return (&mUnit->stmts.back());
}
//--------------------------------------------------------------------------------------------------
// ParseBlock
// Desc		: { から } までを読む
// Param	: 関数の本体なら true
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseBlock(bool function)
{
	STMT *block = NewStmt(CSTMT_BLOCK);
	u32 oldMask = mMaskRegs;
	Expect("{");
	OpenScope();
	block->maskRegs = mMaskRegs;
	bool top = !mPanic;
	while (!Is("}") && (Token()->kind != CTOK_END)) {
		size_t start = mPos;
		if (IsDeclaration()) {
			if (!top && (Is("regmsk") || Is("regsave"))) {
				// ブロックの全体に効くので、先頭にしか書けない 
				SyntaxError();
			}
			else {
				ParseLocal(block);
				mMaskRegs = block->maskRegs;
			}
		}
		else {
			top = false;
			block->children.push_back(ParseStatement());
		}
		if (mPanic) {
			Recover(true);
		}
		if (mPos == start) {
			Advance();
		}
	}
	CloseScope();
	mMaskRegs = oldMask;
	if (function) {
		mFunction->lastLine = Token()->line;
	}
	Expect("}");
	return (block);
}
//--------------------------------------------------------------------------------------------------
// ParseStatement
// Desc		: 文を1つ読む
// Param	: なし
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseStatement()
{
	STMT *s = nullptr;
	if (!Enter()) {
		s = NewStmt(CSTMT_EMPTY);
	}
	else if (Is("{")) {
		s = ParseBlock(false);
	}
	else if (Token()->kind == CTOK_ASM) {
		s = NewStmt(CSTMT_ASM);
		s->text = Token()->text;
		Advance();
	}
	else if (Is("if")) {
		s = ParseIf();
	}
	else if (Is("while")) {
		s = NewStmt(CSTMT_WHILE);
		Advance();
		s->expr = ParseCondition();
		s->body = ParseBody(true);
	}
	else if (Is("do")) {
		s = NewStmt(CSTMT_DO);
		Advance();
		s->body = ParseBody(true);
		if (!mPanic && Expect("while")) {
			s->expr = ParseCondition();
			if (!mPanic) {
				Expect(";");
			}
		}
	}
	else if (Is("for")) {
		s = ParseFor();
	}
	else if (Is("switch")) {
		s = ParseSwitch();
	}
	else if (Is("case") || Is("default")) {
		s = ParseCase(Is("default"));
	}
	else if (Is("return")) {
		s = ParseReturn();
	}
	else if (Is("break") || Is("continue")) {
		bool isBreak = Is("break");
		s = NewStmt(isBreak ? CSTMT_BREAK : CSTMT_CONTINUE);
		if (isBreak ? (mBreaks == 0) : (mLoops == 0)) {
			Error(isBreak ? CERR_BREAK : CERR_CONTINUE);
		}
		Advance();
		Expect(";");
	}
	else if (Is("goto")) {
		s = NewStmt(CSTMT_GOTO);
		Advance();
		if (TakeName(&s->text)) {
			LABEL *label = FindLabel(&s->text);
			label->used = true;
			Expect(";");
		}
		else {
			SyntaxError();
		}
	}
	else if (Is(";")) {
		s = NewStmt(CSTMT_EMPTY);
		Advance();
	}
	else if ((Token()->kind == CTOK_NAME) && IsAt(PeekToken(1), ":")) {
		s = ParseLabel();
	}
	else {
		s = NewStmt(CSTMT_EXPR);
		s->expr = mExpr.value(ParseExpression());
		if (!mPanic) {
			Expect(";");
		}
	}
	Leave();
	return (s);
}
//--------------------------------------------------------------------------------------------------
// ParseBody
// Desc		: 繰り返しや switch の、本体を読む
// Param	: 繰り返しなら true（continue が使える）
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseBody(bool loop)
{
	if (mPanic) {
		return (NewStmt(CSTMT_EMPTY));
	}
	mBreaks++;
	mLoops += loop ? 1 : 0;
	STMT *s = ParseStatement();
	mBreaks--;
	mLoops -= loop ? 1 : 0;
	return (s);
}
//--------------------------------------------------------------------------------------------------
// ParseCondition
// Desc		: ( 条件 ) を読む
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *Parser::ParseCondition()
{
	u32 line = Token()->line;
	if (!Expect("(")) {
		return (mExpr.failed());
	}
	NODE *x = ParseExpression();
	if (mPanic || !Expect(")")) {
		return (mExpr.failed());
	}
	Mark(line);
	x = mExpr.condition(x);
	MarkHere();
	return (x);
}
//--------------------------------------------------------------------------------------------------
// ParseIf
// Desc		: if を読む
// Param	: なし
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseIf()
{
	STMT *s = NewStmt(CSTMT_IF);
	Advance();
	s->expr = ParseCondition();
	s->body = mPanic ? NewStmt(CSTMT_EMPTY) : ParseStatement();
	if (!mPanic && Accept("else")) {
		s->elseBody = ParseStatement();
	}
	return (s);
}
//--------------------------------------------------------------------------------------------------
// ParseFor
// Desc		: for を読む
// Param	: なし
// Return	: 文。( ) の中に宣言があれば、宣言と for を入れたブロック
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseFor()
{
	STMT *s = NewStmt(CSTMT_FOR);
	STMT *block = nullptr;
	Advance();
	Expect("(");
	if (!mPanic && IsDeclaration() && !Is("regmsk") && !Is("regsave")) {
		block = NewStmt(CSTMT_BLOCK);
		block->maskRegs = mMaskRegs;
		OpenScope();
		ParseLocal(block);
	}
	else {
		if (!mPanic && !Is(";")) {
			s->init = mExpr.value(ParseExpression());
		}
		if (!mPanic) {
			Expect(";");
		}
	}
	if (!mPanic && !Is(";")) {
		s->expr = mExpr.condition(ParseExpression());
	}
	if (!mPanic) {
		Expect(";");
	}
	if (!mPanic && !Is(")")) {
		s->step = mExpr.value(ParseExpression());
	}
	if (!mPanic) {
		Expect(")");
	}
	s->body = ParseBody(true);
	if (block != nullptr) {
		CloseScope();
		block->children.push_back(s);
		return (block);
	}
	return (s);
}
//--------------------------------------------------------------------------------------------------
// ParseSwitch
// Desc		: switch を読む
// Param	: なし
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseSwitch()
{
	STMT *s = NewStmt(CSTMT_SWITCH);
	Advance();
	s->expr = ParseCondition();
	if ((s->expr->op != CNODE_ERROR) && !isInteger(s->expr->type)) {
		Mark(s->line);
		Error((s->expr->type->kind == CTYPE_FLOAT) ? CERR_FLOAT : CERR_OPERAND);
		MarkHere();
	}
	mSwitches.push_back(s);
	s->body = ParseBody(false);
	mSwitches.pop_back();
	return (s);
}
//--------------------------------------------------------------------------------------------------
// ParseCase
// Desc		: case と default を読む
// Param	: default なら true
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseCase(bool isDefault)
{
	STMT *s = NewStmt(isDefault ? CSTMT_DEFAULT : CSTMT_CASE);
	STMT *owner = mSwitches.empty() ? nullptr : mSwitches.back();
	s32 value = 0;
	bool ok = true;
	Advance();
	if (!isDefault) {
		ok = ParseConstant(&value, CERR_CONST_EXPR);
		s->value = (u32)value;
	}
	Mark(s->line);
	if (owner == nullptr) {
		Error(isDefault ? CERR_DEFAULT : CERR_CASE);
	}
	else if (ok) {
		for (size_t i = 0; i < owner->cases.size(); i++) {
			const STMT *c = owner->cases[i];
			if ((c->kind == s->kind) && (c->value == s->value)) {
				std::string text = std::to_string(value);
				Error(isDefault ? CERR_MULTI_DEFAULT : CERR_DUPLICATE_CASE, isDefault ? nullptr : &text);
				break;
			}
		}
		owner->cases.push_back(s);
	}
	MarkHere();
	if (!mPanic) {
		Expect(":");
	}
	s->body = mPanic ? NewStmt(CSTMT_EMPTY) : ParseStatement();
	return (s);
}
//--------------------------------------------------------------------------------------------------
// ParseReturn
// Desc		: return を読む
// Param	: なし
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseReturn()
{
	STMT *s = NewStmt(CSTMT_RETURN);
	const CTYPE *result = mFunction->symbol->type->base;
	Advance();
	if (Is(";")) {
		Mark(s->line);
		if (result->kind != CTYPE_VOID) {
			mMessages->warning(CWARN_RETURN, &mFunction->symbol->name);
		}
		MarkHere();
		Advance();
		return (s);
	}
	NODE *x = ParseExpression();
	if (mPanic) {
		return (s);
	}
	Mark(s->line);
	if (result->kind == CTYPE_VOID) {
		Error(CERR_VOID_FUNCTION, &mFunction->symbol->name);
	}
	else {
		s->expr = mExpr.convert(result, x, CCONV_ASSIGN);
	}
	MarkHere();
	Expect(";");
	return (s);
}
//--------------------------------------------------------------------------------------------------
// FindLabel
// Desc		: ラベルを探す。なければ、まだ定義していないものとして作る
// Param	: 名前
// Return	: ラベル
//--------------------------------------------------------------------------------------------------
Parser::LABEL *Parser::FindLabel(const std::string *name)
{
	if (mLabels.count(*name) == 0) {
		LABEL label = { false, false, Token()->line };
		mLabels[*name] = label;
	}
	return (&mLabels[*name]);
}
//--------------------------------------------------------------------------------------------------
// ParseLabel
// Desc		: ラベルを読む
// Param	: なし
// Return	: 文
//--------------------------------------------------------------------------------------------------
STMT *Parser::ParseLabel()
{
	STMT *s = NewStmt(CSTMT_LABEL);
	s->text = Token()->text;
	LABEL *label = FindLabel(&s->text);
	if (label->defined) {
		Error(CERR_REDECLARED, &s->text);
	}
	label->defined = true;
	label->line = Token()->line;
	Advance();
	Advance();
	s->body = ParseStatement();
	return (s);
}

//--------------------------------------------------------------------------------------------------
// HasBreak
// Desc		: 文の中に、この文の外に出る break があるか
// Param	: 文
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool HasBreak(const STMT *s)
{
	if (s == nullptr) {
		return (false);
	}
	switch (s->kind) {
	case CSTMT_BREAK:
		return (true);
	case CSTMT_WHILE:
	case CSTMT_DO:
	case CSTMT_FOR:
	case CSTMT_SWITCH:
		return (false);
	default:
		break;
	}
	for (size_t i = 0; i < s->children.size(); i++) {
		if (HasBreak(s->children[i])) {
			return (true);
		}
	}
	return (HasBreak(s->body) || HasBreak(s->elseBody));
}
//--------------------------------------------------------------------------------------------------
// IsAlways
// Desc		: いつも成り立つ条件か
// Param	: 条件。なければ nullptr（いつも成り立つ）
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsAlways(const NODE *x)
{
	return ((x == nullptr) || ((x->op == CNODE_INT) && (x->value != 0)));
}
//--------------------------------------------------------------------------------------------------
// CanFinish
// Desc		: 文の終わりまで来ることがあるか。goto の先は調べないので、だいたいの判断
// Param	: 文
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool Parser::CanFinish(const STMT *s) const
{
	switch (s->kind) {
	case CSTMT_BLOCK: {
		bool reach = true;
		for (size_t i = 0; i < s->children.size(); i++) {
			const STMT *c = s->children[i];
			// 来ないところでも、ラベルや case からは、また始まる 
			if (reach || (c->kind == CSTMT_LABEL) || (c->kind == CSTMT_CASE) || (c->kind == CSTMT_DEFAULT)) {
				reach = CanFinish(c);
			}
		}
		return (reach);
	}
	case CSTMT_IF:
		return ((s->elseBody == nullptr) || CanFinish(s->body) || CanFinish(s->elseBody));
	case CSTMT_WHILE:
	case CSTMT_FOR:
		return (!IsAlways(s->expr) || HasBreak(s->body));
	case CSTMT_DO:
		return (!(s->expr != nullptr && IsAlways(s->expr)) || HasBreak(s->body));
	case CSTMT_SWITCH:
		for (size_t i = 0; i < s->cases.size(); i++) {
			if (s->cases[i]->kind == CSTMT_DEFAULT) {
				return (HasBreak(s->body) || CanFinish(s->body));
			}
		}
		return (true);
	case CSTMT_CASE:
	case CSTMT_DEFAULT:
	case CSTMT_LABEL:
		return (CanFinish(s->body));
	case CSTMT_RETURN:
	case CSTMT_GOTO:
	case CSTMT_BREAK:
	case CSTMT_CONTINUE:
		return (false);
	default:
		// #asm の中で、戻り値を入れていることもある。それは分からないので、来ることにする 
		return (true);
	}
}

}	// c
}	// c62dev
