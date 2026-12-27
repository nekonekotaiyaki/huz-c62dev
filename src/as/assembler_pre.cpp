//--------------------------------------------------------------------------------------------------
// File		: assembler_pre.cpp
// Desc		: アセンブラの、マクロ、繰り返し、条件アセンブル、インクルード
//
// 出典: FXAS.TXT（4.6〜4.9、4.11）、実物の fxas の出力
//
// 【しくみ】 どれも、パス1だけで処理する。パス1で広げた行（mLines）を、パス2でもそのまま使うので、
//   条件の結果や繰り返しの回数が、パス1とパス2で食い違うことはない
// 【CAUTION】（資料にないので、実物の fxas の出力に合わせたもの）
//   - 1桁目から始まる名前は、いつもラベル。マクロの呼び出しや .if なども、2桁目以降に書く（資料の例は、1桁目に書いてある）
//   - マクロの名前は、大文字と小文字を区別する。先頭に . は付けられない。命令や疑似命令と同じ名前なら、マクロが先
//   - マクロは、定義より後ろでだけ使える。もう一度定義すると、そこから後ろは新しいほうになる
//   - 実引数は、書いてあるとおりに置き換える（引用符も残る）。引用符の中の , は、区切りにならない。( ) の中の , は、区切りになる
//   - .local は、マクロか繰り返しの中の、どこに書いてもよい。繰り返しでは、1回ごとに新しい名前になる
//   - .exitm は、一番内側のマクロを終わりにする。繰り返しの中では、今の回だけを終わりにして、次の回に進む。
//     その中で始めた .if も、終わりになる
//   - .if、.elseif、.rept の式は、その行までに決まっていないといけない。.ifdef は、その行より前の定義だけを見る
//   - .ifdef は、外部シンボルの宣言とレジスタの名前も、定義があるとみなす
//   - .ifidn と .ifdif は、書いてあるとおりに比べる（"a" と a は違う）。.ifb は、何も書いていないときだけ成り立つ（"" は、空ではない）
//   - .if から .endif までは、ファイルやマクロの境目をまたいでもよい
//   - インクルードするファイルは、今のフォルダー、-i のフォルダーの順に探す。インクルードしたファイルのフォルダーは、探さない
// 【fxas と違えたもの】
//   - .rept 0 は、fxas では1回だけ出る。ここでは、資料のとおり0回にする
//   - fxas は、飛ばしている途中の .else などにラベルが付いていると、気づかない。ここでは、ラベルが付いていてもよい
//   - .ifidn と .ifdif は、前後の空白とコメントを含めずに比べる。fxas は後ろの空白を文字として比べるので、コメントを付けると結果が変わる
//   - 繰り返しの中の .local は、3回以上の繰り返しでも、内側と外側で同じ名前でも使える（fxas は、二重定義になる）
//   - .binload の、ファイルの大きさを超えたオフセットは、エラーにする（fxas は、何も置かない）
//   - マクロや繰り返しの外の .exitm、名前のない .macro は、エラーにする
//   - .endif や .endm を忘れたときのエラーは、始めた行を示す（fxas は、ファイルの最後の行）
//--------------------------------------------------------------------------------------------------
#include "assembler.h"

using namespace c62dev::hufile;

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// 条件アセンブル 
//--------------------------------------------------------------------------------------------------
// IsCondition
// Desc		: 条件アセンブルの行か（飛ばしている途中でも、見ないといけない行）
// Param	: 行
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool Assembler::IsCondition(const std::string *line)
{
	ASCURSOR cur = {};
	std::string label;
	std::string name;
	if (!readStatement(line, &cur, &label, &name)) {
		return (false);
	}
	for (const DIRECTIVE *d = Directives; d->name != nullptr; d++) {
		if (name == d->name) {
			return ((d->func == &Assembler::DirIf) || (d->func == &Assembler::DirElseif) ||
				(d->func == &Assembler::DirElse) || (d->func == &Assembler::DirEndif));
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// SkippedCondition
// Desc		: 飛ばしている途中の、条件アセンブルの行を処理する。ラベルは定義しない
// Param	: 行
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::SkippedCondition(const std::string *line)
{
	ASCURSOR cur;
	std::string label;
	std::string name;
	mLines[mStatement].kind = ASLINE_DONE;
	InitCursor(&cur, line);
	readStatement(line, &cur, &label, &name);
	if (name.compare(0, 2, "if") == 0) {
		CONDITION c = { false, true, false, mStatement };
		mConditions.push_back(c);
		return (true);
	}
	if (!ReplaceTexts(&cur) || !ProcessStatement(&cur, &name)) {
		return (false);
	}
	return (atEnd(&cur) ? true : Fail("illegal operand"));
}
//--------------------------------------------------------------------------------------------------
// TestCondition
// Desc		: .ifxx の条件を調べる
// Param	: 位置（オペランドの上）
//			: ASIF_*
//			: 結果の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::TestCondition(ASCURSOR *cur, u32 arg, bool *result)
{
	switch (arg) {
	case ASIF_TRUE:
	case ASIF_FALSE: {
		u32 v;
		if (!ReadNumber(cur, &v)) {
			return (false);
		}
		*result = ((v != 0) == (arg == ASIF_TRUE));
		return (true);
	}

	case ASIF_DEFINED:
	case ASIF_NOT_DEFINED: {
		std::string name;
		if (!readSymbol(cur, &name)) {
			return (Fail("illegal operand"));
		}
		std::string lower = toLower(name);
		const ASSYMBOL *s = FindSymbol(&name);
		bool defined = (s->kind != ASSYM_NONE) || s->isExtern || (findRegister(&lower) >= 0) || (findSystemRegister(&lower) >= 0);
		*result = (defined == (arg == ASIF_DEFINED));
		return (true);
	}

	case ASIF_DIFFERENT:
	case ASIF_IDENTICAL: {
		std::string a;
		std::string b;
		if (!readArgument(cur, true, &a, &mError)) {
			return (false);
		}
		if (acceptChar(cur, ',') && !readArgument(cur, false, &b, &mError)) {
			return (false);
		}
		*result = ((a == b) == (arg == ASIF_IDENTICAL));
		return (true);
	}

	case ASIF_BLANK:
	case ASIF_NOT_BLANK:
		*result = (atEnd(cur) == (arg == ASIF_BLANK));
		cur->pos = cur->text->size();
		return (true);

	default: {
		// 式が決まらないのは、エラーではなく「不変ではない」 
		ASVALUE v;
		if (!readExpr(cur, &v, &mError)) {
			*result = false;
			cur->pos = cur->text->size();
			return (mError == "expression not decide");
		}
		*result = !mUndecided && (v.type == ASTYPE_ABS);
		return (true);
	}
	}
}
//--------------------------------------------------------------------------------------------------
// DirIf
// Desc		: .if など。arg は AsIf
//--------------------------------------------------------------------------------------------------
bool Assembler::DirIf(ASCURSOR *cur, u32 arg)
{
	mFixed = true;
	mLines[mStatement].kind = ASLINE_LABEL;

	// 条件が読めなかったときは、.endif まで、どれも成り立たなかったことにする 
	bool result = false;
	bool ok = TestCondition(cur, arg, &result);
	CONDITION c = { true, result || !ok, result && ok, mStatement };
	mConditions.push_back(c);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// DirElseif
// Desc		: .elseif 式。もう条件が成り立っていたら、式は調べない
//--------------------------------------------------------------------------------------------------
bool Assembler::DirElseif(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	if (mLines[mStatement].kind == ASLINE_NORMAL) {
		mLines[mStatement].kind = ASLINE_LABEL;
	}
	if (mConditions.empty()) {
		return (Fail("misplaced elseif directive"));
	}
	CONDITION *c = &mConditions.back();
	c->now = false;
	if (c->taken || !c->parent) {
		cur->pos = cur->text->size();
		return (true);
	}
	bool result = false;
	bool ok = TestCondition(cur, ASIF_TRUE, &result);
	c->taken = result || !ok;
	c->now = result && ok;
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// DirElse
// Desc		: .else。後ろに何か書いてあっても、読まない
//--------------------------------------------------------------------------------------------------
bool Assembler::DirElse(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	if (mLines[mStatement].kind == ASLINE_NORMAL) {
		mLines[mStatement].kind = ASLINE_LABEL;
	}
	if (mConditions.empty()) {
		return (Fail("misplaced else directive"));
	}
	CONDITION *c = &mConditions.back();
	c->now = c->parent && !c->taken;
	c->taken = true;
	cur->pos = cur->text->size();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirEndif
// Desc		: .endif。後ろに何か書いてあっても、読まない
//--------------------------------------------------------------------------------------------------
bool Assembler::DirEndif(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	if (mLines[mStatement].kind == ASLINE_NORMAL) {
		mLines[mStatement].kind = ASLINE_LABEL;
	}
	if (mConditions.empty()) {
		return (Fail("misplaced endif directive"));
	}
	mConditions.pop_back();
	cur->pos = cur->text->size();
	return (true);
}

//--------------------------------------------------------------------------------------------------
// マクロと繰り返し 
//--------------------------------------------------------------------------------------------------
// CollectBody
// Desc		: 対応する .endm の前までの行を集める
// Param	: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::CollectBody(ASTEXT *body)
{
	std::shared_ptr<std::vector<std::string>> lines = std::make_shared<std::vector<std::string>>();
	*body = lines;
	u32 depth = 0;
	ASLINE line;
	while (mSource.next(&line)) {
		ASCURSOR cur = {};
		std::string label;
		std::string name;
		if (readStatement(&line.text, &cur, &label, &name)) {
			if ((name == "macro") || (name == "rept")) {
				depth++;
			}
			else if (name == "endm") {
				if (depth == 0) {
					AddList(&line);
					return (true);
				}
				depth--;
			}
		}
		AddList(&line);
		lines->push_back(line.text);
	}
	return (Fail("missing endm"));
}
//--------------------------------------------------------------------------------------------------
// DefineMacro
// Desc		: 名前 .macro [仮パラメータ,...]
// Param	: 位置（仮パラメータの上）
//			: 名前
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::DefineMacro(ASCURSOR *cur, const std::string *name)
{
	mFixed = true;
	mLines[mStatement].kind = ASLINE_DONE;
	ASMACRO macro;
	std::string param;
	while (readName(cur, &param)) {
		macro.params.push_back(param);
		if (!acceptChar(cur, ',')) {
			break;
		}
	}

	// 仮パラメータが間違っていても、.endm までは読む 
	bool ok = atEnd(cur);
	if (!CollectBody(&macro.body)) {
		return (false);
	}
	if (!ok) {
		return (Fail("illegal operand"));
	}
	mMacros[*name] = macro;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// CallMacro
// Desc		: マクロを呼び出す
// Param	: 位置（実引数の上）
//			: 名前
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::CallMacro(ASCURSOR *cur, const std::string *name)
{
	mFixed = true;
	mLines[mStatement].kind = ASLINE_LABEL;
	const ASMACRO *macro = &mMacros[*name];
	std::vector<std::string> args;
	if (!atEnd(cur)) {
		do {
			std::string text;
			if (!readArgument(cur, true, &text, &mError)) {
				return (false);
			}
			args.push_back(text);
		} while (acceptChar(cur, ','));
		if (args.back().empty()) {
			args.pop_back();
		}
	}
	if (args.size() > macro->params.size()) {
		return (Fail("too many arguments"));
	}
	return (mSource.pushMacro(macro, &args, mConditions.size()) ? true : Abort("macro nesting over"));
}
//--------------------------------------------------------------------------------------------------
// DirMacro
// Desc		: 名前のない .macro（名前があれば、DefineMacro で処理している）
//--------------------------------------------------------------------------------------------------
bool Assembler::DirMacro(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mFixed = true;
	mLines[mStatement].kind = ASLINE_DONE;
	ASTEXT body;
	return (CollectBody(&body) ? Fail("no symbol") : false);
}
//--------------------------------------------------------------------------------------------------
// DirEndm
// Desc		: .macro か .rept のない .endm
//--------------------------------------------------------------------------------------------------
bool Assembler::DirEndm(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mFixed = true;
	mLines[mStatement].kind = ASLINE_LABEL;
	return (Fail("misplaced endm directive"));
}
//--------------------------------------------------------------------------------------------------
// DirLocal
// Desc		: .local [シンボル,...]
//--------------------------------------------------------------------------------------------------
bool Assembler::DirLocal(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	mLines[mStatement].kind = ASLINE_LABEL;
	std::string name;
	while (readName(cur, &name)) {
		if (!mSource.addLocal(&name)) {
			return (Fail("misplaced local directive"));
		}
		if (!acceptChar(cur, ',')) {
			break;
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirExitm
// Desc		: .exitm。中で始めた .if も、終わりにする
//--------------------------------------------------------------------------------------------------
bool Assembler::DirExitm(ASCURSOR *cur, u32 arg)
{
	(void)cur;
	(void)arg;
	mFixed = true;
	mLines[mStatement].kind = ASLINE_LABEL;
	size_t depth;
	if (!mSource.leave(&depth)) {
		return (Fail("misplaced exitm directive"));
	}
	while (mConditions.size() > depth) {
		mConditions.pop_back();
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DirRept
// Desc		: .rept 回数
//--------------------------------------------------------------------------------------------------
bool Assembler::DirRept(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	mLines[mStatement].kind = ASLINE_LABEL;
	u32 count = 0;
	bool ok = ReadNumber(cur, &count);
	std::string reason = mError;

	// 回数が間違っていても、.endm までは読む 
	ASTEXT body;
	if (!CollectBody(&body)) {
		return (false);
	}
	if (!ok) {
		mError = reason;
		return (false);
	}
	if ((s32)count < 0) {
		return (Fail("illegal range value"));
	}
	if (count == 0) {
		return (true);
	}
	return (mSource.pushRepeat(&body, count, mConditions.size()) ? true : Abort("macro nesting over"));
}

//--------------------------------------------------------------------------------------------------
// インクルード 
//--------------------------------------------------------------------------------------------------
// ReadFileName
// Desc		: ファイル名を読む。引用符で囲んでも、囲まなくてもよい
// Param	: 位置
//			: 格納先（UTF-8 のまま）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadFileName(ASCURSOR *cur, std::string *name)
{
	skipSpace(cur);
	const std::string *s = cur->text;
	char quote = (cur->pos < s->size()) ? (*s)[cur->pos] : 0;
	size_t end;
	if ((quote == '"') || (quote == '\'')) {
		cur->pos++;
		end = s->find(quote, cur->pos);
		if (end == std::string::npos) {
			return (Fail("string unterminated"));
		}
	}
	else {
		quote = 0;
		end = s->find_first_of(" \t,;", cur->pos);
		end = (end == std::string::npos) ? s->size() : end;
	}
	*name = s->substr(cur->pos, end - cur->pos);
	cur->pos = end + ((quote != 0) ? 1 : 0);
	return (!name->empty() ? true : Fail("illegal operand"));
}
//--------------------------------------------------------------------------------------------------
// LoadBinary
// Desc		: バイナリファイルを読む。一度読んだものは、取っておく
// Param	: 名前
// Return	: 中身。なければ nullptr
//--------------------------------------------------------------------------------------------------
const std::string *Assembler::LoadBinary(const std::string *name)
{
	std::map<std::string, std::string>::iterator it = mBinaries.find(*name);
	if (it == mBinaries.end()) {
		std::string data;
		if ((mConfig->readFile == nullptr) || !mConfig->readFile(name, &data, mConfig->user)) {
			mError = "include file not found " + *name;
			return (nullptr);
		}
		it = mBinaries.insert(std::make_pair(*name, data)).first;
	}
	return (&it->second);
}
//--------------------------------------------------------------------------------------------------
// DirInclude
// Desc		: .include ファイル名[,b]、.binclude ファイル名。arg が 1 なら .binclude
//--------------------------------------------------------------------------------------------------
bool Assembler::DirInclude(ASCURSOR *cur, u32 arg)
{
	mFixed = true;
	std::string name;
	std::string option;
	bool binary = (arg == 1);
	if (!ReadFileName(cur, &name)) {
		return (false);
	}
	if (!binary && acceptChar(cur, ',')) {
		if (!readName(cur, &option) || (toLower(option) != "b")) {
			return (Fail("illegal operand"));
		}
		binary = true;
	}
	if (binary) {
		const std::string *data = LoadBinary(&name);
		bool ok = (data != nullptr);
		for (size_t i = 0; ok && (i < data->size()); i++) {
			ok = PutData((u8)(*data)[i], 1);
		}
		return (ok);
	}

	mLines[mStatement].kind = ASLINE_LABEL;
	std::string text;
	if ((mConfig->readFile == nullptr) || !mConfig->readFile(&name, &text, mConfig->user)) {
		mError = "include file not found " + name;
		return (false);
	}
	return (mSource.pushFile(&name, &text) ? true : Abort("nesting over"));
}
//--------------------------------------------------------------------------------------------------
// DirBinload
// Desc		: .binload "ファイル名"[,オフセット[,サイズ]]
//--------------------------------------------------------------------------------------------------
bool Assembler::DirBinload(ASCURSOR *cur, u32 arg)
{
	(void)arg;
	mFixed = true;
	std::string name;
	skipSpace(cur);
	char quote = (cur->pos < cur->text->size()) ? (*cur->text)[cur->pos] : 0;
	if ((quote != '"') && (quote != '\'')) {
		return (Fail("illegal operand"));
	}
	if (!ReadFileName(cur, &name)) {
		return (false);
	}
	const std::string *data = LoadBinary(&name);
	if (data == nullptr) {
		return (false);
	}
	u32 offset = 0;
	if (acceptChar(cur, ',') && !ReadNumber(cur, &offset)) {
		return (false);
	}
	if (offset > data->size()) {
		return (Fail("file size too short"));
	}
	u32 size = (u32)data->size() - offset;
	if (acceptChar(cur, ',') && !ReadNumber(cur, &size)) {
		return (false);
	}
	if (size > (data->size() - offset)) {
		return (Fail("file size too short"));
	}
	bool ok = true;
	for (u32 i = 0; ok && (i < size); i++) {
		ok = PutData((u8)(*data)[offset + i], 1);
	}
	return (ok);
}

}	// as
}	// c62dev
