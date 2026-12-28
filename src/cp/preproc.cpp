//--------------------------------------------------------------------------------------------------
// File		: preproc.cpp
// Desc		: C のプリプロセッサの本体
//			: マクロの置き換えは、トークンごとに「もう置き換えてはいけない名前」を持たせる方法（ANSI の委員会で
//			: 説明に使われたもの）。自分自身を呼ぶマクロは、これで止まる
//--------------------------------------------------------------------------------------------------
#include "preproc.h"
#include <algorithm>
#include <iterator>
#include "cpexpr.h"

#define	CP_BLANK_MAX		(8)			// これより多い空行は、行番号を出して飛ばす
#define	CP_TOKEN_MAX		(1000000)	// 1回の置き換えで出すトークンの上限。終わらない置き換えを止めるため

namespace c62dev {
namespace cp {

const Preprocessor::DIRECTIVE Preprocessor::Directives[] = {
	{ "define",		&Preprocessor::DirDefine,	false },
	{ "undef",		&Preprocessor::DirUndef,	false },
	{ "include",	&Preprocessor::DirInclude,	false },
	{ "if",			&Preprocessor::DirIf,		true },
	{ "ifdef",		&Preprocessor::DirIfdef,	true },
	{ "ifndef",		&Preprocessor::DirIfndef,	true },
	{ "elif",		&Preprocessor::DirElif,		true },
	{ "else",		&Preprocessor::DirElse,		true },
	{ "endif",		&Preprocessor::DirEndif,	true },
	{ "line",		&Preprocessor::DirLine,		false },
	{ "error",		&Preprocessor::DirError,	false },
	{ "warning",	&Preprocessor::DirWarning,	false },
	{ "pragma",		&Preprocessor::DirPragma,	false },
	{ "asm",		&Preprocessor::DirAsm,		false },
	{ "endasm",		&Preprocessor::DirEndasm,	false },
	{ nullptr,		nullptr,					false }
};

//--------------------------------------------------------------------------------------------------
// initConfig
// Desc		: 設定を、何も指定しないときの値にする
// Param	: 設定
// Return	: なし
//--------------------------------------------------------------------------------------------------
void initConfig(CPCONFIG *config)
{
	config->paths.clear();
	config->defines.clear();
	config->noMarker = false;
	config->date = "Jan  1 1970";
	config->time = "00:00:00";
	config->version = "0.0";
	config->readFile = nullptr;
	config->user = nullptr;
}
//--------------------------------------------------------------------------------------------------
// CommonNames
// Desc		: 両方で、置き換えてはいけない名前
// Param	: 1つ目（nullptr なら、なし）
//			: 2つ目
// Return	: 両方にある名前。なければ nullptr
//--------------------------------------------------------------------------------------------------
static CPHIDE CommonNames(const CPHIDE *a, const CPHIDE *b)
{
	if ((*a == *b) || (*a == nullptr) || (*b == nullptr)) {
		return ((*a == *b) ? *a : nullptr);
	}
	std::shared_ptr<std::set<std::string>> both = std::make_shared<std::set<std::string>>();
	std::set_intersection((*a)->begin(), (*a)->end(), (*b)->begin(), (*b)->end(), std::inserter(*both, both->begin()));
	return (both);
}
//--------------------------------------------------------------------------------------------------
// JoinTokens
// Desc		: トークンを、書いてあった形の文字に戻す
// Param	: トークン
//			: 始める添字
// Return	: 文字（先頭の空白は取る）
//--------------------------------------------------------------------------------------------------
static std::string JoinTokens(const std::vector<CPTOKEN> *tokens, size_t top)
{
	std::string text;
	for (size_t i = top; i < tokens->size(); i++) {
		text += ((i == top) ? std::string() : (*tokens)[i].space) + (*tokens)[i].text;
	}
	return (text);
}
//--------------------------------------------------------------------------------------------------
// QuoteText
// Desc		: 文字列にする（引用符で囲んで、
//			:  と " の前に 
//			:  を置く）
// Param	: 中身
// Return	: 文字列
//--------------------------------------------------------------------------------------------------
static std::string QuoteText(const std::string *text)
{
	std::string out = "\"";
	for (size_t i = 0; i < text->size(); i++) {
		if (((*text)[i] == '\\') || ((*text)[i] == '"')) {
			out.push_back('\\');
		}
		out.push_back((*text)[i]);
	}
	return (out + "\"");
}
//--------------------------------------------------------------------------------------------------
// Preprocessor
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
Preprocessor::Preprocessor()
{
	mConfig = nullptr;
	mOut = nullptr;
	mSource = nullptr;
	mNest = 0;
	mLine = 0;
	mInAsm = false;
	mAsmLine = 0;
	mAsmNest = 0;
	mStop = false;
	mOutLine = 0;
	mOutTop = true;
	mLast.kind = CPTOK_EMPTY;
	mLast.line = 0;
}
//--------------------------------------------------------------------------------------------------
// ~Preprocessor
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
Preprocessor::~Preprocessor()
{
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 処理する
// Param	: ソースの名前
//			: ソース（UTF-8）
//			: 設定
//			: 出力先（UTF-8）
// Return	: エラーがなければ true
//--------------------------------------------------------------------------------------------------
bool Preprocessor::run(const std::string *name, const std::string *source, const CPCONFIG *config, std::string *out)
{
	mConfig = config;
	mOut = out;
	mErrors.clear();
	mMacros.clear();
	mFiles.clear();
	mSource = nullptr;
	mNest = 0;
	mLine = 0;
	mInput.clear();
	mPending.clear();
	mInAsm = false;
	mStop = false;
	mOutFile.clear();
	mOutLine = 0;
	mOutTop = true;
	mLast.text.clear();
	out->clear();

	// はじめから定義してあるもの 
	const std::string one = "1";
	std::string text;
	DefineText("__STDC__", &one);
	DefineText("__FXCC__", &one);
	DefineText("__HUZCC__", &one);
	text = QuoteText(&config->version);
	DefineText("__VERSION__", &text);
	text = QuoteText(&config->date);
	DefineText("__DATE__", &text);
	text = QuoteText(&config->time);
	DefineText("__TIME__", &text);
	mMacros["__FILE__"].kind = CPMACRO_FILE;
	mMacros["__LINE__"].kind = CPMACRO_LINE;
	for (size_t i = 0; i < config->defines.size(); i++) {
		DefineOption(&config->defines[i]);
	}

	ProcessSource(name, name, source);
	if (!mOutTop) {
		out->push_back('\n');
	}
	// 最初の行は、いつもソースの名前にする。#include で始まるソースでも、huzc に元の名前が分かるように 
	std::string quoted = "\"" + *name + "\"";
	std::string first = out->substr(0, out->find('\n'));
	if (!config->noMarker && ((first.compare(0, 2, "# ") != 0) || (first.size() < quoted.size()) || (first.compare(first.size() - quoted.size(), quoted.size(), quoted) != 0))) {
		out->insert(0, "# 1 " + quoted + "\n");
	}
	for (size_t i = 0; i < mErrors.size(); i++) {
		if (!mErrors[i].warning) {
			return (false);
		}
	}
	return (true);
}

//--------------------------------------------------------------------------------------------------
// エラー 
//--------------------------------------------------------------------------------------------------
// AddMessage
// Desc		: エラーか警告を記録する
// Param	: 警告なら true
//			: 行
//			: 内容
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::AddMessage(bool warning, u32 line, const std::string *message)
{
	CPERROR e;
	e.warning = warning;
	e.file = (mSource != nullptr) ? mSource->name : std::string("command line");
	e.line = line;
	e.message = *message;
	mErrors.push_back(e);
}
//--------------------------------------------------------------------------------------------------
// Error
// Desc		: 今の行のエラーを記録する
// Param	: 内容
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Error(const char *message)
{
	std::string text = message;
	AddMessage(false, mLine, &text);
}
//--------------------------------------------------------------------------------------------------
// Error
// Desc		: 今の行のエラーを、名前を付けて記録する
// Param	: 内容
//			: 名前
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Error(const char *message, const std::string *name)
{
	std::string text = std::string(message) + " (" + *name + ")";
	AddMessage(false, mLine, &text);
}
//--------------------------------------------------------------------------------------------------
// Warning
// Desc		: 今の行の警告を、名前を付けて記録する
// Param	: 内容
//			: 名前
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Warning(const char *message, const std::string *name)
{
	std::string text = std::string(message) + " (" + *name + ")";
	AddMessage(true, mLine, &text);
}

//--------------------------------------------------------------------------------------------------
// 行を読む 
//--------------------------------------------------------------------------------------------------
// ProcessSource
// Desc		: 1つのファイルを、最後まで処理する
// Param	: 表示に使う名前
//			: 場所（中の #include を探すのに使う）
//			: 中身
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::ProcessSource(const std::string *name, const std::string *path, const std::string *text)
{
	SOURCE source;
	source.name = *name;
	size_t slash = path->find_last_of("/\\:");
	source.folder = (slash != std::string::npos) ? path->substr(0, slash + 1) : std::string();
	source.offset = 0;
	source.lexer.open(text);
	SOURCE *outer = mSource;
	mSource = &source;
	mOutFile.clear();		// 同じファイルを続けて読んでも、行番号を出し直す 

	std::vector<CPTOKEN> line;
	std::vector<CPTOKEN> done;
	while (!mStop && ReadLine(&line)) {
		if (line.empty()) {
			continue;
		}
		if ((line[0].kind == CPTOK_PUNCT) && (line[0].text == "#")) {
			ProcessDirective(&line);
			continue;
		}
		if (!IsActive()) {
			continue;
		}
		mInput.assign(line.begin(), line.end());
		done.clear();
		Expand(!mInAsm, &done);
		for (size_t i = 0; i < done.size(); i++) {
			if ((done[i].kind == CPTOK_BROKEN) && !mInAsm) {
				mLine = done[i].line;
				Error("unterminated string or character constant");
			}
			Put(&done[i]);
		}
	}
	mLine = source.lexer.line() + source.offset;
	if (!mStop && source.lexer.brokenComment()) {
		Error("unterminated comment");
	}
	for (size_t i = 0; !mStop && (i < source.conditions.size()); i++) {
		std::string message = "missing #endif";
		AddMessage(false, source.conditions[i].line, &message);
	}
	if (!mStop && mInAsm && (mAsmNest == mNest)) {
		std::string message = "missing #endasm";
		AddMessage(false, mAsmLine, &message);
		mInAsm = false;
	}
	mSource = outer;
	mOutFile.clear();
}
//--------------------------------------------------------------------------------------------------
// ReadLine
// Desc		: 1行読む。先に読んであった行があれば、それを返す
// Param	: 格納先
// Return	: 行があれば true
//--------------------------------------------------------------------------------------------------
bool Preprocessor::ReadLine(std::vector<CPTOKEN> *line)
{
	if (!mPending.empty()) {
		line->swap(mPending);
		mPending.clear();
		mLine = (*line)[0].line;
		return (true);
	}
	mLine = mSource->lexer.line() + mSource->offset;
	if (!mSource->lexer.readLine(line, mInAsm)) {
		return (false);
	}
	for (size_t i = 0; i < line->size(); i++) {
		// #asm の中では、\ でつないだ行も、1行のまま出す 
		(*line)[i].line = mInAsm ? mLine : ((*line)[i].line + mSource->offset);
	}
	if (!line->empty()) {
		mLine = (*line)[0].line;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PullLine
// Desc		: マクロの ( や引数が、次の行に続いているかもしれないので、mInput に次の行を足す
// Param	: もう ( の中なら true。ディレクティブも、そこで処理する
// Return	: 足したら true
//--------------------------------------------------------------------------------------------------
bool Preprocessor::PullLine(bool inArguments)
{
	std::vector<CPTOKEN> line;
	if (!mPending.empty()) {
		return (false);
	}
	while (!mStop && ReadLine(&line)) {
		if (line.empty()) {
			continue;
		}
		if ((line[0].kind == CPTOK_PUNCT) && (line[0].text == "#")) {
			if (!inArguments) {
				mPending = line;
				return (false);
			}
			// 引数の途中のもの。#include は、読むファイルが変わってしまうので、使えない 
			if (IsActive() && (line.size() > 1) && (line[1].text == "include")) {
				Error("#include in macro arguments");
				continue;
			}
			ProcessDirective(&line);
			continue;
		}
		if (IsActive()) {
			mInput.insert(mInput.end(), line.begin(), line.end());
			return (true);
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// ProcessDirective
// Desc		: # で始まる行を処理する
// Param	: 行
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::ProcessDirective(std::vector<CPTOKEN> *line)
{
	if (line->size() < 2) {
		return;
	}
	const std::string name = (*line)[1].text;
	bool number = ((*line)[1].kind == CPTOK_NUMBER);
	std::vector<CPTOKEN> args(line->begin() + (number ? 1 : 2), line->end());
	for (const DIRECTIVE *d = Directives; d->name != nullptr; d++) {
		if (name == d->name) {
			if (d->always || IsActive()) {
				(this->*(d->func))(&args);
			}
			return;
		}
	}
	if (!IsActive() || mInAsm) {
		return;
	}
	if (number) {
		DirLine(&args);
		return;
	}
	Error("unknown directive", &name);
}

//--------------------------------------------------------------------------------------------------
// マクロ 
//--------------------------------------------------------------------------------------------------
// FindMacro
// Desc		: トークンが、置き換えてよいマクロの名前なら、マクロを返す
// Param	: マクロの表
//			: トークン
// Return	: マクロ。なければ nullptr
//--------------------------------------------------------------------------------------------------
Preprocessor::MACRO *Preprocessor::FindMacro(std::map<std::string, MACRO> *macros, const CPTOKEN *t)
{
	if ((t->kind != CPTOK_NAME) || ((t->hide != nullptr) && (t->hide->count(t->text) != 0))) {
		return (nullptr);
	}
	std::map<std::string, MACRO>::iterator it = macros->find(t->text);
	return ((it != macros->end()) ? &it->second : nullptr);
}
//--------------------------------------------------------------------------------------------------
// DefineText
// Desc		: 引数のないマクロを定義する
// Param	: 名前
//			: 中身
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DefineText(const char *name, const std::string *text)
{
	MACRO *m = &mMacros[name];
	m->kind = CPMACRO_OBJECT;
	splitTokens(text, &m->body);
}
//--------------------------------------------------------------------------------------------------
// DefineOption
// Desc		: -D か -U を処理する。値のない -D は 1 になる
// Param	: 指定
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DefineOption(const CPDEFINE *option)
{
	std::string text = option->text;
	size_t equal = text.find('=');
	if (!option->undefine) {
		text = (equal == std::string::npos) ? (text + " 1") : (text.substr(0, equal) + " " + text.substr(equal + 1));
	}
	std::vector<CPTOKEN> args;
	splitTokens(&text, &args);
	if (option->undefine) {
		DirUndef(&args);
	}
	else {
		DirDefine(&args);
	}
}
//--------------------------------------------------------------------------------------------------
// Expand
// Desc		: mInput を全部置き換えて、out に足す
// Param	: 足りないときに、次の行を読んでよいなら true
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Expand(bool canPull, std::vector<CPTOKEN> *out)
{
	size_t count = 0;
	while (!mInput.empty()) {
		CPTOKEN t = mInput.front();
		mInput.pop_front();
		const MACRO *m = FindMacro(&mMacros, &t);
		if (m == nullptr) {
			out->push_back(t);
			continue;
		}
		count++;
		if ((out->size() + mInput.size() + count) > CP_TOKEN_MAX) {
			Error("macro expansion too long", &t.text);
			mInput.clear();
			return;
		}
		if ((m->kind == CPMACRO_FILE) || (m->kind == CPMACRO_LINE)) {
			t.text = (m->kind == CPMACRO_LINE) ? std::to_string(t.line) : QuoteText(&mSource->name);
			t.kind = (m->kind == CPMACRO_LINE) ? CPTOK_NUMBER : CPTOK_STRING;
			out->push_back(t);
			continue;
		}
		std::vector<std::vector<CPTOKEN>> args;
		if (m->kind == CPMACRO_FUNCTION) {
			// 後ろに ( がなければ、ただの名前 
			if (mInput.empty() && canPull) {
				PullLine(false);
			}
			if (mInput.empty() || (mInput.front().text != "(")) {
				out->push_back(t);
				continue;
			}
			mInput.pop_front();
			if (!ReadArguments(&t, m, canPull, &args)) {
				continue;
			}
			// 引数の途中の #undef で、なくなったかもしれない 
			m = FindMacro(&mMacros, &t);
			if ((m == nullptr) || (m->kind != CPMACRO_FUNCTION)) {
				continue;
			}
		}
		std::vector<CPTOKEN> body;
		Substitute(&t, m, &args, &body);
		mInput.insert(mInput.begin(), body.begin(), body.end());
	}
}
//--------------------------------------------------------------------------------------------------
// ExpandAll
// Desc		: トークンの並びだけを置き換える（引数や #if の式。次の行は読まない）
// Param	: 元
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::ExpandAll(const std::vector<CPTOKEN> *in, std::vector<CPTOKEN> *out)
{
	std::deque<CPTOKEN> outer;
	outer.swap(mInput);
	mInput.assign(in->begin(), in->end());
	Expand(false, out);
	mInput.swap(outer);
}
//--------------------------------------------------------------------------------------------------
// ReadArguments
// Desc		: マクロの引数を読む。( は、もう読んである
// Param	: マクロの名前のトークン（hide が変わる）
//			: マクロ
//			: 次の行を読んでよいなら true
//			: 格納先。数は、仮引数と同じにする
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Preprocessor::ReadArguments(CPTOKEN *name, const MACRO *macro, bool canPull, std::vector<std::vector<CPTOKEN>> *args)
{
	size_t want = macro->params.size();
	u32 depth = 0;
	u32 line = name->line;
	args->assign(1, std::vector<CPTOKEN>());
	while (true) {
		if (mInput.empty() && (!canPull || !PullLine(true))) {
			mLine = name->line;
			Error("unterminated macro call", &name->text);
			return (false);
		}
		CPTOKEN t = mInput.front();
		mInput.pop_front();
		if (t.kind == CPTOK_PUNCT) {
			if ((t.text == ")") && (depth == 0)) {
				// ) が、名前を作ったマクロの外にあれば、そのマクロは、もう終わっている 
				name->hide = CommonNames(&name->hide, &t.hide);
				break;
			}
			depth += (t.text == "(") ? 1 : ((t.text == ")") ? (u32)-1 : 0);
			if ((t.text == ",") && (depth == 0)) {
				args->push_back(std::vector<CPTOKEN>());
				continue;
			}
		}
		// 行が変わったところは、空白があるとみなす。__LINE__ は、書いてある行のままにする 
		if ((t.line != line) && t.space.empty()) {
			t.space = " ";
		}
		line = t.line;
		args->back().push_back(t);
	}
	bool none = (args->size() == 1) && (*args)[0].empty();
	if ((args->size() != want) && !(none && (want == 0))) {
		mLine = name->line;
		Warning("argument mismatch", &name->text);
	}
	args->resize(want);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Stringize
// Desc		: # で、引数を文字列にする
// Param	: 引数
//			: 格納先（kind と text）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Stringize(const std::vector<CPTOKEN> *arg, CPTOKEN *out)
{
	out->kind = CPTOK_STRING;
	out->text = "\"";
	for (size_t i = 0; i < arg->size(); i++) {
		const CPTOKEN *t = &(*arg)[i];
		if ((i > 0) && !t->space.empty()) {
			out->text.push_back(' ');
		}
		if ((t->kind == CPTOK_STRING) || (t->kind == CPTOK_CHAR)) {
			std::string quoted = QuoteText(&t->text);
			out->text += quoted.substr(1, quoted.size() - 2);
		}
		else {
			out->text += t->text;
		}
	}
	out->text.push_back('"');
}
//--------------------------------------------------------------------------------------------------
// Paste
// Desc		: ## で、最後のトークンに、次のトークンをつなげる
// Param	: つなげる先
//			: 次のトークン
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Paste(std::vector<CPTOKEN> *out, const CPTOKEN *right)
{
	CPTOKEN *left = &out->back();
	if (right->kind == CPTOK_EMPTY) {
		return;
	}
	if (left->kind == CPTOK_EMPTY) {
		std::string space = left->space;
		*left = *right;
		left->space = space;
		return;
	}
	// つなげて1つのトークンにならないときは、並べて置く 
	CPTOKEN base = *left;
	std::string text = left->text + right->text;
	std::vector<CPTOKEN> parts;
	splitTokens(&text, &parts);
	out->pop_back();
	for (size_t i = 0; i < parts.size(); i++) {
		parts[i].line = base.line;
		parts[i].space = (i == 0) ? base.space : parts[i].space;

		// 両方で禁止されている名前だけが、残る 
		parts[i].hide = CommonNames(&base.hide, &right->hide);
		out->push_back(parts[i]);
	}
}
//--------------------------------------------------------------------------------------------------
// Substitute
// Desc		: マクロの中身に、引数を入れる
// Param	: マクロの名前のトークン
//			: マクロ
//			: 引数（置き換える前）
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Substitute(const CPTOKEN *name, const MACRO *macro, const std::vector<std::vector<CPTOKEN>> *args, std::vector<CPTOKEN> *out)
{
	const std::vector<CPTOKEN> *body = &macro->body;
	std::vector<std::vector<CPTOKEN>> expanded(args->size());
	std::vector<bool> ready(args->size(), false);
	bool paste = false;
	for (size_t i = 0; i < body->size(); i++) {
		CPTOKEN t = (*body)[i];
		bool function = (macro->kind == CPMACRO_FUNCTION);
		if ((t.kind == CPTOK_PUNCT) && (t.text == "##")) {
			paste = true;
			continue;
		}
		std::vector<CPTOKEN> part;
		size_t no = args->size();
		if (function && (t.kind == CPTOK_PUNCT) && (t.text == "#") && ((i + 1) < body->size())) {
			// 定義したときに、後ろが仮引数なのは調べてある 
			i++;
			no = (size_t)(std::find(macro->params.begin(), macro->params.end(), (*body)[i].text) - macro->params.begin());
			Stringize(&(*args)[no], &t);
			part.push_back(t);
		}
		else {
			if (function && (t.kind == CPTOK_NAME)) {
				no = (size_t)(std::find(macro->params.begin(), macro->params.end(), t.text) - macro->params.begin());
			}
			if (no >= args->size()) {
				part.push_back(t);
			}
			else {
				// ## の隣の引数は、置き換えずに使う 
				bool raw = paste || (((i + 1) < body->size()) && ((*body)[i + 1].kind == CPTOK_PUNCT) && ((*body)[i + 1].text == "##"));
				if (!raw && !ready[no]) {
					ExpandAll(&(*args)[no], &expanded[no]);
					ready[no] = true;
				}
				part = raw ? (*args)[no] : expanded[no];
				if (part.empty()) {
					CPTOKEN empty = t;
					empty.kind = CPTOK_EMPTY;
					empty.text.clear();
					part.push_back(empty);
				}
				part[0].space = t.space;
			}
		}
		size_t top = 0;
		if (paste && !out->empty()) {
			Paste(out, &part[0]);
			top = 1;
		}
		paste = false;
		out->insert(out->end(), part.begin() + (std::ptrdiff_t)top, part.end());
	}

	// 空だったところを取って、空白は、次のトークンに渡す 
	std::string space;
	size_t count = 0;
	for (size_t i = 0; i < out->size(); i++) {
		CPTOKEN *t = &(*out)[i];
		if (t->kind == CPTOK_EMPTY) {
			space += t->space;
			continue;
		}
		t->space = space + t->space;
		space.clear();
		if (count != i) {
			(*out)[count] = *t;
		}
		count++;
	}
	out->resize(count);

	// 置き換えてはいけない名前に、このマクロを足す。同じ組み合わせは、1つを使い回す 
	std::map<const std::set<std::string> *, CPHIDE> made;
	for (size_t i = 0; i < out->size(); i++) {
		CPTOKEN *t = &(*out)[i];
		CPHIDE *hide = &made[t->hide.get()];
		if (*hide == nullptr) {
			std::shared_ptr<std::set<std::string>> all = std::make_shared<std::set<std::string>>();
			if (t->hide != nullptr) {
				*all = *t->hide;
			}
			if (name->hide != nullptr) {
				all->insert(name->hide->begin(), name->hide->end());
			}
			all->insert(name->text);
			*hide = all;
		}
		t->hide = *hide;
		t->line = name->line;
	}

	// 名前の前の空白を、最初のトークンに付ける。何も残らなければ、次のトークンに渡す 
	if (!out->empty()) {
		(*out)[0].space = name->space;
	}
	else if (!mInput.empty()) {
		mInput.front().space = name->space + mInput.front().space;
	}
}

//--------------------------------------------------------------------------------------------------
// ディレクティブ 
//--------------------------------------------------------------------------------------------------
// DirDefine
// Desc		: #define 名前[(仮引数,...)] 中身
// Param	: 名前から後ろ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirDefine(std::vector<CPTOKEN> *args)
{
	if (args->empty() || ((*args)[0].kind != CPTOK_NAME) || ((*args)[0].text == "defined")) {
		Error("illegal macro name");
		return;
	}
	const std::string name = (*args)[0].text;
	MACRO m;
	size_t i = 1;
	m.kind = CPMACRO_OBJECT;

	// 名前のすぐ後ろ（空白なし）の ( だけが、仮引数 
	if ((i < args->size()) && ((*args)[i].text == "(") && (*args)[i].space.empty()) {
		m.kind = CPMACRO_FUNCTION;
		i++;
		bool ok = true;
		bool more = !((i < args->size()) && ((*args)[i].text == ")"));
		while (ok && more) {
			ok = (i < args->size()) && ((*args)[i].kind == CPTOK_NAME)
				&& (std::find(m.params.begin(), m.params.end(), (*args)[i].text) == m.params.end());
			if (ok) {
				m.params.push_back((*args)[i].text);
				i++;
				more = (i < args->size()) && ((*args)[i].text == ",");
				i += more ? 1 : 0;
			}
		}
		if (!ok || (i >= args->size()) || ((*args)[i].text != ")")) {
			Error("illegal macro parameter", &name);
			return;
		}
		i++;
	}
	m.body.assign(args->begin() + (std::ptrdiff_t)i, args->end());
	for (size_t k = 0; k < m.body.size(); k++) {
		const CPTOKEN *t = &m.body[k];
		if (t->kind != CPTOK_PUNCT) {
			continue;
		}
		if ((t->text == "##") && ((k == 0) || ((k + 1) == m.body.size()))) {
			Error("## operator needs two operands", &name);
			return;
		}
		if ((t->text == "#") && (m.kind == CPMACRO_FUNCTION)) {
			bool param = ((k + 1) < m.body.size()) && (std::find(m.params.begin(), m.params.end(), m.body[k + 1].text) != m.params.end());
			if (!param) {
				Error("# operator should be followed by a macro argument name", &name);
				return;
			}
		}
	}
	if (!m.body.empty()) {
		m.body[0].space.clear();
	}

	// 同じ中身なら、何度定義してもよい（空白の数は、比べない） 
	std::map<std::string, MACRO>::const_iterator old = mMacros.find(name);
	if (old != mMacros.end()) {
		const MACRO *o = &old->second;
		bool same = (o->kind == m.kind) && (o->params == m.params) && (o->body.size() == m.body.size());
		for (size_t k = 0; same && (k < m.body.size()); k++) {
			same = (o->body[k].text == m.body[k].text) && (o->body[k].space.empty() == m.body[k].space.empty());
		}
		if (!same) {
			Warning("macro redefined", &name);
		}
	}
	mMacros[name] = m;
}
//--------------------------------------------------------------------------------------------------
// DirUndef
// Desc		: #undef 名前
// Param	: 名前から後ろ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirUndef(std::vector<CPTOKEN> *args)
{
	if (args->empty() || ((*args)[0].kind != CPTOK_NAME)) {
		Error("illegal macro name");
		return;
	}
	mMacros.erase((*args)[0].text);
}
//--------------------------------------------------------------------------------------------------
// DirInclude
// Desc		: #include "名前"、#include <名前>。マクロでもよい
// Param	: 名前から後ろ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirInclude(std::vector<CPTOKEN> *args)
{
	std::vector<CPTOKEN> list = *args;
	if (list.empty() || ((list[0].kind != CPTOK_STRING) && (list[0].text[0] != '<'))) {
		list.clear();
		ExpandAll(args, &list);
	}
	std::string name;
	bool quoted = !list.empty() && (list[0].kind == CPTOK_STRING);
	if (quoted) {
		name = list[0].text.substr(1, list[0].text.size() - 2);
	}
	else {
		std::string text = JoinTokens(&list, 0);
		size_t end = text.find('>');
		if (!text.empty() && (text[0] == '<') && (end != std::string::npos)) {
			name = text.substr(1, end - 1);
		}
	}
	if (name.empty()) {
		Error("bad include syntax");
		return;
	}
	if (mNest >= CP_INCLUDE_NEST_MAX) {
		Error("include nesting too deep", &name);
		mStop = true;
		return;
	}
	if (!OpenInclude(&name, quoted)) {
		Error("can't find include file", &name);
	}
}
//--------------------------------------------------------------------------------------------------
// OpenInclude
// Desc		: インクルードするファイルを探して、処理する
// Param	: 名前
//			: "" で囲んであったなら true
// Return	: 見つかったら true
//--------------------------------------------------------------------------------------------------
bool Preprocessor::OpenInclude(const std::string *name, bool quoted)
{
	std::vector<std::string> folders;
	char top = (*name)[0];
	if ((top == '/') || (top == '\\') || ((name->size() > 1) && ((*name)[1] == ':'))) {
		folders.push_back("");
	}
	else {
		if (quoted) {
			folders.push_back(mSource->folder);
			folders.push_back("");
		}
		for (size_t i = 0; i < mConfig->paths.size(); i++) {
			std::string folder = mConfig->paths[i];
			if (!folder.empty() && (folder.find_last_of("/\\:") != (folder.size() - 1))) {
				folder.push_back('/');
			}
			folders.push_back(folder);
		}
	}
	for (size_t i = 0; i < folders.size(); i++) {
		std::string path = folders[i] + *name;
		std::map<std::string, std::string>::const_iterator it = mFiles.find(path);
		if (it == mFiles.end()) {
			std::string data;
			if ((mConfig->readFile == nullptr) || !mConfig->readFile(&path, &data, mConfig->user)) {
				continue;
			}
			it = mFiles.insert(std::make_pair(path, data)).first;
		}
		mNest++;
		ProcessSource(&path, &path, &it->second);
		mNest--;
		return (true);
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// ReadCondition
// Desc		: #if と #elif の式を計算する
// Param	: 式
// Return	: 成り立つなら true。間違っていたら、エラーを記録して false
//--------------------------------------------------------------------------------------------------
bool Preprocessor::ReadCondition(const std::vector<CPTOKEN> *args)
{
	// defined は、置き換えより先に処理する 
	std::vector<CPTOKEN> list;
	for (size_t i = 0; i < args->size(); i++) {
		CPTOKEN t = (*args)[i];
		if ((t.kind == CPTOK_NAME) && (t.text == "defined")) {
			bool paren = ((i + 1) < args->size()) && ((*args)[i + 1].text == "(");
			size_t at = i + (paren ? 2 : 1);
			if ((at >= args->size()) || ((*args)[at].kind != CPTOK_NAME) || (paren && (((at + 1) >= args->size()) || ((*args)[at + 1].text != ")")))) {
				Error("illegal defined in #if");
				return (false);
			}
			t.kind = CPTOK_NUMBER;
			t.text = (mMacros.count((*args)[at].text) != 0) ? "1" : "0";
			i = at + (paren ? 1 : 0);
		}
		list.push_back(t);
	}
	std::vector<CPTOKEN> done;
	ExpandAll(&list, &done);
	bool result = false;
	std::string err;
	if (!evaluate(&done, &result, &err)) {
		Error(err.c_str());
		return (false);
	}
	return (result);
}
//--------------------------------------------------------------------------------------------------
// PushCondition
// Desc		: #if を1段始める
// Param	: 成り立つなら true
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::PushCondition(bool result)
{
	CONDITION c;
	c.parent = IsActive();
	c.taken = result;
	c.now = c.parent && result;
	c.closed = false;
	c.line = mLine;
	mSource->conditions.push_back(c);
}
//--------------------------------------------------------------------------------------------------
// DirIf
// Desc		: #if 式
// Param	: 式
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirIf(std::vector<CPTOKEN> *args)
{
	PushCondition(IsActive() && ReadCondition(args));
}
//--------------------------------------------------------------------------------------------------
// ReadDefined
// Desc		: #ifdef と #ifndef の名前を調べる
// Param	: 名前から後ろ
// Return	: 定義してあれば true
//--------------------------------------------------------------------------------------------------
bool Preprocessor::ReadDefined(const std::vector<CPTOKEN> *args)
{
	if (!IsActive()) {
		return (false);
	}
	if (args->empty() || ((*args)[0].kind != CPTOK_NAME)) {
		Error("illegal macro name");
		return (false);
	}
	return (mMacros.count((*args)[0].text) != 0);
}
//--------------------------------------------------------------------------------------------------
// DirIfdef
// Desc		: #ifdef 名前
// Param	: 名前から後ろ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirIfdef(std::vector<CPTOKEN> *args)
{
	PushCondition(ReadDefined(args));
}
//--------------------------------------------------------------------------------------------------
// DirIfndef
// Desc		: #ifndef 名前
// Param	: 名前から後ろ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirIfndef(std::vector<CPTOKEN> *args)
{
	PushCondition(!ReadDefined(args));
}
//--------------------------------------------------------------------------------------------------
// DirElif
// Desc		: #elif 式。もう成り立っていたら、式は見ない
// Param	: 式
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirElif(std::vector<CPTOKEN> *args)
{
	if (mSource->conditions.empty() || mSource->conditions.back().closed) {
		Error("misplaced #elif");
		return;
	}
	bool look = mSource->conditions.back().parent && !mSource->conditions.back().taken;
	bool result = look && ReadCondition(args);
	CONDITION *c = &mSource->conditions.back();
	c->now = result;
	c->taken = c->taken || result;
}
//--------------------------------------------------------------------------------------------------
// DirElse
// Desc		: #else
// Param	: （使わない）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirElse(std::vector<CPTOKEN> *args)
{
	(void)args;
	if (mSource->conditions.empty() || mSource->conditions.back().closed) {
		Error("misplaced #else");
		return;
	}
	CONDITION *c = &mSource->conditions.back();
	c->now = c->parent && !c->taken;
	c->taken = true;
	c->closed = true;
}
//--------------------------------------------------------------------------------------------------
// DirEndif
// Desc		: #endif
// Param	: （使わない）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirEndif(std::vector<CPTOKEN> *args)
{
	(void)args;
	if (mSource->conditions.empty()) {
		Error("misplaced #endif");
		return;
	}
	mSource->conditions.pop_back();
}
//--------------------------------------------------------------------------------------------------
// DirLine
// Desc		: #line 行番号 ["ファイル名"]。マクロでもよい
// Param	: 行番号から後ろ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirLine(std::vector<CPTOKEN> *args)
{
	std::vector<CPTOKEN> list;
	ExpandAll(args, &list);
	bool ok = !list.empty() && (list[0].kind == CPTOK_NUMBER) && (list[0].text.size() <= 9)
		&& (list[0].text.find_first_not_of("0123456789") == std::string::npos);
	ok = ok && ((list.size() < 2) || (list[1].kind == CPTOK_STRING));
	if (!ok) {
		Error("illegal #line");
		return;
	}
	if (list.size() >= 2) {
		mSource->name = list[1].text.substr(1, list[1].text.size() - 2);
	}
	// 次の行が、その番号になる 
	mSource->offset = (u32)std::stoul(list[0].text) - mSource->lexer.line();
}
//--------------------------------------------------------------------------------------------------
// DirError
// Desc		: #error。そこで終わりにする
// Param	: 内容
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirError(std::vector<CPTOKEN> *args)
{
	Error(("#error " + JoinTokens(args, 0)).c_str());
	mStop = true;
}
//--------------------------------------------------------------------------------------------------
// DirWarning
// Desc		: #warning
// Param	: 内容
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirWarning(std::vector<CPTOKEN> *args)
{
	std::string text = "#warning " + JoinTokens(args, 0);
	AddMessage(true, mLine, &text);
}
//--------------------------------------------------------------------------------------------------
// DirPragma
// Desc		: #pragma。マクロを置き換えて、そのまま出す
// Param	: 内容
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirPragma(std::vector<CPTOKEN> *args)
{
	std::vector<CPTOKEN> list;
	u32 line = mLine;
	ExpandAll(args, &list);
	std::string text = "#pragma";
	for (size_t i = 0; i < list.size(); i++) {
		bool gap = (i == 0) || !list[i].space.empty() || needSpace(&list[i - 1], &list[i]);
		text += (gap ? " " : "") + list[i].text;
	}
	PutLine(line, &text);
}
//--------------------------------------------------------------------------------------------------
// DirAsm
// Desc		: #asm
// Param	: （使わない）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirAsm(std::vector<CPTOKEN> *args)
{
	(void)args;
	if (mInAsm) {
		Error("misplaced #asm");
		return;
	}
	const std::string text = "#asm";
	mInAsm = true;
	mAsmLine = mLine;
	mAsmNest = mNest;
	PutLine(mLine, &text);
}
//--------------------------------------------------------------------------------------------------
// DirEndasm
// Desc		: #endasm
// Param	: （使わない）
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::DirEndasm(std::vector<CPTOKEN> *args)
{
	(void)args;
	if (!mInAsm) {
		Error("misplaced #endasm");
		return;
	}
	const std::string text = "#endasm";
	mInAsm = false;
	PutLine(mLine, &text);
}

//--------------------------------------------------------------------------------------------------
// 出力 
//--------------------------------------------------------------------------------------------------
// Sync
// Desc		: 出力の行を、ソースの行に合わせる
// Param	: ソースの行
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Sync(u32 line)
{
	bool same = (mOutFile == mSource->name);
	if (same && (line == mOutLine)) {
		return;
	}
	mLast.text.clear();
	if (same && (line > mOutLine) && ((line - mOutLine) <= CP_BLANK_MAX)) {
		mOut->append(line - mOutLine, '\n');
	}
	else {
		if (!mOutTop) {
			mOut->push_back('\n');
		}
		if (!mConfig->noMarker) {
			*mOut += "# " + std::to_string(line) + " \"" + mSource->name + "\"\n";
		}
	}
	mOutTop = true;
	mOutFile = mSource->name;
	mOutLine = line;
}
//--------------------------------------------------------------------------------------------------
// Put
// Desc		: トークンを1つ出す
// Param	: トークン
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::Put(const CPTOKEN *t)
{
	Sync(t->line);
	if (!t->space.empty()) {
		*mOut += t->space;
	}
	else if (!mOutTop && needSpace(&mLast, t)) {
		mOut->push_back(' ');
	}
	*mOut += t->text;
	mOutTop = false;
	mLast = *t;
}
//--------------------------------------------------------------------------------------------------
// PutLine
// Desc		: 1行を、そのまま出す（#pragma、#asm、#endasm）
// Param	: ソースの行
//			: 内容
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Preprocessor::PutLine(u32 line, const std::string *text)
{
	Sync(line);
	if (!mOutTop) {
		mOut->push_back('\n');
	}
	*mOut += *text + "\n";
	mLast.text.clear();
	mOutTop = true;
	mOutLine = line + 1;
}

}	// cp
}	// c62dev
