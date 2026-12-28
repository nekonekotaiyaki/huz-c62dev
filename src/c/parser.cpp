//--------------------------------------------------------------------------------------------------
// File		: parser.cpp
// Desc		: huzc の構文解析。トークンと、名前と、#pragma
//--------------------------------------------------------------------------------------------------
#include "parser.h"
#include <ctype.h>
#include <stdlib.h>

namespace c62dev {
namespace c {

#define	CPARSER_DEPTH_MAX	(500)		// 式、文、宣言の入れ子の上限

// レジスタの名前。番号は、並びの順
const char *const Registers[32] = {
	"zero",	"at",	"hsp",	"sp",	"gp",	"tp",	"ra0",	"ra1",	"ra2",	"ra3",
	"rg0",	"rg1",	"rg2",	"rg3",	"rg4",	"rg5",	"rg6",	"rg7",	"rg8",	"rg9",
	"rs0",	"rs1",	"rs2",	"rs3",	"rs4",	"rs5",	"rs6",	"rs7",	"rs8",	"rs9",	"ut",	"link",
};

// システムレジスタの名前と番号
static const struct {
	const char	*name;
	int			number;
} SystemRegisters[] = {
	{ "_EIPC", 0 },	{ "_EIPSW", 1 },	{ "_FEPC", 2 },	{ "_FEPSW", 3 },	{ "_ECR", 4 },
	{ "_PSW", 5 },	{ "_PIR", 6 },		{ "_TKCW", 7 },	{ "_CHCW", 24 },	{ "_ADTRE", 25 },
};

static const char *const Builtins[] = {
	"__INPORTB", "__INPORTH", "__INPORTW", "__OUTPORTB", "__OUTPORTH", "__OUTPORTW",
};

//--------------------------------------------------------------------------------------------------
// initConfig
// Desc		: 設定を、何も指定しないときの値にする
// Param	: 設定
// Return	: なし
//--------------------------------------------------------------------------------------------------
void initConfig(CCONFIG *config)
{
	config->unsignedChar = false;
	config->nearDefault = false;
	config->mergeStrings = false;
	config->optimize = COPT_COMMON | COPT_VARIABLE;
}
//--------------------------------------------------------------------------------------------------
// findRegister
// Desc		: レジスタの名前から、番号を探す
// Param	: 名前（小文字）
// Return	: 番号。なければ CREG_NONE
//--------------------------------------------------------------------------------------------------
int findRegister(const std::string *name)
{
	for (int i = 0; i < 32; i++) {
		if (*name == Registers[i]) {
			return (i);
		}
	}
	if ((name->size() < 2) || (name->size() > 3) || ((*name)[0] != 'r') || (((*name)[1] == '0') && (name->size() > 2))) {
		return (CREG_NONE);
	}
	int number = 0;
	for (size_t i = 1; i < name->size(); i++) {
		if (isdigit((u8)(*name)[i]) == 0) {
			return (CREG_NONE);
		}
		number = number * 10 + ((*name)[i] - '0');
	}
	return ((number < 32) ? number : CREG_NONE);
}

//--------------------------------------------------------------------------------------------------
// Parser
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
Parser::Parser(UNIT *unit, MessageList *messages)
	: mUnit(unit)
	, mMessages(messages)
	, mExpr(unit, messages)
	, mConfig(nullptr)
	, mTokens(nullptr)
	, mPos(0)
	, mPanic(false)
	, mDepth(0)
	, mSerial(0)
	, mSegmentsNow(nullptr)
	, mAlign(0)
	, mOptimize(0)
	, mMaskRegs(0)
	, mFunction(nullptr)
	, mLoops(0)
	, mBreaks(0)
	, mInitSymbol(nullptr)
	, mInitConstant(false)
	, mPending(nullptr)
{
}
//--------------------------------------------------------------------------------------------------
// ~Parser
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
Parser::~Parser()
{
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 全部読む
// Param	: 文（huzcp の出力）
//			: 設定
// Return	: エラーがなければ true
//--------------------------------------------------------------------------------------------------
bool Parser::run(const std::string *source, const CCONFIG *config)
{
	std::vector<CTOKEN> tokens;
	mConfig = config;
	tokenize(source, config->unsignedChar, mMessages, &tokens, &mUnit->files);
	mTokens = &tokens;
	mPos = 0;
	mOptimize = config->optimize;
	mSegments = { "cseg", "dseg", "bseg", "gdseg", "gbseg", "zseg" };
	mUnit->segments.push_back(mSegments);
	mSegmentsNow = &mUnit->segments.back();
	OpenScope();
	AddBuiltins();
	SkipHidden();
	while (Token()->kind != CTOK_END) {
		size_t top = mPos;
		ParseExternal();
		if (mPanic) {
			Recover(false);
		}
		if (mPos == top) {
			Advance();
		}
	}
	Finish();
	CloseScope();
	mTokens = nullptr;
	return (mMessages->errorCount() == 0);
}
//--------------------------------------------------------------------------------------------------
// PeekToken
// Desc		: 先のトークンを見る。#pragma は、数えない
// Param	: いくつ先か
// Return	: トークン
//--------------------------------------------------------------------------------------------------
const CTOKEN *Parser::PeekToken(size_t ahead) const
{
	size_t pos = mPos;
	while ((ahead > 0) && ((*mTokens)[pos].kind != CTOK_END)) {
		pos++;
		ahead -= ((*mTokens)[pos].kind == CTOK_PRAGMA) ? 0 : 1;
	}
	return (&(*mTokens)[pos]);
}
//--------------------------------------------------------------------------------------------------
// Advance
// Desc		: 次のトークンに進む
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::Advance()
{
	if (Token()->kind != CTOK_END) {
		mPos++;
		SkipHidden();
	}
}
//--------------------------------------------------------------------------------------------------
// SkipHidden
// Desc		: 今の場所の #pragma を処理して、進む
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::SkipHidden()
{
	while (Token()->kind == CTOK_PRAGMA) {
		const CTOKEN *t = Token();
		mMessages->setPlace(&mUnit->files[t->file], t->line);
		Pragma(t);
		mPos++;
	}
	MarkHere();
}
//--------------------------------------------------------------------------------------------------
// IsAt
// Desc		: そのトークンが、指定した名前か記号か
// Param	: トークン
//			: 名前か記号
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool Parser::IsAt(const CTOKEN *t, const char *text) const
{
	return (((t->kind == CTOK_NAME) || (t->kind == CTOK_PUNCT)) && (t->text == text));
}
//--------------------------------------------------------------------------------------------------
// Is
// Desc		: 今のトークンが、指定した名前か記号か
// Param	: 名前か記号
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool Parser::Is(const char *text) const
{
	return (IsAt(Token(), text));
}
//--------------------------------------------------------------------------------------------------
// Accept
// Desc		: 今のトークンが、指定したものなら、進む
// Param	: 名前か記号
// Return	: 進んだら true
//--------------------------------------------------------------------------------------------------
bool Parser::Accept(const char *text)
{
	if (!Is(text)) {
		return (false);
	}
	Advance();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Expect
// Desc		: 今のトークンは、指定したもののはず。違えばエラーを出す
// Param	: 名前か記号
// Return	: 正しければ true
//--------------------------------------------------------------------------------------------------
bool Parser::Expect(const char *text)
{
	if (Accept(text)) {
		return (true);
	}
	SyntaxError();
	return (false);
}
//--------------------------------------------------------------------------------------------------
// Mark
// Desc		: エラーの場所を、その行にする
// Param	: 行番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::Mark(u32 line)
{
	mMessages->setPlace(&mUnit->files[Token()->file], line);
	mExpr.setLine(line);
}
//--------------------------------------------------------------------------------------------------
// MarkHere
// Desc		: エラーの場所を、今のトークンにする
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::MarkHere()
{
	Mark(Token()->line);
}
//--------------------------------------------------------------------------------------------------
// Error
// Desc		: エラーを出す
// Param	: 番号
//			: 名前。なければ nullptr
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::Error(CErrorNumber number, const std::string *name)
{
	mMessages->error(number, name);
}
//--------------------------------------------------------------------------------------------------
// SyntaxError
// Desc		: 文法のエラーを出す。次の文に進むまでは、1回だけ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::SyntaxError()
{
	if (mPanic) {
		return;
	}
	mPanic = true;
	MarkHere();
	if (Token()->kind == CTOK_END) {
		Error(CERR_END_OF_FILE);
		return;
	}
	std::string text = "string";
	if (Token()->kind == CTOK_ASM) {
		text = "#asm";
	}
	else if (Token()->kind != CTOK_STRING) {
		text = Token()->text.empty() ? "character" : Token()->text;
	}
	Error(CERR_SYNTAX, &text);
}
//--------------------------------------------------------------------------------------------------
// Recover
// Desc		: 文法のエラーのあと、次の文のはじまりまで進む
// Param	: ブロックの終わりの } で止まるなら true
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::Recover(bool toBlockEnd)
{
	u32 depth = 0;
	while (Token()->kind != CTOK_END) {
		if (Is("{")) {
			depth++;
		}
		else if (Is("}")) {
			if (depth == 0) {
				if (!toBlockEnd) {
					Advance();
				}
				break;
			}
			depth--;
			if (depth == 0) {
				Advance();
				Accept(";");
				break;
			}
		}
		else if (Is(";") && (depth == 0)) {
			Advance();
			break;
		}
		Advance();
	}
	mPanic = false;
}
//--------------------------------------------------------------------------------------------------
// Enter
// Desc		: 入れ子に1つ入る。戻るときに Leave を呼ぶ
// Param	: なし
// Return	: 深すぎなければ true。false のときも、Leave を呼ぶ
//--------------------------------------------------------------------------------------------------
bool Parser::Enter()
{
	mDepth++;
	if (mDepth <= CPARSER_DEPTH_MAX) {
		return (true);
	}
	if (!mPanic) {
		Error(CERR_TOO_DEEP);
		mPanic = true;
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// TakeName
// Desc		: 名前（予約語でないもの）を読む
// Param	: 格納先
// Return	: 名前なら true
//--------------------------------------------------------------------------------------------------
bool Parser::TakeName(std::string *name)
{
	static const char *const Keywords[] = {
		"auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else", "enum", "extern", "far", "float", "for", "goto", "if",
		"int", "interrupt", "long", "near", "register", "regmsk", "regsave", "return", "short", "signed", "sizeof", "static", "struct", "switch", "typedef",
		"union", "unsigned", "void", "volatile", "while", "zero",
	};
	if (Token()->kind != CTOK_NAME) {
		return (false);
	}
	for (size_t i = 0; i < sizeof(Keywords) / sizeof(Keywords[0]); i++) {
		if (Token()->text == Keywords[i]) {
			return (false);
		}
	}
	*name = Token()->text;
	Advance();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// NewSymbol
// Desc		: 名前を1つ作る。まだ、どこからも見えない
// Param	: 名前
//			: 種類
//			: 型
// Return	: 作ったもの
//--------------------------------------------------------------------------------------------------
SYMBOL *Parser::NewSymbol(const std::string *name, CSymbolKind kind, const CTYPE *type)
{
	SYMBOL s;
	s.name = *name;
	s.kind = kind;
	s.storage = CSTORE_NONE;
	s.type = type;
	s.area = CAREA_NORMAL;
	s.reg = CREG_NONE;
	s.value = 0;
	s.global = false;
	s.defined = false;
	s.tentative = false;
	s.param = false;
	s.interrupt = false;
	s.implicit = false;
	s.addressTaken = false;
	s.used = false;
	s.serial = 0;
	s.line = Token()->line;
	s.file = Token()->file;
	s.segments = mSegmentsNow;
	mUnit->symbols.push_back(s);
	return (&mUnit->symbols.back());
}
//--------------------------------------------------------------------------------------------------
// Find
// Desc		: 今の場所から見える名前を探す
// Param	: 名前
// Return	: 見つけたもの。なければ nullptr
//--------------------------------------------------------------------------------------------------
SYMBOL *Parser::Find(const std::string *name) const
{
	for (size_t i = mScopes.size(); i > 0; i--) {
		std::map<std::string, SYMBOL *>::const_iterator it = mScopes[i - 1].names.find(*name);
		if (it != mScopes[i - 1].names.end()) {
			return (it->second);
		}
	}
	return (nullptr);
}
//--------------------------------------------------------------------------------------------------
// FindLocal
// Desc		: 今のブロックの中だけで、名前を探す
// Param	: 名前
// Return	: 見つけたもの。なければ nullptr
//--------------------------------------------------------------------------------------------------
SYMBOL *Parser::FindLocal(const std::string *name) const
{
	std::map<std::string, SYMBOL *>::const_iterator it = mScopes.back().names.find(*name);
	return ((it == mScopes.back().names.end()) ? nullptr : it->second);
}
//--------------------------------------------------------------------------------------------------
// OpenScope
// Desc		: ブロックに入る
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::OpenScope()
{
	SCOPE s;
	s.usedRegs = 0;
	mScopes.push_back(s);
}
//--------------------------------------------------------------------------------------------------
// CloseScope
// Desc		: ブロックから出る
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::CloseScope()
{
	mScopes.pop_back();
}
//--------------------------------------------------------------------------------------------------
// AddBuiltins
// Desc		: はじめから使える名前を入れる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::AddBuiltins()
{
	const CTYPE *intType = mUnit->types.basic(CTYPE_INT);
	std::vector<const CTYPE *> none;
	for (int i = 0; i < 64; i++) {
		// _RG0 の形と、_R10 の形 
		std::string name = std::string("_") + ((i < 32) ? std::string(Registers[i]) : ("r" + std::to_string(i - 32)));
		for (size_t k = 0; k < name.size(); k++) {
			name[k] = (char)toupper((u8)name[k]);
		}
		SYMBOL *s = NewSymbol(&name, CSYM_VARIABLE, intType);
		s->storage = CSTORE_REGISTER;
		s->reg = i % 32;
		mScopes[0].names[name] = s;
	}
	for (size_t i = 0; i < sizeof(SystemRegisters) / sizeof(SystemRegisters[0]); i++) {
		std::string name = SystemRegisters[i].name;
		SYMBOL *s = NewSymbol(&name, CSYM_VARIABLE, intType);
		s->storage = CSTORE_REGISTER;
		s->reg = CREG_SYSTEM + SystemRegisters[i].number;
		mScopes[0].names[name] = s;
	}
	for (int i = 0; i < (int)(sizeof(Builtins) / sizeof(Builtins[0])); i++) {
		static const CTypeKind Results[] = { CTYPE_UCHAR, CTYPE_USHORT, CTYPE_UINT, CTYPE_VOID, CTYPE_VOID, CTYPE_VOID };
		std::string name = Builtins[i];
		SYMBOL *s = NewSymbol(&name, CSYM_BUILTIN, mUnit->types.function(mUnit->types.basic(Results[i]), &none, false, true));
		s->value = i;
		mScopes[0].names[name] = s;
	}
}
//--------------------------------------------------------------------------------------------------
// SplitWords
// Desc		: #pragma の後ろを、名前と、-x と、記号に分ける
// Param	: 文字
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SplitWords(const std::string *text, std::vector<std::string> *words)
{
	size_t i = 0;
	while (i < text->size()) {
		char c = (*text)[i];
		size_t top = i;
		i++;
		if ((c == ' ') || (c == '\t')) {
			continue;
		}
		if ((isalnum((u8)c) != 0) || (c == '_') || (c == '-')) {
			while ((i < text->size()) && ((isalnum((u8)(*text)[i]) != 0) || ((*text)[i] == '_'))) {
				i++;
			}
		}
		words->push_back(text->substr(top, i - top));
	}
}
//--------------------------------------------------------------------------------------------------
// PragmaSegment
// Desc		: #pragma seg と #pragma defseg
// Param	: 分けたもの
//			: defseg なら true
// Return	: 正しい形なら true
//--------------------------------------------------------------------------------------------------
bool Parser::PragmaSegment(const std::vector<std::string> *words, bool define)
{
	static const char Kinds[] = "CDBdbZ";
	static const char *const Defaults[] = { "cseg", "dseg", "bseg", "gdseg", "gbseg", "zseg" };
	std::string *const slots[] = { &mSegments.code, &mSegments.data, &mSegments.bss, &mSegments.nearData, &mSegments.nearBss, &mSegments.zero };
	const std::string *name = &(*words)[define ? 4 : 2];
	if ((isalpha((u8)(*name)[0]) == 0) && ((*name)[0] != '_')) {
		return (false);
	}
	int found = -1;
	for (int i = 0; i < 6; i++) {
		if (*name == Defaults[i]) {
			found = i;
		}
	}
	for (size_t i = 0; i < mUnit->segdefs.size(); i++) {
		if (mUnit->segdefs[i].name == *name) {
			for (int k = 0; k < 6; k++) {
				found = (mUnit->segdefs[i].kind == Kinds[k]) ? k : found;
			}
		}
	}
	if (define) {
		const std::string *kind = &(*words)[2];
		bool known = false;
		for (int i = 0; i < 6; i++) {
			known = known || ((kind->size() == 2) && ((*kind)[0] == '-') && ((*kind)[1] == Kinds[i]));
		}
		if (!known) {
			return (false);
		}
		if (found >= 0) {
			Error(CERR_SEGMENT, name);
			return (true);
		}
		CSEGDEF d = { (*kind)[1], *name };
		mUnit->segdefs.push_back(d);
		return (true);
	}
	if (found < 0) {
		Error(CERR_NO_SEGMENT, name);
		return (true);
	}
	*slots[found] = *name;
	mUnit->segments.push_back(mSegments);
	mSegmentsNow = &mUnit->segments.back();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Pragma
// Desc		: #pragma を処理する
// Param	: トークン
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::Pragma(const CTOKEN *t)
{
	std::vector<std::string> words;
	SplitWords(&t->text, &words);
	if (words.empty() || ((words[0] != "seg") && (words[0] != "defseg") && (words[0] != "align") && (words[0] != "optimize"))) {
		mMessages->warning(CWARN_PRAGMA, words.empty() ? nullptr : &words[0]);
		return;
	}
	size_t count = words.size();
	bool ok = (count >= 4) && (words[1] == "(") && (words[count - 1] == ")");
	if (words[0] == "seg") {
		ok = ok && (count == 4) && PragmaSegment(&words, false);
	}
	else if (words[0] == "defseg") {
		ok = ok && (count == 6) && (words[3] == ",") && PragmaSegment(&words, true);
	}
	else if (words[0] == "align") {
		char *end = nullptr;
		unsigned long value = ok ? strtoul(words[2].c_str(), &end, 0) : 0;
		// アセンブラの align に渡すので、2 のべき乗でなければならない 
		ok = ok && (count == 4) && (*end == 0) && (value != 0) && (value <= 0x10000) && ((value & (value - 1)) == 0);
		mAlign = ok ? (u32)value : mAlign;
	}
	else {
		static const char Items[] = "cdprsv";
		ok = ok && (count == 5) && ((words[2] == "on") || (words[2] == "off")) && (words[3].size() == 2) && (words[3][0] == '-');
		bool known = false;
		for (u32 i = 0; ok && (i < 6); i++) {
			if (words[3][1] == Items[i]) {
				known = true;
				mOptimize = (words[2] == "on") ? (mOptimize | (1u << i)) : (mOptimize & ~(1u << i));
			}
		}
		ok = ok && known;
	}
	if (!ok) {
		Error(CERR_PRAGMA, &words[0]);
	}
}

}	// c
}	// c62dev
