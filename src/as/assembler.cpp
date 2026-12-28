//--------------------------------------------------------------------------------------------------
// File		: assembler.cpp
// Desc		: アセンブラの本体
//			: パス1で、ソースを読んで、ラベルの位置とシンボルの値を決める。パス2で、バイト列とリロケーションを作る。
//			: 命令の処理は assembler_inst.cpp、マクロと条件アセンブルとインクルードは assembler_pre.cpp、
//			: _if などの構造化マクロは assembler_flow.cpp、.struct と .defs と push、pop は assembler_frame.cpp
//--------------------------------------------------------------------------------------------------
#include "assembler.h"
#include <algorithm>
#include "lib/sjis/sjisenc.h"

using namespace c62dev::hufile;

#define	AS_SEGMENT_ALIGN	(4)			// セグメントの大きさの単位
#define	AS_ALIGN_MAX		(4096)
#define	AS_LINE_MAX			(1000000)	// マクロなどを広げたあとの行数の上限。終わらない展開を止めるため

// DirSymbols の arg 
#define	ASDECL_GLOBL		(0)			// 定義があれば公開、なければ外部
#define	ASDECL_PUBLIC		(1)
#define	ASDECL_EXTERN		(2)

// DirList の arg 
#define	ASLIST_ON			(0)
#define	ASLIST_OFF			(1)
#define	ASLIST_MACRO_ON		(2)
#define	ASLIST_MACRO_OFF	(3)

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// initConfig
// Desc		: 設定を、何も指定しないときの値にする
// Param	: 設定
// Return	: なし
//--------------------------------------------------------------------------------------------------
void initConfig(ASCONFIG *config)
{
	config->undefExtern = false;
	config->longBranch = false;
	config->noEscape = false;
	config->stamp = 0;
	config->locals = false;
	config->list = false;
	config->defines.clear();
	config->readFile = nullptr;
	config->user = nullptr;
}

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
	{ "nextrn",		&Assembler::DirSymbols,		ASDECL_EXTERN },
	{ "nextern",	&Assembler::DirSymbols,		ASDECL_EXTERN },
	{ "zextrn",		&Assembler::DirZextern,		ASDECL_EXTERN },
	{ "zextern",	&Assembler::DirZextern,		ASDECL_EXTERN },
	{ "zglobl",		&Assembler::DirZextern,		ASDECL_GLOBL },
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
	{ "include",	&Assembler::DirInclude,		0 },
	{ "binclude",	&Assembler::DirInclude,		1 },
	{ "binload",	&Assembler::DirBinload,		0 },
	{ "macro",		&Assembler::DirMacro,		0 },
	{ "endm",		&Assembler::DirEndm,		0 },
	{ "local",		&Assembler::DirLocal,		0 },
	{ "exitm",		&Assembler::DirExitm,		0 },
	{ "rept",		&Assembler::DirRept,		0 },
	{ "if",			&Assembler::DirIf,			ASIF_TRUE },
	{ "iff",		&Assembler::DirIf,			ASIF_FALSE },
	{ "ifdef",		&Assembler::DirIf,			ASIF_DEFINED },
	{ "ifndef",		&Assembler::DirIf,			ASIF_NOT_DEFINED },
	{ "ifdif",		&Assembler::DirIf,			ASIF_DIFFERENT },
	{ "ifidn",		&Assembler::DirIf,			ASIF_IDENTICAL },
	{ "ifb",		&Assembler::DirIf,			ASIF_BLANK },
	{ "ifnb",		&Assembler::DirIf,			ASIF_NOT_BLANK },
	{ "ifcon",		&Assembler::DirIf,			ASIF_CONSTANT },
	{ "elseif",		&Assembler::DirElseif,		0 },
	{ "else",		&Assembler::DirElse,		0 },
	{ "endif",		&Assembler::DirEndif,		0 },
	{ "list",		&Assembler::DirList,		ASLIST_ON },
	{ "nlist",		&Assembler::DirList,		ASLIST_OFF },
	{ "lall",		&Assembler::DirList,		ASLIST_MACRO_ON },
	{ "sall",		&Assembler::DirList,		ASLIST_MACRO_OFF },
	{ "defs",		&Assembler::DirNoName,		0 },
	{ "struct",		&Assembler::DirNoName,		0 },
	{ "ends",		&Assembler::DirEnds,		0 },
	{ "push",		&Assembler::DirPush,		0 },
	{ "pop",		&Assembler::DirPush,		1 },
	{ "_if",		&Assembler::FlowIf,			0 },
	{ "_elseif",	&Assembler::FlowElse,		1 },
	{ "_else",		&Assembler::FlowElse,		0 },
	{ "_endif",		&Assembler::FlowEndif,		0 },
	{ "_while",		&Assembler::FlowWhile,		0 },
	{ "_endwhile",	&Assembler::FlowEndwhile,	0 },
	{ "_do",		&Assembler::FlowDo,			0 },
	{ "_until",		&Assembler::FlowUntil,		0 },
	{ "_loop",		&Assembler::FlowLoop,		ASSIZE_W },
	{ "_loop.b",	&Assembler::FlowLoop,		ASSIZE_B },
	{ "_loop.h",	&Assembler::FlowLoop,		ASSIZE_H },
	{ "_loop.w",	&Assembler::FlowLoop,		ASSIZE_W },
	{ "_loop.s",	&Assembler::FlowLoop,		ASSIZE_S },
	{ "_loop.ub",	&Assembler::FlowLoop,		ASSIZE_UB },
	{ "_loop.uh",	&Assembler::FlowLoop,		ASSIZE_UH },
	{ "_endloop",	&Assembler::FlowEndloop,	0 },
	{ "_break",		&Assembler::FlowJump,		0 },
	{ "_continue",	&Assembler::FlowJump,		1 },
	// FXAS.TXT にあるが、まだ対応していないもの 
	{ "comm",		&Assembler::DirUnsupported,	0 },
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
	mConfig = nullptr;
	mStatement = 0;
	mShapeIndex = 0;
	mBranchIndex = 0;
	mInnerNo = 0;
	mInStruct = false;
	mStructReg = -1;
	mStructPublic = false;
	mStructStatement = 0;
	mListOn = false;
	mListMacro = false;
	mAborted = false;
	mForward = false;
	mUndecided = false;
	mFixed = false;
	mEnd = false;
	mAllPublic = false;
	mUndefExtern = false;
	mLongBranch = false;
	mGrown = false;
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
	mExterns.clear();
	mUndefExtern = config->undefExtern;
	mLongBranch = config->longBranch;
	mNoEscape = config->noEscape;

	// -z のときは、届かない条件分岐を広げて、最初からやり直す。広げると、ほかの分岐が届かなくなることがある 
	mWideBranches.clear();
	mBinaries.clear();
	do {
		mSymbols.clear();
		mErrors.clear();
		mAllPublic = false;
		mGrown = false;
		DefineOptions(config);
		ReadPass(source, config);
		RunPass();
	} while (mGrown);
	if (mErrors.empty()) {
		CheckOverlap();
	}
	std::stable_sort(mErrors.begin(), mErrors.end(), [](const ASERROR &a, const ASERROR &b) {
		return (a.statement < b.statement);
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
// DefineOptions
// Desc		: -d のシンボルを定義する。値は 1
// Param	: 設定
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::DefineOptions(const ASCONFIG *config)
{
	for (size_t i = 0; i < config->defines.size(); i++) {
		ASSYMBOL *s = mSymbols.get(&config->defines[i]);
		s->kind = ASSYM_EQU;
		s->type = ASTYPE_ABS;
		s->value = 1;
	}
}
//--------------------------------------------------------------------------------------------------
// BeginPass
// Desc		: パスを始める
// Param	: パスの番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::BeginPass(u32 pass)
{
	mPass = pass;
	mEnd = false;
	mInStruct = false;
	mBlocks.clear();
	mInnerNo = 0;
	if (pass == 1) {
		mInner.clear();
	}
	mFiles.clear();
	mScope.clear();
	mSymbols.beginPass();
	ResetSegments();
}
//--------------------------------------------------------------------------------------------------
// ReadPass
// Desc		: パス1。ソースを読んで、マクロなどを広げながら処理する。広げた行は、パス2のために取っておく
// Param	: ソース
//			: 設定
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::ReadPass(const std::string *source, const ASCONFIG *config)
{
	BeginPass(1);
	mAborted = false;
	mListOn = config->list;
	mListMacro = true;
	mList.clear();
	mTexts.clear();
	mConfig = config;
	mLines.clear();
	mShapes.clear();
	mMacros.clear();
	mConditions.clear();
	mSource.begin(source, config->noEscape);

	ASLINE line;
	while (!mEnd && mSource.next(&line)) {
		bool skip = !mConditions.empty() && !mConditions.back().now;
		if (skip && !IsCondition(&line.text)) {
			continue;
		}
		mStatement = mLines.size();
		mLines.push_back(line);
		mShapes.push_back(std::vector<SHAPE>());
		if (!skip) {
			AddList(&line);
		}
		if (mLines.size() > AS_LINE_MAX) {
			Abort("not enough memory");
			AddError();
			break;
		}

		// 後ろにあるシンボルのせいで決まらないことがある。パス2でも出るので、ここでは記録しない 
		if (!DoLine(skip) && mFixed) {
			AddError();
		}
	}
	mInStruct = false;
	for (size_t i = 0; i < mConditions.size(); i++) {
		mStatement = mConditions[i].statement;
		Fail("missing endif");
		AddError();
	}
}
//--------------------------------------------------------------------------------------------------
// RunPass
// Desc		: パス2。パス1で広げた行を、もう一度処理する
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::RunPass()
{
	BeginPass(2);
	for (size_t i = 0; (i < mLines.size()) && !mEnd; i++) {
		mStatement = i;
		if (!DoLine(false)) {
			AddError();
		}
	}
	if (mAborted) {
		return;
	}

	// 閉じ忘れ。始めた行を示す 
	if (mInStruct) {
		mStatement = mStructStatement;
		Fail("missing ends");
		AddError();
	}
	static const char *const Missing[] = { "missing _endif", "missing _endwhile", "missing _until", "missing _endloop" };
	for (size_t i = 0; i < mBlocks.size(); i++) {
		mStatement = mBlocks[i].statement;
		Fail(Missing[mBlocks[i].kind]);
		AddError();
	}
}
//--------------------------------------------------------------------------------------------------
// DoLine
// Desc		: 今の行（mStatement）を処理する
// Param	: 条件アセンブルで飛ばしている途中の、条件の行なら true
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DoLine(bool skip)
{
	mUndecided = false;
	mFixed = false;
	mShapeIndex = 0;
	mBranchIndex = 0;
	mError.clear();
	const std::string *text = &mLines[mStatement].text;
	if (skip) {
		return (SkippedCondition(text));
	}
	return ((mLines[mStatement].kind == ASLINE_DONE) || ProcessLine(text));
}
//--------------------------------------------------------------------------------------------------
// AddError
// Desc		: 今の行のエラーを記録する（1行に1つ）
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::AddError()
{
	ASLINE *line = &mLines[mStatement];
	if (line->failed) {
		return;
	}
	line->failed = true;
	ASERROR e;
	e.statement = mStatement;
	e.file = *mSource.fileName(line->file);
	e.line = line->line;
	e.message = mError;
	e.source = line->text;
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
// Abort
// Desc		: エラーの理由を入れて、パス1をそこで終わりにする（終わらない展開を止めるため）
// Param	: 理由
// Return	: false
//--------------------------------------------------------------------------------------------------
bool Assembler::Abort(const char *msg)
{
	mEnd = true;
	mAborted = true;
	mConditions.clear();
	return (Fail(msg));
}
//--------------------------------------------------------------------------------------------------
// InitCursor
// Desc		: 行を読む準備をする
// Param	: 位置
//			: 行
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::InitCursor(ASCURSOR *cur, const std::string *line)
{
	cur->text = line;
	cur->pos = 0;
	cur->noEscape = mNoEscape;
	cur->seg = SegmentNumber();
	cur->offset = Current()->size;
	cur->lookup = LookupThunk;
	cur->user = this;
}
//--------------------------------------------------------------------------------------------------
// IsNameEnd
// Desc		: 命令の名前が、ここで終わっているか（空白、コメント、行の終わり）
// Param	: 位置
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool Assembler::IsNameEnd(const ASCURSOR *cur)
{
	char c = (cur->pos < cur->text->size()) ? (*cur->text)[cur->pos] : 0;
	return ((c == 0) || (c == ' ') || (c == '\t') || (c == ';'));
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
	InitCursor(&cur, line);

	std::string label;
	bool global;
	if (readLabel(&cur, &label, &global)) {
		// シンボルの定義（名前 .equ 式）なら、ラベルではない 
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
				if (word == "macro") {
					return (DefineMacro(&cur, &label));
				}
				if ((word == "struct") || (word == "defs")) {
					return ((word == "defs") ? DefineText(&cur, &label) : DefineStruct(&cur, &label, global));
				}
				kind = (word == "equ") ? ASSYM_EQU : ((word == "set") ? ASSYM_SET : ASSYM_NONE);
			}
		}
		if (kind != ASSYM_NONE) {
			mFixed = true;
			if (!ReplaceTexts(&cur)) {
				return (false);
			}
			return (!global ? DefineSymbol(&cur, &label, kind) : Fail("illegal operand"));
		}
		cur.pos = next;
		if (!DefineLabel(&label, global)) {
			mFixed = true;
			return (false);
		}
		if ((label[0] != '.') && (label[0] != '@')) {
			mScope = label;
		}
	}
	cur.seg = SegmentNumber();
	cur.offset = Current()->size;
	if (atEnd(&cur) || (mLines[mStatement].kind == ASLINE_LABEL)) {
		return (true);
	}

	// 命令か疑似命令の名前（.db、ld.w など） 
	bool dot = acceptChar(&cur, '.');
	std::string name;
	size_t before = cur.pos;
	if (!readName(&cur, &name) || (dot && (cur.pos != before + name.size()))) {
		return (Fail("bad opecode"));
	}
	if ((mPass == 1) && !dot && (mMacros.find(name) != mMacros.end()) && IsNameEnd(&cur)) {
		return (CallMacro(&cur, &name));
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
	if (!IsNameEnd(&cur) && ((*line)[cur.pos] != '[')) {		// [ は .zextern[gp]
		return (Fail("bad opecode"));
	}
	if (!IsRawText(&name) && !ReplaceTexts(&cur)) {
		return (false);
	}
	ASOPCODE op;
	AsSize size;
	bool inst = !dot && findOpcode(&name, &op, &size);
	bool ok = inst ? Instruction(&cur, &op, size) : ProcessStatement(&cur, &name);
	if (!ok) {
		return (false);
	}
	return (atEnd(&cur) ? true : Fail("illegal operand"));
}
//--------------------------------------------------------------------------------------------------
// isDirective
// Desc		: 疑似命令の名前か
// Param	: 名前（小文字、先頭の . は取ったもの）
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool Assembler::isDirective(const std::string *name)
{
	for (const DIRECTIVE *d = Directives; d->name != nullptr; d++) {
		if (*name == d->name) {
			return (true);
		}
	}
	return (false);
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
// FindSymbol
// Desc		: シンボルを探す。なければ作る。. で始まる名前は、直前のラベルの名前を前に付ける
// Param	: 名前（書いてあるとおり）
// Return	: シンボル
//--------------------------------------------------------------------------------------------------
ASSYMBOL *Assembler::FindSymbol(const std::string *name)
{
	if ((*name)[0] != '.') {
		return (mSymbols.get(name));
	}
	std::string full = mScope + *name;
	return (mSymbols.get(&full));
}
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
	ASSYMBOL *s = FindSymbol(name);
	if (mPass == 1) {
		if (s->kind != ASSYM_NONE) {
			return (Fail("multi definition"));
		}
		s->kind = ASSYM_LABEL;
		s->type = mInStruct ? ASTYPE_ABS : ASTYPE_REL;
		s->seg = SegmentNumber();
		s->value = Current()->size;
		s->frameReg = mInStruct ? mStructReg : -1;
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
	cur->seg = SegmentNumber();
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
	ASSYMBOL *s = FindSymbol(name);
	if ((mPass == 1) && (s->kind != ASSYM_NONE)) {
		if ((kind == ASSYM_EQU) || (s->kind != ASSYM_SET)) {
			return (Fail((kind == ASSYM_EQU) ? "multi definition" : "symbol type not match"));
		}
	}
	s->kind = kind;
	s->type = v.type;
	s->seg = (v.type == ASTYPE_REL) ? v.seg : 0;
	s->value = v.value;
	s->frameReg = -1;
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
	ASSYMBOL *s = FindSymbol(name);

	// .set の値は、書いた順に変わる。定義より前では使えない 
	if ((s->kind == ASSYM_SET) && !s->ready) {
		*err = "expression not decide";
		return (false);
	}
	if (s->kind == ASSYM_TEXT) {
		*err = "undefined symbol (" + s->name + ")";
		return (false);
	}
	if (s->kind != ASSYM_NONE) {
		term->baseReg = s->frameReg;
		term->isAddress = s->isAddress;
		term->type = s->type;
		term->seg = s->seg;
		term->value = s->value;
		return (true);
	}
	if ((mPass == 2) && !s->isExtern && !mUndefExtern) {
		*err = "undefined symbol (" + s->name + ")";
		return (false);
	}
	mUndecided = true;
	mForward = mForward || !s->isExtern;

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
	return (((Current()->flags & HUSEG_FLAG_BSS) && !mInStruct) ? Fail("data in bss segment") : true);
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
	if (!mInStruct && (count > (0xFFFFFFFFu - s->size))) {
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
	if (mInStruct) {
		return (Fail("missing ends"));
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
	if (mInStruct) {
		return (Fail("missing ends"));
	}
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
		if (!readSymbol(cur, &name)) {
			return (Fail("illegal operand"));
		}
		std::string lower = toLower(name);
		if ((name[0] == '@') || (findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0) || isOperatorName(&name)) {
			mError = "illegal public symbol (" + name + ")";
			return (false);
		}
		ASSYMBOL *s = FindSymbol(&name);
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
// DirZextern
// Desc		: .zextrn、.zextern [レジスタ] シンボル[,シンボル]...。レジスタからの差が16ビットに収まるシンボル。
//			: レジスタを省略したら zero
// Param	: 位置
//			: 宣言の種類。zglobl は ASDECL_GLOBL
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DirZextern(ASCURSOR *cur, u32 arg)
{
	mFixed = true;
	u32 reg = 0;
	if (acceptChar(cur, '[') && (!ReadRegister(cur, &reg) || !acceptChar(cur, ']'))) {
		return (Fail("illegal operand"));
	}
	size_t start = cur->pos;
	if (!DirSymbols(cur, arg)) {
		return (false);
	}
	cur->pos = start;
	do {
		std::string name;
		readSymbol(cur, &name);
		FindSymbol(&name)->baseReg = (int)reg;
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
// DirList
// Desc		: .list、.nlist、.lall、.sall。リストに出すかどうかを切り替える
// Param	: 位置
//			: ASLIST_*
//--------------------------------------------------------------------------------------------------
bool Assembler::DirList(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	if ((arg == ASLIST_ON) || (arg == ASLIST_OFF)) {
		mListOn = mConfig->list && (arg == ASLIST_ON);
	}
	else {
		mListMacro = (arg == ASLIST_MACRO_ON);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// AddList
// Desc		: リストに1行足す（パス1だけ）。番地は、この行を処理する前のもの
// Param	: 行
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Assembler::AddList(const ASLINE *line)
{
	if (!mListOn || (line->expanded && !mListMacro)) {
		return;
	}
	ASLISTLINE e;
	e.statement = mStatement;
	e.file = *mSource.fileName(line->file);
	e.line = line->line;
	e.seg = SegmentNumber();
	e.offset = Current()->size;
	e.expanded = line->expanded;
	e.source = line->text;
	mList.push_back(e);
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
				mError = "segment overlap (" + a->name + ", " + b->name + ")";
				AddError();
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

	std::vector<const ASSYMBOL *> list = mSymbols.publics(config->locals);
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
