//--------------------------------------------------------------------------------------------------
// File		: ccrun.cpp
// Desc		: huzcc の実行
//--------------------------------------------------------------------------------------------------
#include "ccrun.h"
#include <ctype.h>
#include <stdlib.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
#include "as/asrun.h"
#include "c/crun.h"
#include "cp/cprun.h"
#include "lib/toolhome/toolhome.h"
#include "lk/lkrun.h"
#include "version.h"

namespace c62dev {
namespace cc {

#define	CC_INDIRECT_MAX		(16)		// @ファイル名 の入れ子の上限

typedef std::vector<std::string>	ARGS;

// どこまで作るか
enum CcGoal {
	CCGOAL_LINK = 0,
	CCGOAL_OBJECT,		// -c
	CCGOAL_ASM,			// -S
	CCGOAL_PRE,			// -P
	CCGOAL_ASM_OUT,		// -e
	CCGOAL_PRE_OUT		// -E
};

// コマンドラインの解釈の結果
struct CCCOMMAND {
	CcGoal		goal;
	std::string	output;		// 空なら、指定なし
	std::string	start;		// -X。空なら、指定なし
	ARGS		files;
	ARGS		libs;		// -l の名前
	ARGS		preArgs;	// huzcp に渡すもの
	ARGS		cArgs;		// huzc に渡すもの
	ARGS		asArgs;		// huzas に渡すもの
	ARGS		linkArgs;	// huzlk に渡すもの
	bool		verbose;
	bool		help;
	bool		debug;		// -g
	bool		noWarning;	// -w
};

struct CCCONTEXT {
	const CCCOMMAND	*cmd;
	FILE			*out;
	FILE			*errOut;
};

//--------------------------------------------------------------------------------------------------
// StartsWith
// Desc		: 文字列が、その文字で始まるか
// Param	: 文字列
//			: 始まりの文字
// Return	: 始まるなら true
//--------------------------------------------------------------------------------------------------
static bool StartsWith(const std::string *text, const char *top)
{
	return (text->compare(0, std::string(top).size(), top) == 0);
}
//--------------------------------------------------------------------------------------------------
// SplitWords
// Desc		: 空白で区切る。" で囲んだところは、空白も入る
// Param	: 文字列
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SplitWords(const std::string *text, ARGS *out)
{
	std::string word;
	bool quoted = false;
	bool any = false;
	for (size_t i = 0; i <= text->size(); i++) {
		char c = (i < text->size()) ? (*text)[i] : ' ';
		if (c == '"') {
			quoted = !quoted;
			any = true;
		}
		else if (((i == text->size()) || !quoted) && ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\n') || (c == 0x1A))) {
			if (any) {
				out->push_back(word);
			}
			word.clear();
			any = false;
		}
		else {
			word.push_back(c);
			any = true;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// Expand
// Desc		: @ファイル名 を、その中身に置き換える
// Param	: 引数
//			: 格納先
//			: 入れ子の深さ
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Expand(const ARGS *args, ARGS *out, int depth, std::string *err)
{
	for (size_t i = 0; i < args->size(); i++) {
		const std::string *a = &(*args)[i];
		if ((a->size() < 2) || ((*a)[0] != '@')) {
			out->push_back(*a);
			continue;
		}
		std::string path = a->substr(1);
		FILE *fp = (depth < CC_INDIRECT_MAX) ? fopen(path.c_str(), "rb") : nullptr;
		if (fp == nullptr) {
			*err = (depth < CC_INDIRECT_MAX) ? ("file not found (" + path + ")") : ("too many nested files (" + path + ")");
			return (false);
		}
		std::string text;
		char buf[1024];
		size_t n;
		while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
			text.append(buf, n);
		}
		fclose(fp);
		ARGS words;
		SplitWords(&text, &words);
		if (!Expand(&words, out, depth + 1, err)) {
			return (false);
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Extension
// Desc		: 拡張子（小文字）
// Param	: 場所
// Return	: 拡張子。. は入っていない。なければ空
//--------------------------------------------------------------------------------------------------
static std::string Extension(const std::string *path)
{
	size_t dot = path->find_last_of("./\\");
	if ((dot == std::string::npos) || ((*path)[dot] != '.')) {
		return ("");
	}
	std::string ext = path->substr(dot + 1);
	for (size_t i = 0; i < ext.size(); i++) {
		ext[i] = (char)tolower((u8)ext[i]);
	}
	return (ext);
}
//--------------------------------------------------------------------------------------------------
// BaseName
// Desc		: フォルダーと拡張子を取った名前
// Param	: 場所
// Return	: 名前
//--------------------------------------------------------------------------------------------------
static std::string BaseName(const std::string *path)
{
	size_t top = path->find_last_of("/\\:");
	std::string name = (top == std::string::npos) ? *path : path->substr(top + 1);
	size_t dot = name.rfind('.');
	return ((dot == std::string::npos) ? name : name.substr(0, dot));
}
//--------------------------------------------------------------------------------------------------
// TakeValue
// Desc		: オプションの後ろに付いた値を取り出す。何も付いていなければ、次の引数
// Param	: 引数
//			: 今の番号。次を使ったら進める
//			: オプションの長さ
//			: 格納先
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool TakeValue(const ARGS *args, size_t *index, size_t length, std::string *out)
{
	*out = (*args)[*index].substr(length);
	if (out->empty() && ((*index + 1) < args->size())) {
		(*index)++;
		*out = (*args)[*index];
	}
	return (!out->empty());
}
//--------------------------------------------------------------------------------------------------
// SetGoal
// Desc		: どこまで作るかを決める
// Param	: 結果
//			: どこまで
//			: オプションに付いていた、出力の名前。なければ空
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SetGoal(CCCOMMAND *cmd, CcGoal goal, const std::string &output)
{
	cmd->goal = goal;
	if (!output.empty()) {
		cmd->output = output;
	}
}
//--------------------------------------------------------------------------------------------------
// ParseOption
// Desc		: - で始まる引数を、1つ解釈する
// Param	: 引数
//			: 今の番号。次の引数も使ったら進める
//			: 結果
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ParseOption(const ARGS *args, size_t *index, CCCOMMAND *cmd, std::string *err)
{
	static const char *const Compiler[] = { "-O", "-q", "-u", "-x", "-w", "-W1", "-W2", "-W3" };
	const std::string a = (*args)[*index];
	std::string value;
	bool ok = true;
	for (size_t i = 0; i < sizeof(Compiler) / sizeof(Compiler[0]); i++) {
		if (a == Compiler[i]) {
			cmd->cArgs.push_back(a);
			cmd->noWarning = cmd->noWarning || (a == "-w");
			return (true);
		}
	}
	if (a == "-O2") {
		cmd->cArgs.push_back("-O");
	}
	else if (a == "-g") {
		cmd->debug = true;
	}
	else if (a == "-v") {
		cmd->verbose = true;
	}
	else if ((a == "-h") || (a == "-?")) {
		cmd->help = true;
	}
	else if ((a == "-fm") || StartsWith(&a, "-B")) {
		// 受け取るだけ 
	}
	else if (a == "-e") {
		SetGoal(cmd, CCGOAL_ASM_OUT, "");
	}
	else if (a == "-E") {
		SetGoal(cmd, CCGOAL_PRE_OUT, "");
	}
	else if (StartsWith(&a, "-AS") || StartsWith(&a, "-LK")) {
		value = a.substr(3);
		SplitWords(&value, (a[1] == 'A') ? &cmd->asArgs : &cmd->linkArgs);
	}
	else if (StartsWith(&a, "-c")) {
		SetGoal(cmd, CCGOAL_OBJECT, a.substr(2));
	}
	else if (StartsWith(&a, "-S")) {
		SetGoal(cmd, CCGOAL_ASM, a.substr(2));
	}
	else if (StartsWith(&a, "-P")) {
		SetGoal(cmd, CCGOAL_PRE, a.substr(2));
	}
	else if (StartsWith(&a, "-D") || StartsWith(&a, "-U") || StartsWith(&a, "-I")) {
		ok = TakeValue(args, index, 2, &value);
		cmd->preArgs.push_back(a.substr(0, 2) + value);
	}
	else if (StartsWith(&a, "-o")) {
		ok = TakeValue(args, index, 2, &cmd->output);
	}
	else if (StartsWith(&a, "-l")) {
		ok = TakeValue(args, index, 2, &value);
		cmd->libs.push_back(value);
	}
	else if (StartsWith(&a, "-X")) {
		ok = TakeValue(args, index, 2, &cmd->start);
	}
	else {
		*err = "option not supported (" + a + ")";
		return (false);
	}
	if (!ok) {
		*err = "option needs a value (" + a + ")";
	}
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// ParseArgs
// Desc		: コマンドラインを解釈する
// Param	: 引数
//			: 結果の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ParseArgs(const ARGS *args, CCCOMMAND *cmd, std::string *err)
{
	ARGS all;
	if (!Expand(args, &all, 0, err)) {
		return (false);
	}
	cmd->goal = CCGOAL_LINK;
	cmd->verbose = false;
	cmd->help = args->empty();
	cmd->debug = false;
	cmd->noWarning = false;
	size_t sources = 0;
	for (size_t i = 0; i < all.size(); i++) {
		if ((all[i].size() >= 2) && (all[i][0] == '-')) {
			if (!ParseOption(&all, &i, cmd, err)) {
				return (false);
			}
			continue;
		}
		std::string ext = Extension(&all[i]);
		if ((ext != "c") && (ext != "s") && (ext != "o") && (ext != "a")) {
			*err = "illegal file name (" + all[i] + ")";
			return (false);
		}
		sources += ((ext == "c") || (ext == "s")) ? 1 : 0;
		cmd->files.push_back(all[i]);
	}
	if (cmd->help) {
		return (true);
	}
	if (cmd->files.empty()) {
		*err = "no source file";
		return (false);
	}
	if ((cmd->goal != CCGOAL_LINK) && !cmd->output.empty() && (sources > 1)) {
		*err = "one output file for two or more sources (" + cmd->output + ")";
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PrintUsage
// Desc		: 使い方を表示する
// Param	: 出力先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void PrintUsage(FILE *out)
{
	static const char *const Lines[] = {
		"Usage: huzcc [options] file [file...]",
		"	-o file		output file name (default a.ex)",
		"	-c[file]	make object file (.o) only",
		"	-S[file]	make assembler file (.s) only",
		"	-P[file]	make preprocessed file (.p) only",
		"	-e		assembler output to stdout",
		"	-E		preprocessed output to stdout",
		"	-Dname[=value]	define macro",
		"	-Uname		undefine macro",
		"	-Ipath		include path",
		"	-lname		link name.a (VLIB, ../lib)",
		"	-Xaddress	program address (hex, default 8000)",
		"	-O -O2		optimize",
		"	-q		merge same strings",
		"	-u		char is unsigned",
		"	-x		global variables are near",
		"	-W1..-W3	warning level",
		"	-w		no warning",
		"	-AS\"options\"	options for huzas",
		"	-LK\"options\"	options for huzlk",
		"	-v		show each step",
		"	@file		read options from file",
	};
	fprintf(out, "HUZCC Version %d.%d %s\n", HUZCC_VERSION_MAJOR, HUZCC_VERSION_MINOR, HUZCC_COPYRIGHT);
	for (size_t i = 0; i < sizeof(Lines) / sizeof(Lines[0]); i++) {
		fprintf(out, "%s\n", Lines[i]);
	}
}
//--------------------------------------------------------------------------------------------------
// Show
// Desc		: -v のとき、呼ぶツールと引数を表示する
// Param	: 状態
//			: ツールの名前
//			: 引数
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void Show(const CCCONTEXT *ctx, const char *tool, const ARGS *args)
{
	if (!ctx->cmd->verbose) {
		return;
	}
	fprintf(ctx->errOut, "%s", tool);
	for (size_t i = 0; i < args->size(); i++) {
		fprintf(ctx->errOut, " %s", (*args)[i].c_str());
	}
	fprintf(ctx->errOut, "\n");
}
//--------------------------------------------------------------------------------------------------
// TempPath
// Desc		: 途中のファイルの場所を作る。同時に2つ動かしても、重ならない
// Param	: ソースの場所
//			: 拡張子
// Return	: 場所
//--------------------------------------------------------------------------------------------------
static std::string TempPath(const std::string *source, const char *ext)
{
	static const char *const Names[] = { "TEMP", "TMP", "TMPDIR" };
	std::string folder;
	for (size_t i = 0; folder.empty() && (i < sizeof(Names) / sizeof(Names[0])); i++) {
		const char *value = getenv(Names[i]);
		folder = (value == nullptr) ? "" : value;
	}
#ifdef _WIN32
	int id = _getpid();
	folder = folder.empty() ? "." : folder;
#else
	int id = (int)getpid();
	folder = folder.empty() ? "/tmp" : folder;
#endif
	char last = folder[folder.size() - 1];
	if ((last != '/') && (last != '\\')) {
		folder += "/";
	}
	return (folder + "huzcc" + std::to_string(id) + "_" + BaseName(source) + ext);
}
//--------------------------------------------------------------------------------------------------
// Append
// Desc		: 引数を、後ろに足す
// Param	: 足すところ
//			: 足すもの
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void Append(ARGS *to, const ARGS *from)
{
	to->insert(to->end(), from->begin(), from->end());
}
//--------------------------------------------------------------------------------------------------
// Preprocess
// Desc		: 前処理をする
// Param	: 状態
//			: ソース
//			: 出力。空なら標準出力
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Preprocess(const CCCONTEXT *ctx, const std::string *source, const std::string *output)
{
	ARGS args = ctx->cmd->preArgs;
	args.push_back(*source);
	if (!output->empty()) {
		args.push_back(*output);
	}
	Show(ctx, "huzcp", &args);
	return (cp::run(&args, ctx->out, ctx->errOut) == 0);
}
//--------------------------------------------------------------------------------------------------
// Compile
// Desc		: 前処理とコンパイルをする
// Param	: 状態
//			: ソース
//			: 出力。空なら標準出力
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Compile(const CCCONTEXT *ctx, const std::string *source, const std::string *output)
{
	std::string temp = TempPath(source, ".p");
	bool ok = Preprocess(ctx, source, &temp);
	if (ok) {
		ARGS args = ctx->cmd->cArgs;
		args.push_back(temp);
		if (!output->empty()) {
			args.push_back(*output);
		}
		Show(ctx, "huzc", &args);
		ok = (c::run(&args, ctx->out, ctx->errOut) == 0);
	}
	remove(temp.c_str());
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// Assemble
// Desc		: アセンブルする
// Param	: 状態
//			: ソース（.s）
//			: 出力
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Assemble(const CCCONTEXT *ctx, const std::string *source, const std::string *output)
{
	ARGS args = ctx->cmd->asArgs;
	args.push_back("-u");
	args.push_back("-z");
	args.push_back("-o");
	args.push_back(*output);
	args.push_back(*source);
	Show(ctx, "huzas", &args);
	return (as::run(&args, stdin, ctx->out, ctx->errOut) == 0);
}
//--------------------------------------------------------------------------------------------------
// Build
// Desc		: ファイルを1つ、必要なところまで作る
// Param	: 状態
//			: ファイル
//			: できた .o の格納先。.o と .a は、そのまま
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Build(const CCCONTEXT *ctx, const std::string *file, std::string *object)
{
	const CCCOMMAND *cmd = ctx->cmd;
	std::string ext = Extension(file);
	std::string none;
	*object = *file;
	if ((ext != "c") && ((ext != "s") || ((cmd->goal != CCGOAL_LINK) && (cmd->goal != CCGOAL_OBJECT)))) {
		// これ以上、することがない 
		return (true);
	}
	std::string named = (cmd->goal == CCGOAL_LINK) ? none : cmd->output;
	switch (cmd->goal) {
	case CCGOAL_PRE_OUT:
		return (Preprocess(ctx, file, &none));
	case CCGOAL_ASM_OUT:
		return (Compile(ctx, file, &none));
	case CCGOAL_PRE:
		named = named.empty() ? (BaseName(file) + ".p") : named;
		return (Preprocess(ctx, file, &named));
	case CCGOAL_ASM:
		named = named.empty() ? (BaseName(file) + ".s") : named;
		return (Compile(ctx, file, &named));
	default:
		break;
	}
	*object = named.empty() ? (BaseName(file) + ".o") : named;
	if (ext == "s") {
		return (Assemble(ctx, file, object));
	}
	std::string temp = TempPath(file, ".s");
	bool ok = Compile(ctx, file, &temp);
	if (ok) {
		ok = Assemble(ctx, &temp, object);
		if (!ok) {
			fprintf(ctx->errOut, "huzcc: assembler error in the code made from %s (use -S to see it)\n", file->c_str());
		}
	}
	remove(temp.c_str());
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// FindLibrary
// Desc		: -l の名前から、ファイルを探す
// Param	: 名前
//			: 格納先
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool FindLibrary(const std::string *name, std::string *path)
{
	const char *value = getenv("VLIB");
	std::string folders = std::string((value == nullptr) ? "." : value) + ";" + toolhome::folder("lib") + ";";
	size_t top = 0;
	for (size_t end = folders.find(';'); end != std::string::npos; end = folders.find(';', top)) {
		std::string folder = folders.substr(top, end - top);
		top = end + 1;
		// 大文字と小文字を区別するところでも、.A を見つける 
		for (int i = 0; !folder.empty() && (i < 2); i++) {
			*path = folder + "/" + *name + ((i == 0) ? ".a" : ".A");
			FILE *fp = fopen(path->c_str(), "rb");
			if (fp != nullptr) {
				fclose(fp);
				return (true);
			}
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// FileName
// Desc		: フォルダーを取った名前（小文字）
// Param	: 場所
// Return	: 名前
//--------------------------------------------------------------------------------------------------
static std::string FileName(const std::string *path)
{
	size_t top = path->find_last_of("/\\:");
	std::string name = (top == std::string::npos) ? *path : path->substr(top + 1);
	for (size_t i = 0; i < name.size(); i++) {
		name[i] = (char)tolower((u8)name[i]);
	}
	return (name);
}
//--------------------------------------------------------------------------------------------------
// FileExists
// Desc		: ファイルがあるか
// Param	: 場所
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool FileExists(const std::string *path)
{
	FILE *fp = fopen(path->c_str(), "rb");
	if (fp == nullptr) {
		return (false);
	}
	fclose(fp);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// AddStartup
// Desc		: 起動コードが書いていなければ、配ったフォルダーのものを、先頭に付ける。なければ、警告を出す
// Param	: 状態
//			: .o と .a
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void AddStartup(const CCCONTEXT *ctx, ARGS *objects)
{
	const CCCOMMAND *cmd = ctx->cmd;
	if (Extension(&cmd->files[0]) != "c") {
		return;
	}
	for (size_t i = 0; i < cmd->linkArgs.size(); i++) {
		// 起動コードが、-LK のほうに書いてあるかもしれない 
		if ((cmd->linkArgs[i][0] == '@') || (Extension(&cmd->linkArgs[i]) == "o")) {
			return;
		}
	}
	bool hasStartup = false;	// 書いてあるが、最初ではない
	bool hasStack = false;
	for (size_t i = 0; i < objects->size(); i++) {
		std::string name = FileName(&(*objects)[i]);
		hasStartup = hasStartup || (name == "_startup.o");
		hasStack = hasStack || (name == "_stack.o");
	}
	std::string lib = toolhome::folder("lib");
	std::string startup = lib + "/_startup.o";
	std::string stack = lib + "/_stack.o";
	if (!hasStartup && !lib.empty() && FileExists(&startup) && (hasStack || FileExists(&stack))) {
		if (!hasStack) {
			objects->insert(objects->begin(), stack);
		}
		objects->insert(objects->begin(), startup);
		return;
	}
	if (!cmd->noWarning) {
		fprintf(ctx->errOut, "huzcc: warning: no startup code before %s (write _startup.o and _stack.o first)\n", cmd->files[0].c_str());
	}
}
//--------------------------------------------------------------------------------------------------
// Link
// Desc		: リンクする
// Param	: 状態
//			: .o と .a
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Link(const CCCONTEXT *ctx, const ARGS *objects)
{
	const CCCOMMAND *cmd = ctx->cmd;
	ARGS args = cmd->linkArgs;
	std::string output = cmd->output.empty() ? "a.ex" : cmd->output;
	if (Extension(&output).empty()) {
		output += ".ex";
	}
	if (!cmd->start.empty()) {
		args.push_back("-p");
		args.push_back("cseg," + cmd->start);
	}
	args.push_back("-o");
	args.push_back(output);
	Append(&args, objects);
	for (size_t i = 0; i < cmd->libs.size(); i++) {
		std::string path;
		if (!FindLibrary(&cmd->libs[i], &path)) {
			fprintf(ctx->errOut, "huzcc: library not found (%s.a)\n", cmd->libs[i].c_str());
			return (false);
		}
		args.push_back(path);
	}
	Show(ctx, "huzlk", &args);
	return (lk::run(&args, ctx->out, ctx->errOut) == 0);
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 実行する
// Param	: 引数
//			: 通常の出力
//			: エラーの出力
// Return	: エラーがなければ 0、あれば 1
//--------------------------------------------------------------------------------------------------
int run(const std::vector<std::string> *args, FILE *out, FILE *errOut)
{
	CCCOMMAND cmd;
	std::string err;
	if (!ParseArgs(args, &cmd, &err)) {
		fprintf(errOut, "huzcc: %s\n", err.c_str());
		return (1);
	}
	if (cmd.help) {
		PrintUsage(errOut);
		return (0);
	}
	if (cmd.debug) {
		fprintf(errOut, "huzcc: warning: -g is not supported yet\n");
	}
	CCCONTEXT ctx = { &cmd, out, errOut };
	ARGS objects;
	bool ok = true;
	for (size_t i = 0; i < cmd.files.size(); i++) {
		// 1つにエラーがあっても、残りのエラーも出す 
		std::string object;
		ok = Build(&ctx, &cmd.files[i], &object) && ok;
		for (size_t k = 0; k < objects.size(); k++) {
			if ((objects[k] == object) && (object != cmd.files[i])) {
				fprintf(errOut, "huzcc: two sources make the same file (%s)\n", object.c_str());
				ok = false;
			}
		}
		objects.push_back(object);
	}
	if (ok && (cmd.goal == CCGOAL_LINK)) {
		AddStartup(&ctx, &objects);
		ok = Link(&ctx, &objects);
	}
	return (ok ? 0 : 1);
}

}	// cc
}	// c62dev
