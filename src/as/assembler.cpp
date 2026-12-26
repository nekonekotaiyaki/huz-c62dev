//--------------------------------------------------------------------------------------------------
// File		: assembler.cpp
// Desc		: アセンブラの本体
//			: パス1で、ラベルの位置とシンボルの値を決める。パス2で、バイト列とリロケーションを作る。
//			: 1つの命令のバイト数は、オペランドの値で変わらない（命令の展開を入れるまでは）
//--------------------------------------------------------------------------------------------------
#include "assembler.h"
#include <algorithm>
#include "lib/sjis/sjisenc.h"

using namespace c62dev::hufile;

#define	AS_SEGMENT_ALIGN	(4)			// セグメントの大きさの単位
#define	AS_ALIGN_MAX		(1024)
#define	AS_CTRL_Z			'\x1A'

// DirSymbols の arg 
#define	ASDECL_GLOBL		(0)			// 定義があれば公開、なければ外部
#define	ASDECL_PUBLIC		(1)
#define	ASDECL_EXTERN		(2)

namespace c62dev {
namespace as {

const Assembler::DIRECTIVE Assembler::Directives[] = {
	{ "seg",		&Assembler::DirSeg,			0 },
	{ "defseg",		&Assembler::DirDefseg,		0 },
	{ "text",		&Assembler::DirClass,		HUSEG_FLAG_TEXT },
	{ "data",		&Assembler::DirClass,		HUSEG_FLAG_DATA },
	{ "bss",		&Assembler::DirClass,		HUSEG_FLAG_BSS },
	{ "align",		&Assembler::DirAlign,		0 },
	{ "globl",		&Assembler::DirSymbols,		ASDECL_GLOBL },
	{ "public",		&Assembler::DirSymbols,		ASDECL_PUBLIC },
	{ "entry",		&Assembler::DirSymbols,		ASDECL_PUBLIC },
	{ "extrn",		&Assembler::DirSymbols,		ASDECL_EXTERN },
	{ "extern",		&Assembler::DirSymbols,		ASDECL_EXTERN },
	{ "allpub",		&Assembler::DirAllpub,		0 },
	{ "db",			&Assembler::DirData,		1 },
	{ "byte",		&Assembler::DirData,		1 },
	{ "dh",			&Assembler::DirData,		2 },
	{ "hword",		&Assembler::DirData,		2 },
	{ "dw",			&Assembler::DirData,		4 },
	{ "word",		&Assembler::DirData,		4 },
	{ "ds",			&Assembler::DirSpace,		0 },
	{ "space",		&Assembler::DirSpace,		0 },
	{ "str",		&Assembler::DirString,		0 },
	{ "ascii",		&Assembler::DirString,		0 },
	{ "strz",		&Assembler::DirString,		1 },
	{ "lcomm",		&Assembler::DirLcomm,		0 },
	{ "file",		&Assembler::DirFile,		0 },
	{ "fail",		&Assembler::DirFail,		0 },
	{ "end",		&Assembler::DirEnd,			0 },
	{ "line",		&Assembler::DirIgnore,		0 },
	{ "ln",			&Assembler::DirIgnore,		0 },
	{ "sline",		&Assembler::DirIgnore,		0 },
	{ "bgnf",		&Assembler::DirIgnore,		0 },
	{ "endf",		&Assembler::DirIgnore,		0 },
	{ "bgnb",		&Assembler::DirIgnore,		0 },
	{ "endb",		&Assembler::DirIgnore,		0 },
	{ "dbdef",		&Assembler::DirIgnore,		0 },
	// FXAS.TXT にあるが、まだ対応していないもの 
	{ "comm",		&Assembler::DirUnsupported,	0 },
	{ "nextern",	&Assembler::DirUnsupported,	0 },
	{ "nextrn",		&Assembler::DirUnsupported,	0 },
	{ "zextern",	&Assembler::DirUnsupported,	0 },
	{ "zextrn",		&Assembler::DirUnsupported,	0 },
	{ "defs",		&Assembler::DirUnsupported,	0 },
	{ "struct",		&Assembler::DirUnsupported,	0 },
	{ "ends",		&Assembler::DirUnsupported,	0 },
	{ "macro",		&Assembler::DirUnsupported,	0 },
	{ "endm",		&Assembler::DirUnsupported,	0 },
	{ "local",		&Assembler::DirUnsupported,	0 },
	{ "exitm",		&Assembler::DirUnsupported,	0 },
	{ "rept",		&Assembler::DirUnsupported,	0 },
	{ "include",	&Assembler::DirUnsupported,	0 },
	{ "binclude",	&Assembler::DirUnsupported,	0 },
	{ "binload",	&Assembler::DirUnsupported,	0 },
	{ "if",			&Assembler::DirUnsupported,	0 },
	{ "iff",		&Assembler::DirUnsupported,	0 },
	{ "ifdef",		&Assembler::DirUnsupported,	0 },
	{ "ifndef",		&Assembler::DirUnsupported,	0 },
	{ "ifdif",		&Assembler::DirUnsupported,	0 },
	{ "ifidn",		&Assembler::DirUnsupported,	0 },
	{ "ifb",		&Assembler::DirUnsupported,	0 },
	{ "ifnb",		&Assembler::DirUnsupported,	0 },
	{ "ifcon",		&Assembler::DirUnsupported,	0 },
	{ "else",		&Assembler::DirUnsupported,	0 },
	{ "elseif",		&Assembler::DirUnsupported,	0 },
	{ "endif",		&Assembler::DirUnsupported,	0 },
	{ "list",		&Assembler::DirUnsupported,	0 },
	{ "nlist",		&Assembler::DirUnsupported,	0 },
	{ "lall",		&Assembler::DirUnsupported,	0 },
	{ "sall",		&Assembler::DirUnsupported,	0 },
	{ nullptr,		nullptr,					0 }
};

//--------------------------------------------------------------------------------------------------
// AlignSize
// Desc		: セグメントの大きさを、.o に書く大きさ（4の倍数）にする
// Param	: 大きさ
// Return	: 切り上げた大きさ
//--------------------------------------------------------------------------------------------------
static u32 AlignSize(u32 size)
{
	return ((size + AS_SEGMENT_ALIGN - 1) & ~(u32)(AS_SEGMENT_ALIGN - 1));
}
//--------------------------------------------------------------------------------------------------
// Assembler
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
Assembler::Assembler()
{
	mSeg = 0;
	mPass = 0;
	mLine = 0;
	mUndecided = false;
	mFixed = false;
	mEnd = false;
	mAllPublic = false;
	mUndefExtern = false;
	mNoEscape = false;
}
//--------------------------------------------------------------------------------------------------
// ~Assembler
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
Assembler::~Assembler()
{
}
//--------------------------------------------------------------------------------------------------
// assemble
// Desc		: アセンブルする
// Param	: ソース（UTF-8）
//			: 設定
//			: 出力先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::assemble(const std::string *source, const ASCONFIG *config, HUFILE *out)
{
	mSymbols.clear();
	mErrors.clear();
	mExterns.clear();
	mAllPublic = false;
	mUndefExtern = config->undefExtern;
	mNoEscape = config->noEscape;

	// 行に分ける。CR と、Ctrl-Z から後ろは捨てる 
	std::vector<std::string> lines(1);
	for (size_t i = 0; (i < source->size()) && ((*source)[i] != AS_CTRL_Z); i++) {
		char c = (*source)[i];
		if (c == '\n') {
			lines.push_back(std::string());
		}
		else if (c != '\r') {
			lines.back().push_back(c);
		}
	}

	// UTF-8 の BOM は読み飛ばす 
	if (lines[0].compare(0, 3, "\xEF\xBB\xBF") == 0) {
		lines[0].erase(0, 3);
	}

	RunPass(&lines, 1);
	RunPass(&lines, 2);
	if (mErrors.empty()) {
		CheckOverlap();
	}
	std::stable_sort(mErrors.begin(), mErrors.end(), [](const ASERROR &a, const ASERROR &b) {
		return (a.line < b.line);
	});
	if (!mErrors.empty()) {
		return (false);
	}
	MakeFile(config, out);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ResetSegments
// Desc		: 標準のセグメントだけにする
// Param	: なし 
// Return	: なし 
//--------------------------------------------------------------------------------------------------
void Assembler::ResetSegments()
{
	static const struct {
		const char	*name;
		u32			flags;
	} Standard[] = {
		{ "cseg",	HUSEG_FLAG_TEXT },
		{ "dseg",	HUSEG_FLAG_DATA },
		{ "bseg",	HUSEG_FLAG_BSS },
		{ "zseg",	HUSEG_FLAG_BSS | HUSEG_FLAG_ZERO },
		{ "gdseg",	HUSEG_FLAG_DATA | HUSEG_FLAG_OFFSET },
		{ "gbseg",	HUSEG_FLAG_BSS | HUSEG_FLAG_OFFSET },
	};
	mSegments.clear();
	for (size_t i = 0; i < sizeof(Standard) / sizeof(Standard[0]); i++) {
		std::string name = Standard[i].name;
		AddSegment(&name, Standard[i].flags);
	}
	mSeg = 0;
}
//--------------------------------------------------------------------------------------------------
// RunPass
// Desc		: 全部の行を1回処理する
// Param	: 行
//			: パスの番号
//--------------------------------------------------------------------------------------------------
void Assembler::RunPass(const std::vector<std::string> *lines, u32 pass)
{
	mPass = pass;
	mEnd = false;
	mFiles.clear();
	mSymbols.beginPass();
	ResetSegments();
	for (size_t i = 0; (i < lines->size()) && !mEnd; i++) {
		mLine = (u32)(i + 1);
		mUndecided = false;
		mFixed = false;
		mError.clear();
		if (ProcessLine(&(*lines)[i])) {
			continue;
		}
		// パス1では、後ろにあるシンボルのせいで決まらないことがある。パス2でも出るので、ここでは記録しない 
		if ((pass == 2) || mFixed) {
			AddError(&(*lines)[i]);
		}
	}
}
//--------------------------------------------------------------------------------------------------
// AddError
// Desc		: 今の行のエラーを記録する（1行に1つ）
// Param	: 行
// Return	: なし 
//--------------------------------------------------------------------------------------------------
void Assembler::AddError(const std::string *line)
{
	for (size_t i = 0; i < mErrors.size(); i++) {
		if (mErrors[i].line == mLine) {
			return;
		}
	}
	ASERROR e;
	e.line = mLine;
	e.message = mError;
	e.source = *line;
	mErrors.push_back(e);
}
//--------------------------------------------------------------------------------------------------
// Fail
// Desc		: エラーの理由を入れる
// Param	: 理由
// Return	: false
//--------------------------------------------------------------------------------------------------
bool Assembler::Fail(const char *msg)
{
	mError = msg;
	return (false);
}
//--------------------------------------------------------------------------------------------------
// ProcessLine
// Desc		: 1行を処理する
// Param	: 行
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ProcessLine(const std::string *line)
{
	if (line->empty() || ((*line)[0] == '#')) {
		return (true);
	}
	if (!sjis::isUtf8(line)) {
		mFixed = true;
		return (Fail("source is not UTF-8"));
	}
	ASCURSOR cur;
	cur.text = line;
	cur.pos = 0;
	cur.noEscape = mNoEscape;
	cur.lookup = LookupThunk;
	cur.user = this;

	// ラベル。2桁目以降なら、: が付いているものだけ 
	bool top = (((*line)[0] != ' ') && ((*line)[0] != '\t'));
	std::string label;
	bool hasLabel = false;
	size_t start = cur.pos;
	if (readName(&cur, &label)) {
		bool colon = acceptChar(&cur, ':');
		bool global = colon && (cur.pos < line->size()) && ((*line)[cur.pos] == ':');
		if (global) {
			cur.pos++;
		}
		hasLabel = colon || top;
		if (!hasLabel) {
			cur.pos = start;
		}

		// シンボルの定義（名前 .equ 式）なら、ラベルではない 
		if (hasLabel) {
			size_t next = cur.pos;
			AsSymbolKind kind = ASSYM_NONE;
			if (acceptChar(&cur, '=')) {
				kind = ASSYM_SET;
			}
			else {
				std::string word;
				acceptChar(&cur, '.');
				if (readName(&cur, &word)) {
					word = toLower(word);
					kind = (word == "equ") ? ASSYM_EQU : ((word == "set") ? ASSYM_SET : ASSYM_NONE);
				}
			}
			if (kind != ASSYM_NONE) {
				mFixed = true;
				return (!global ? DefineSymbol(&cur, &label, kind) : Fail("illegal operand"));
			}
			cur.pos = next;
			if (!DefineLabel(&label, global)) {
				mFixed = true;
				return (false);
			}
		}
	}
	cur.seg = (u8)(mSeg + 1);
	cur.offset = Current()->size;
	if (atEnd(&cur)) {
		return (true);
	}

	// 命令か疑似命令の名前（.db、ld.w など） 
	bool dot = acceptChar(&cur, '.');
	std::string name;
	size_t before = cur.pos;
	if (!readName(&cur, &name) || (dot && (cur.pos != before + name.size()))) {
		return (Fail("bad opecode"));
	}
	name = toLower(name);
	if ((cur.pos < line->size()) && ((*line)[cur.pos] == '.')) {
		std::string ext;
		cur.pos++;
		before = cur.pos;
		if (!readName(&cur, &ext) || (cur.pos != before + ext.size())) {
			return (Fail("bad opecode"));
		}
		name += "." + toLower(ext);
	}
	char next = (cur.pos < line->size()) ? (*line)[cur.pos] : 0;
	if ((next != 0) && (next != ' ') && (next != '\t') && (next != ';')) {
		return (Fail("bad opecode"));
	}
	const ASOPCODE *op = dot ? nullptr : findOpcode(&name);
	bool ok = (op != nullptr) ? Instruction(&cur, op) : ProcessStatement(&cur, &name);
	if (!ok) {
		return (false);
	}
	return (atEnd(&cur) ? true : Fail("illegal operand"));
}
//--------------------------------------------------------------------------------------------------
// ProcessStatement
// Desc		: 疑似命令を処理する
// Param	: 位置（オペランドの上）
//			: 名前（小文字、先頭の . は取ったもの）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ProcessStatement(ASCURSOR *cur, const std::string *name)
{
	for (const DIRECTIVE *d = Directives; d->name != nullptr; d++) {
		if (*name == d->name) {
			return ((this->*(d->func))(cur, d->arg));
		}
	}
	return (Fail("bad opecode"));
}

//--------------------------------------------------------------------------------------------------
// ラベルとシンボル 
//--------------------------------------------------------------------------------------------------
// DefineLabel
// Desc		: 今の位置にラベルを置く
// Param	: 名前
//			: 外部からも見えるなら true
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DefineLabel(const std::string *name, bool isPublic)
{
	std::string lower = toLower(*name);
	if ((findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(name)) {
		return (Fail("multi definition"));
	}
	Current()->used = true;
	ASSYMBOL *s = mSymbols.get(name);
	if (mPass == 1) {
		if (s->kind != ASSYM_NONE) {
			return (Fail("multi definition"));
		}
		s->kind = ASSYM_LABEL;
		s->type = ASTYPE_REL;
		s->seg = (u8)(mSeg + 1);
		s->value = Current()->size;
	}
	// @ で始まるラベルは、C コンパイラが作るローカルのラベル。公開できない 
	if ((isPublic || mAllPublic) && ((*name)[0] != '@')) {
		s->isPublic = true;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DefineSymbol
// Desc		: .equ、.set、= を処理する
// Param	: 位置（式の上）
//			: 名前
//			: 種類（ASSYM_EQU か ASSYM_SET）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DefineSymbol(ASCURSOR *cur, const std::string *name, AsSymbolKind kind)
{
	std::string lower = toLower(*name);
	if ((findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(name)) {
		return (Fail("multi definition"));
	}
	cur->seg = (u8)(mSeg + 1);
	cur->offset = Current()->size;
	ASVALUE v;
	if (!readExpr(cur, &v, &mError)) {
		return (false);
	}
	if (!atEnd(cur)) {
		return (Fail("illegal operand"));
	}
	if (mUndecided || (v.type == ASTYPE_EXT)) {
		return (Fail("expression not decide"));
	}
	if (v.isString && (v.text.size() > 4)) {
		return (Fail("string constant too long"));
	}
	ASSYMBOL *s = mSymbols.get(name);
	if ((mPass == 1) && (s->kind != ASSYM_NONE)) {
		if ((kind == ASSYM_EQU) || (s->kind != ASSYM_SET)) {
			return (Fail((kind == ASSYM_EQU) ? "multi definition" : "symbol type not match"));
		}
	}
	s->kind = kind;
	s->type = v.type;
	s->seg = (v.type == ASTYPE_REL) ? v.seg : 0;
	s->value = v.value;
	s->ready = true;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// LookupThunk, Lookup
// Desc		: 式の中のシンボルの値を調べる（ASLookupFunc）
// Param	: 名前
//			: 値の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::LookupThunk(const std::string *name, ASTERM *term, std::string *err, void *user)
{
	return (((Assembler *)user)->Lookup(name, term, err));
}
bool Assembler::Lookup(const std::string *name, ASTERM *term, std::string *err)
{
	std::string lower = toLower(*name);
	if ((findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(name)) {
		*err = "illegal operand";
		return (false);
	}
	ASSYMBOL *s = mSymbols.get(name);

	// .set の値は、書いた順に変わる。定義より前では使えない 
	if ((s->kind == ASSYM_SET) && !s->ready) {
		*err = "expression not decide";
		return (false);
	}
	if (s->kind != ASSYM_NONE) {
		term->type = s->type;
		term->seg = s->seg;
		term->value = s->value;
		return (true);
	}
	if ((mPass == 2) && !s->isExtern && !mUndefExtern) {
		*err = "undefined symbol (" + *name + ")";
		return (false);
	}
	mUndecided = true;

	// 番号は、.o に書くときに付ける。ここでは、シンボルの表の番号を入れておく 
	term->type = ASTYPE_EXT;
	term->value = (u32)(s - mSymbols.symbols()->data());
	return (true);
}
//--------------------------------------------------------------------------------------------------
// NumberExterns
// Desc		: 式の中の外部シンボルを、.o の番号（1から。初めて出たものに、次の番号を付ける）にする
// Param	: 値
//--------------------------------------------------------------------------------------------------
void Assembler::NumberExterns(ASVALUE *value)
{
	for (size_t i = 0; i < value->terms.size(); i++) {
		ASTERM *t = &value->terms[i];
		if (t->isOp || (t->type != ASTYPE_EXT)) {
			continue;
		}
		ASSYMBOL *s = &(*mSymbols.symbols())[t->value];
		if (s->externNo == 0) {
			mExterns.push_back(s->name);
			s->externNo = (u32)mExterns.size();
		}
		t->value = s->externNo;
	}
}

//--------------------------------------------------------------------------------------------------
// 命令 
//--------------------------------------------------------------------------------------------------
// TryRegister
// Desc		: レジスタの名前があれば読む
// Param	: 位置
//			: 番号の格納先
// Return	: 読んだら true。なければ、位置は変わらない
//--------------------------------------------------------------------------------------------------
bool Assembler::TryRegister(ASCURSOR *cur, u32 *reg)
{
	size_t start = cur->pos;
	std::string name;
	if (readName(cur, &name)) {
		name = toLower(name);
		int no = findRegister(&name);
		if (no >= 0) {
			*reg = (u32)no;
			return (true);
		}
	}
	cur->pos = start;
	return (false);
}
//--------------------------------------------------------------------------------------------------
// ReadRegister
// Desc		: レジスタを読む
// Param	: 位置
//			: 番号の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadRegister(ASCURSOR *cur, u32 *reg)
{
	return (TryRegister(cur, reg) ? true : Fail("illegal addressing mode"));
}
//--------------------------------------------------------------------------------------------------
// ReadSystemRegister
// Desc		: システムレジスタを読む
// Param	: 位置
//			: 番号の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadSystemRegister(ASCURSOR *cur, u32 *reg)
{
	std::string name;
	if (!readName(cur, &name)) {
		return (Fail("illegal addressing mode"));
	}
	name = toLower(name);
	int no = findSystemRegister(&name);
	if (no < 0) {
		return (Fail("illegal addressing mode"));
	}
	*reg = (u32)no;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadComma
// Desc		: オペランドの区切りを読む
// Param	: 位置
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadComma(ASCURSOR *cur)
{
	return (acceptChar(cur, ',') ? true : Fail("illegal addressing mode"));
}
//--------------------------------------------------------------------------------------------------
// ReadImmediate
// Desc		: # の付いた式を読む
// Param	: 位置
//			: 値
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadImmediate(ASCURSOR *cur, ASVALUE *value)
{
	if (!acceptChar(cur, '#')) {
		return (Fail("illegal addressing mode"));
	}
	return (readExpr(cur, value, &mError));
}
//--------------------------------------------------------------------------------------------------
// ReadMemory
// Desc		: disp(reg)、disp[reg]、(reg)、[reg] を読む。数だけなら、zero レジスタからの番地（ゼロページ）
// Param	: 位置
//			: ディスプレースメントの格納先
//			: レジスタの番号の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadMemory(ASCURSOR *cur, ASVALUE *disp, u32 *reg)
{
	*reg = 0;

	// 先頭のかっこの中がレジスタなら、ディスプレースメントは省略されている（0） 
	size_t start = cur->pos;
	for (int i = 0; i < 2; i++) {
		if (acceptChar(cur, i ? '[' : '(')) {
			if (TryRegister(cur, reg) && acceptChar(cur, i ? ']' : ')')) {
				std::string zero = "0";
				ASCURSOR z = *cur;
				z.text = &zero;
				z.pos = 0;
				return (readExpr(&z, disp, &mError));
			}
			cur->pos = start;
		}
	}
	if (acceptChar(cur, '[')) {
		return (Fail("not supported yet (macro expansion)"));
	}
	if (!readExpr(cur, disp, &mError)) {
		return (false);
	}
	for (int i = 0; i < 2; i++) {
		if (acceptChar(cur, i ? '[' : '(')) {
			// (reg+)、(-reg) などは、命令の展開 
			if (!TryRegister(cur, reg) || !acceptChar(cur, i ? ']' : ')')) {
				return (Fail("illegal addressing format"));
			}
			return (true);
		}
	}
	// ゼロページは、-$8000〜$7FFF 
	if ((disp->type != ASTYPE_ABS) || ((s32)disp->value < -32768) || ((s32)disp->value > 32767)) {
		return (Fail("illegal addressing mode"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// AddReloc
// Desc		: リンカーが書き換える場所を記録する（パス2だけ）
// Param	: 場所
//			: 書き込み方（HUREL_KIND_*）
//			: 値
//--------------------------------------------------------------------------------------------------
void Assembler::AddReloc(u32 pos, u32 kind, const ASVALUE *value)
{
	if (mPass != 2) {
		return;
	}
	RELOC r;
	r.pos = pos;
	r.kind = kind;
	r.value = *value;
	Current()->relocs.push_back(r);
}
//--------------------------------------------------------------------------------------------------
// PutField
// Desc		: 命令の中の値を決める。数でなければ、リロケーションを足す
// Param	: 書き換える場所
//			: 書き込み方（HUREL_KIND_*）
//			: 値
//			: 命令に入れる値の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutField(u32 pos, u32 kind, ASVALUE *value, u32 *field)
{
	*field = 0;
	if (value->isFloat) {
		return (Fail("illegal operand"));
	}
	if (value->isString && (value->text.size() > 4)) {
		return (Fail("string constant too long"));
	}
	if (value->type != ASTYPE_ABS) {
		AddReloc(pos, kind, value);
		return (true);
	}
	// lo( ) は、符号付き16ビットの場所にも、そのまま入れる（ld.w lo($1FFFF)(r1),r2 など） 
	const ASTERM *last = &value->terms[value->terms.size() - 1];
	bool half = last->isOp && (last->op == ASOP_LO);
	s32 v = (s32)value->value;
	switch (kind) {
	case HUREL_KIND_BYTE:
		if ((v < -128) || (v > 255)) {
			return (Fail("byte out of range"));
		}
		break;
	case HUREL_KIND_HALF:
		if ((v < -32768) || (v > 65535)) {
			return (Fail("word out of range"));
		}
		break;
	case HUREL_KIND_DISP16:
		if (!half && ((v < -32768) || (v > 32767))) {
			return (Fail("relative word out of range"));
		}
		break;
	case HUREL_KIND_IMM5:
		if ((v < 0) || (v > 31)) {
			return (Fail("immediate bit field over"));
		}
		break;
	default:
		break;
	}
	*field = value->value;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PutBranch
// Desc		: 分岐先までの差を決める。同じセグメントの中でなければ、リロケーションを足す
// Param	: 命令の位置
//			: 書き込み方（HUREL_KIND_DISP9 か HUREL_KIND_JAL26）
//			: 分岐先
//			: 命令に入れる値の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutBranch(u32 pos, u32 kind, ASVALUE *value, u32 *field)
{
	s32 limit = (kind == HUREL_KIND_DISP9) ? 0x100 : 0x2000000;
	*field = 0;
	if (value->isFloat || value->isString) {
		return (Fail("illegal operand"));
	}
	bool local = (value->type == ASTYPE_REL) && (value->seg == (mSeg + 1));
	if ((value->type == ASTYPE_EXT) || ((value->type == ASTYPE_REL) && !local)) {
		AddReloc(pos, kind, value);
		return (true);
	}
	s32 v = (s32)(local ? (value->value - pos) : value->value);
	if ((v < -limit) || (v >= limit)) {
		return (Fail("immediate bit field over"));
	}
	if ((v & 1) != 0) {
		return (Fail("illegal range value"));
	}
	if (local) {
		*field = (u32)v;
	}
	else {
		AddReloc(pos, kind, value);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Instruction
// Desc		: 機械語命令を処理する
// Param	: 位置（オペランドの上）
//			: 命令
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::Instruction(ASCURSOR *cur, const ASOPCODE *op)
{
	u32 pos = Current()->size;
	u32 code = op->code;
	u32 low = 0;			// 4バイト命令の、2つ目のハーフワード 
	u32 reg1 = 0;
	u32 reg2 = 0;
	u32 field = 0;
	ASVALUE v;
	bool ok = true;
	switch (op->form) {
	case ASFORM_NONE:
		break;
	case ASFORM_REG:
	case ASFORM_FLOAT:
		if (acceptChar(cur, '#')) {
			ok = Fail("not supported yet (macro expansion)");
			break;
		}
		ok = ReadRegister(cur, &reg1) && ReadComma(cur) && ReadRegister(cur, &reg2);
		if (op->form == ASFORM_FLOAT) {
			low = code;
			code = 0xF800;
		}
		break;
	case ASFORM_REGIMM:
	case ASFORM_REGSHIFT:
		if (TryRegister(cur, &reg1)) {
			ok = ReadComma(cur) && ReadRegister(cur, &reg2);
			break;
		}
		skipSpace(cur);
		ok = ReadImmediate(cur, &v) && ReadComma(cur) && ReadRegister(cur, &reg2);
		if (!ok) {
			break;
		}
		if (op->form == ASFORM_REGSHIFT) {
			ok = PutField(pos, HUREL_KIND_IMM5, &v, &field);
		}
		// 5ビットに収まらないものと、ラベルは、2命令以上に展開する 
		else if ((v.type != ASTYPE_ABS) || v.isFloat || ((s32)v.value < -16) || ((s32)v.value > 15)) {
			ok = Fail("not supported yet (macro expansion)");
		}
		else {
			field = v.value;
		}
		code = op->immCode;
		reg1 = field & 31;
		break;
	case ASFORM_SETF:
		ok = ReadImmediate(cur, &v) && ReadComma(cur) && ReadRegister(cur, &reg2) && PutField(pos, HUREL_KIND_IMM5, &v, &reg1);
		break;
	case ASFORM_IMM16:
	case ASFORM_IMM16S:
		ok = ReadImmediate(cur, &v) && ReadComma(cur) && ReadRegister(cur, &reg1) && ReadComma(cur) && ReadRegister(cur, &reg2)
			&& PutField(pos + 2, (op->form == ASFORM_IMM16) ? HUREL_KIND_HALF : HUREL_KIND_DISP16, &v, &low);
		break;
	case ASFORM_LOAD:
		ok = ReadMemory(cur, &v, &reg1) && ReadComma(cur) && ReadRegister(cur, &reg2) && PutField(pos + 2, HUREL_KIND_DISP16, &v, &low);
		break;
	case ASFORM_STORE:
		ok = ReadRegister(cur, &reg2) && ReadComma(cur) && ReadMemory(cur, &v, &reg1) && PutField(pos + 2, HUREL_KIND_DISP16, &v, &low);
		break;
	case ASFORM_JMP:
		ok = ReadRegister(cur, &reg1);
		break;
	case ASFORM_BRANCH:
		ok = readExpr(cur, &v, &mError) && PutBranch(pos, HUREL_KIND_DISP9, &v, &field);
		code |= field & 0x1FF;
		break;
	case ASFORM_JUMP:
		ok = readExpr(cur, &v, &mError) && PutBranch(pos, HUREL_KIND_JAL26, &v, &field);
		code |= (field >> 16) & 0x3FF;
		low = field & 0xFFFF;
		break;
	case ASFORM_TRAP:
		ok = readExpr(cur, &v, &mError) && PutField(pos, HUREL_KIND_IMM5, &v, &reg1);
		break;
	case ASFORM_LDSR:
		ok = ReadRegister(cur, &reg2) && ReadComma(cur) && ReadSystemRegister(cur, &reg1);
		break;
	case ASFORM_STSR:
		ok = ReadSystemRegister(cur, &reg1) && ReadComma(cur) && ReadRegister(cur, &reg2);
		break;
	}

	// 失敗しても、大きさは進める（後ろの行に、余分なエラーを出さない） 
	bool placed = PutData(code | (reg2 << 5) | reg1, 2);
	if (opcodeSize(op) == 4) {
		placed = PutData(low, 2) && placed;
	}
	return (ok && placed);
}

//--------------------------------------------------------------------------------------------------
// セグメントとデータ 
//--------------------------------------------------------------------------------------------------
// FindSegment
// Desc		: セグメントを探す
// Param	: 名前
// Return	: 添字。なければ -1
//--------------------------------------------------------------------------------------------------
int Assembler::FindSegment(const std::string *name) const
{
	std::string s = name->substr(0, HUFILE_SEGNAME_SIZE);
	for (size_t i = 0; i < mSegments.size(); i++) {
		if (mSegments[i].name == s) {
			return ((int)i);
		}
	}
	return (-1);
}
//--------------------------------------------------------------------------------------------------
// AddSegment
// Desc		: セグメントを足す。名前は16文字に切り詰める
// Param	: 名前
//			: フラグ（HUSEG_FLAG_*）
// Return	: 添字
//--------------------------------------------------------------------------------------------------
int Assembler::AddSegment(const std::string *name, u32 flags)
{
	SEGMENT s;
	s.name = name->substr(0, HUFILE_SEGNAME_SIZE);
	s.flags = flags;
	s.hasOrigin = false;
	s.origin = 0;
	s.used = false;
	s.size = 0;
	mSegments.push_back(s);
	return ((int)(mSegments.size() - 1));
}
//--------------------------------------------------------------------------------------------------
// PutByte
// Desc		: 1バイト置く
// Param	: 値
//--------------------------------------------------------------------------------------------------
void Assembler::PutByte(u32 v)
{
	SEGMENT *s = Current();
	s->used = true;
	s->size++;
	if ((mPass == 2) && !(s->flags & HUSEG_FLAG_BSS)) {
		s->data.push_back((u8)v);
	}
}
//--------------------------------------------------------------------------------------------------
// PutData
// Desc		: リトルエンディアンで置く
// Param	: 値
//			: バイト数
// Return	: 成功なら true。bss なら、大きさだけ進めて false
//--------------------------------------------------------------------------------------------------
bool Assembler::PutData(u32 v, u32 size)
{
	for (u32 i = 0; i < size; i++) {
		PutByte(v >> (i * 8));
	}
	return ((Current()->flags & HUSEG_FLAG_BSS) ? Fail("data in bss segment") : true);
}
//--------------------------------------------------------------------------------------------------
// PutZero
// Desc		: 同じ値を並べる
// Param	: 個数
//			: 値
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutZero(u32 count, u32 fill)
{
	SEGMENT *s = Current();
	if (count > (0xFFFFFFFFu - s->size)) {
		return (Fail("illegal range value"));
	}
	s->used = true;
	s->size += count;
	if ((mPass == 2) && !(s->flags & HUSEG_FLAG_BSS)) {
		s->data.insert(s->data.end(), count, (u8)fill);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadNumber
// Desc		: パス1で値が決まる数を読む（.ds の大きさなど）
// Param	: 位置
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadNumber(ASCURSOR *cur, u32 *value)
{
	mFixed = true;
	ASVALUE v;
	if (!readExpr(cur, &v, &mError)) {
		return (false);
	}
	if (mUndecided || (v.type != ASTYPE_ABS)) {
		return (Fail("expression not decide"));
	}
	if (v.isFloat || v.isString) {
		return (Fail("illegal operand"));
	}
	*value = v.value;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirSeg
// Desc		: .seg セグメント名
//--------------------------------------------------------------------------------------------------
bool Assembler::DirSeg(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	std::string name;
	int no = readName(cur, &name) ? FindSegment(&name) : -1;
	if (no < 0) {
		return (Fail("illegal segment name"));
	}
	mSeg = (size_t)no;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirDefseg
// Desc		: .defseg セグメント名[,"クラス[,クラス]"]
//--------------------------------------------------------------------------------------------------
bool Assembler::DirDefseg(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	std::string name;
	if (!readName(cur, &name) || (FindSegment(&name) >= 0)) {
		return (Fail("illegal segment name"));
	}
	u32 flags = HUSEG_FLAG_TEXT;
	if (acceptChar(cur, ',')) {
		static const struct {
			const char	*name;
			u32			flag;
		} Classes[] = {
			{ "text",	HUSEG_FLAG_TEXT },
			{ "data",	HUSEG_FLAG_DATA },
			{ "bss",	HUSEG_FLAG_BSS },
			{ "zero",	HUSEG_FLAG_ZERO },
			{ "offset",	HUSEG_FLAG_OFFSET },
		};
		std::string list;
		if (!readString(cur, true, &list, &mError)) {
			return (false);
		}
		ASCURSOR c = *cur;
		c.text = &list;
		c.pos = 0;
		flags = 0;
		u32 base = 0;		// text、data、bss のうち1つ 
		u32 option = 0;		// zero、offset のうち1つまで 
		do {
			std::string word;
			u32 flag = 0;
			readName(&c, &word);
			word = toLower(word);
			for (size_t i = 0; i < sizeof(Classes) / sizeof(Classes[0]); i++) {
				flag = (word == Classes[i].name) ? Classes[i].flag : flag;
			}
			if (flag == 0) {
				return (Fail("illegal operand"));
			}
			flags |= flag;
			((flag & (HUSEG_FLAG_ZERO | HUSEG_FLAG_OFFSET)) ? option : base)++;
		} while (acceptChar(&c, ','));
		if (!atEnd(&c) || (base != 1) || (option > 1)) {
			return (Fail("illegal operand"));
		}
	}
	if (mSegments.size() >= AS_SEGMENT_MAX) {
		return (Fail("too many segments"));
	}
	AddSegment(&name, flags);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirClass
// Desc		: .text、.data、.bss ["セグメント名"][,][オリジン値]
// Param	: 位置
//			: クラス（HUSEG_FLAG_TEXT など）
//--------------------------------------------------------------------------------------------------
bool Assembler::DirClass(ASCURSOR *cur, u32 arg)
{
	mFixed = true;
	size_t no = (arg == HUSEG_FLAG_TEXT) ? 0 : ((arg == HUSEG_FLAG_DATA) ? 1 : 2);		// cseg、dseg、bseg 
	bool origin = !atEnd(cur);
	if (origin && (((*cur->text)[cur->pos] == '"') || ((*cur->text)[cur->pos] == '\''))) {
		std::string name;
		if (!readString(cur, true, &name, &mError)) {
			return (false);
		}
		int found = FindSegment(&name);
		if (found < 0) {
			if (name.empty() || (mSegments.size() >= AS_SEGMENT_MAX)) {
				return (Fail("illegal segment name"));
			}
			found = AddSegment(&name, arg);
		}
		no = (size_t)found;
		if (!(mSegments[no].flags & arg)) {
			return (Fail("illegal segment name"));
		}
		origin = acceptChar(cur, ',');
	}
	mSeg = no;
	if (origin) {
		u32 v;
		if (!ReadNumber(cur, &v)) {
			return (false);
		}
		Current()->hasOrigin = true;
		Current()->origin = v;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirAlign
// Desc		: .align 式
//--------------------------------------------------------------------------------------------------
bool Assembler::DirAlign(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	u32 v;
	if (!ReadNumber(cur, &v)) {
		return (false);
	}
	if ((v < 1) || (v > AS_ALIGN_MAX)) {
		return (Fail("illegal range value"));
	}
	u32 rest = Current()->size % v;
	return ((rest == 0) ? true : PutZero(v - rest, 0));
}
//--------------------------------------------------------------------------------------------------
// DirSymbols
// Desc		: .globl、.public、.entry、.extrn、.extern シンボル[,シンボル]...
// Param	: 位置
//			: ASDECL_*
//--------------------------------------------------------------------------------------------------
bool Assembler::DirSymbols(ASCURSOR *cur, u32 arg)
{
	mFixed = true;
	do {
		std::string name;
		if (!readName(cur, &name)) {
			return (Fail("illegal operand"));
		}
		std::string lower = toLower(name);
		if ((name[0] == '@') || (findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(&name)) {
			mError = "illegal public symbol (" + name + ")";
			return (false);
		}
		ASSYMBOL *s = mSymbols.get(&name);
		if (arg != ASDECL_EXTERN) {
			s->isPublic = true;
		}
		if (arg != ASDECL_PUBLIC) {
			s->isExtern = true;
		}
	} while (acceptChar(cur, ','));
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirAllpub
// Desc		: .allpub。以降のラベルを、すべて外部から見えるようにする
//--------------------------------------------------------------------------------------------------
bool Assembler::DirAllpub(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mAllPublic = true;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirData
// Desc		: .db、.dh、.dw 式[,式]...。.db の文字列は、何文字でもよい
// Param	: 位置
//			: 1つのバイト数
//--------------------------------------------------------------------------------------------------
bool Assembler::DirData(ASCURSOR *cur, u32 arg)
{
	u32 kind = (arg == 1) ? HUREL_KIND_BYTE : ((arg == 2) ? HUREL_KIND_HALF : HUREL_KIND_WORD32);
	do {
		ASVALUE v;
		if (!readExpr(cur, &v, &mError)) {
			return (false);
		}
		bool ok;
		if ((arg == 1) && v.isString) {
			ok = true;
			for (size_t i = 0; i < v.text.size(); i++) {
				ok = PutData((u8)v.text[i], 1);
			}
		}
		else if (v.isFloat && (arg == 4)) {
			ok = PutData(v.value, 4);
		}
		else {
			u32 field;
			ok = PutField(Current()->size, kind, &v, &field);
			ok = PutData(field, arg) && ok;
		}
		if (!ok) {
			return (false);
		}
	} while (acceptChar(cur, ','));
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirSpace
// Desc		: .ds、.space 個数[,値]
//--------------------------------------------------------------------------------------------------
bool Assembler::DirSpace(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	u32 count;
	u32 fill = 0;
	if (!ReadNumber(cur, &count)) {
		return (false);
	}
	if (acceptChar(cur, ',') && !ReadNumber(cur, &fill)) {
		return (false);
	}
	if (((s32)count <= 0) || (fill > 255)) {
		return (Fail("illegal range value"));
	}
	if ((fill != 0) && (Current()->flags & HUSEG_FLAG_BSS)) {
		return (Fail("data in bss segment"));
	}
	return (PutZero(count, fill));
}
//--------------------------------------------------------------------------------------------------
// DirString
// Desc		: .str、.ascii、.strz 文字列
// Param	: 位置
//			: 1 なら、最後に 0 を足す
//--------------------------------------------------------------------------------------------------
bool Assembler::DirString(ASCURSOR *cur, u32 arg)
{
	std::string text;
	mFixed = true;
	do {
		if (!readString(cur, false, &text, &mError)) {
			return (false);
		}
		if (arg != 0) {
			text.push_back('\0');
		}
		for (size_t i = 0; i < text.size(); i++) {
			if (!PutData((u8)text[i], 1)) {
				return (false);
			}
		}
	} while (acceptChar(cur, ','));
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirLcomm
// Desc		: .lcomm シンボル,大きさ[,アライメント]。bss に領域を取って、名前を付ける
//--------------------------------------------------------------------------------------------------
bool Assembler::DirLcomm(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	std::string name;
	u32 size;
	u32 align = 1;
	if (!readName(cur, &name) || !acceptChar(cur, ',')) {
		return (Fail("illegal operand"));
	}
	if (!ReadNumber(cur, &size) || (acceptChar(cur, ',') && !ReadNumber(cur, &align))) {
		return (false);
	}
	if (((s32)size <= 0) || (align < 1) || (align > AS_ALIGN_MAX)) {
		return (Fail("illegal range value"));
	}
	if (!(Current()->flags & HUSEG_FLAG_BSS)) {
		return (Fail("not in bss segment"));
	}
	u32 rest = Current()->size % align;
	if ((rest != 0) && !PutZero(align - rest, 0)) {
		return (false);
	}
	return (DefineLabel(&name, false) && PutZero(size, 0));
}
//--------------------------------------------------------------------------------------------------
// DirFile
// Desc		: .file "ファイル名"。\ は、フォルダーの区切りとしてそのまま使う
//--------------------------------------------------------------------------------------------------
bool Assembler::DirFile(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	std::string name;
	if (!readString(cur, true, &name, &mError)) {
		return (false);
	}
	mFiles.push_back(name);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirFail
// Desc		: .fail "文字列"。エラーにする
//--------------------------------------------------------------------------------------------------
bool Assembler::DirFail(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	skipSpace(cur);
	char quote = (cur->pos < cur->text->size()) ? (*cur->text)[cur->pos] : 0;
	std::string text;
	if (!readString(cur, true, &text, &mError)) {
		return (false);
	}
	// メッセージは画面に出すので、Shift-JIS ではなく、ソースのまま（UTF-8）使う 
	size_t end = cur->text->rfind(quote, cur->pos - 1);
	size_t top = cur->text->find(quote);
	mError = cur->text->substr(top + 1, end - top - 1);
	return (false);
}
//--------------------------------------------------------------------------------------------------
// DirEnd
// Desc		: .end。ここから後ろは読まない
//--------------------------------------------------------------------------------------------------
bool Assembler::DirEnd(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mEnd = true;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirIgnore
// Desc		: ソースデバッグ用の疑似命令。読み飛ばす
//--------------------------------------------------------------------------------------------------
bool Assembler::DirIgnore(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	cur->pos = cur->text->size();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirUnsupported
// Desc		: まだ対応していない疑似命令
//--------------------------------------------------------------------------------------------------
bool Assembler::DirUnsupported(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mFixed = true;
	return (Fail("not supported yet"));
}

//--------------------------------------------------------------------------------------------------
// 出力 
//--------------------------------------------------------------------------------------------------
// CheckOverlap
// Desc		: オリジン値を付けたセグメントが、重なっていないか調べる
// Return	: 重なっていなければ true
//--------------------------------------------------------------------------------------------------
bool Assembler::CheckOverlap()
{
	for (size_t i = 0; i < mSegments.size(); i++) {
		for (size_t j = i + 1; j < mSegments.size(); j++) {
			const SEGMENT *a = &mSegments[i];
			const SEGMENT *b = &mSegments[j];
			if (!a->hasOrigin || !b->hasOrigin || (a->size == 0) || (b->size == 0)) {
				continue;
			}
			if (((u64)a->origin < ((u64)b->origin + AlignSize(b->size))) && ((u64)b->origin < ((u64)a->origin + AlignSize(a->size)))) {
				std::string none;
				mError = "segment overlap (" + a->name + ", " + b->name + ")";
				AddError(&none);
				return (false);
			}
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// MakeFile
// Desc		: .o の中身を作る
// Param	: 設定
//			: 出力先
//--------------------------------------------------------------------------------------------------
void Assembler::MakeFile(const ASCONFIG *config, HUFILE *out)
{
	hufile::init(out, HUKIND_OBJ);
	out->stamp = config->stamp;
	for (size_t i = 0; i < mSegments.size(); i++) {
		SEGMENT *s = &mSegments[i];
		if (!s->used) {
			continue;
		}
		HUSEGMENT h;
		bool bss = ((s->flags & HUSEG_FLAG_BSS) != 0);
		h.name = s->name;
		h.flags = s->flags | (s->hasOrigin ? HUSEG_FLAG_EXE : 0);
		h.address = s->origin;
		h.kind = HUSEG_KIND_MAKE(i + 1);
		h.extra = 0;
		h.size = AlignSize(s->size);
		if (!bss) {
			h.data = s->data;
			h.data.resize(h.size, 0);

			// 外部シンボルの番号は、ここで書く順に付ける 
			RelocWriter w;
			for (size_t k = 0; k < s->relocs.size(); k++) {
				NumberExterns(&s->relocs[k].value);
				w.add(s->relocs[k].pos, s->relocs[k].kind, &s->relocs[k].value);
			}
			h.cmd = w.finish();
		}
		out->segments.push_back(h);
	}

	std::vector<const ASSYMBOL *> list = mSymbols.publics();
	for (size_t i = 0; i < list.size(); i++) {
		HUSYMBOL h;
		h.name = list[i]->name;
		h.seg = 0;
		if (list[i]->value > 0xFFFF) {
			h.attr = HUSYM_ATTR_WIDE;
			h.seg = list[i]->seg;
			h.value = list[i]->value;
		}
		else {
			h.value = HUSYM_OBJ_MAKE(list[i]->seg, list[i]->value);
		}
		out->publics.push_back(h);
	}
	out->externs = mExterns;

	// .file 
	for (size_t i = 0; i < mFiles.size(); i++) {
		u32 pos = (u32)out->debugStrings.size();
		u8 entry[6] = { 0xFF, 0x02, (u8)(pos >> 24), (u8)(pos >> 16), (u8)(pos >> 8), (u8)pos };
		out->debugTable.insert(out->debugTable.end(), entry, entry + sizeof(entry));
		out->debugStrings.insert(out->debugStrings.end(), mFiles[i].begin(), mFiles[i].end());
		out->debugStrings.push_back(0);
	}
	if (!mFiles.empty()) {
		out->debugTable.resize(out->debugTable.size() + 2, 0);
	}
	out->debugCount = (u32)mFiles.size();
}

}	// as
}	// c62dev
