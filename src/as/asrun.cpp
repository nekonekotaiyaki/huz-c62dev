//--------------------------------------------------------------------------------------------------
// File		: asrun.cpp
// Desc		: huzas の実行
//--------------------------------------------------------------------------------------------------
#include "asrun.h"
#include <time.h>
#include "assembler.h"
#include "version.h"

using namespace c62dev::hufile;

namespace c62dev {
namespace as {

// コマンドラインの解釈の結果
struct ASCOMMAND {
	std::string	input;		// 空なら、標準入力
	std::string	output;		// 空なら、指定なし
	bool		fromStdin;
	bool		help;
	std::vector<std::string>	paths;		// -i
	ASCONFIG	config;
};

//--------------------------------------------------------------------------------------------------
// ReadAll
// Desc		: 終わりまで読む
// Param	: ファイル
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadAll(FILE *fp, std::string *out)
{
	char buf[4096];
	size_t n;
	out->clear();
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		out->append(buf, n);
	}
	return (ferror(fp) == 0);
}
//--------------------------------------------------------------------------------------------------
// ReadInclude
// Desc		: .include などのファイルを読む（ASReadFunc）。今のフォルダー、-i のフォルダーの順に探す
// Param	: 名前
//			: 格納先
//			: コマンドラインの解釈の結果（ASCOMMAND）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadInclude(const std::string *name, std::string *data, void *user)
{
	const std::vector<std::string> *paths = &((const ASCOMMAND *)user)->paths;
	for (size_t i = 0; i <= paths->size(); i++) {
		std::string path = (i == 0) ? *name : ((*paths)[i - 1] + "/" + *name);
		for (size_t k = 0; k < path.size(); k++) {
			path[k] = (path[k] == '\\') ? '/' : path[k];
		}
		FILE *fp = fopen(path.c_str(), "rb");
		if (fp == nullptr) {
			continue;
		}
		bool ok = ReadAll(fp, data);
		fclose(fp);
		if (ok) {
			return (true);
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// IsSymbol
// Desc		: シンボルの名前に使えるか
// Param	: 名前
// Return	: 使えるなら true
//--------------------------------------------------------------------------------------------------
static bool IsSymbol(const std::string *name)
{
	ASCURSOR cur = {};
	std::string word;
	cur.text = name;
	return (readName(&cur, &word) && (word == *name));
}
//--------------------------------------------------------------------------------------------------
// DefaultOutput
// Desc		: -o がないときの出力名（ソースの拡張子を .o にする）
// Param	: ソースの名前
// Return	: 出力の名前
//--------------------------------------------------------------------------------------------------
static std::string DefaultOutput(const std::string &input)
{
	size_t slash = input.find_last_of("/\\");
	size_t dot = input.find_last_of('.');
	if ((dot == std::string::npos) || ((slash != std::string::npos) && (dot < slash))) {
		return (input + ".o");
	}
	return (input.substr(0, dot) + ".o");
}
//--------------------------------------------------------------------------------------------------
// ParseArgs
// Desc		: コマンドラインを解釈する
// Param	: 引数
//			: 結果の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ParseArgs(const std::vector<std::string> *args, ASCOMMAND *cmd, std::string *err)
{
	cmd->fromStdin = false;
	cmd->help = false;
	initConfig(&cmd->config);
	cmd->config.readFile = ReadInclude;
	cmd->config.user = cmd;
	for (size_t i = 0; i < args->size(); i++) {
		const std::string *a = &(*args)[i];
		if ((a->size() < 2) || ((*a)[0] != '-')) {
			if (!cmd->input.empty()) {
				*err = "too many files (" + *a + ")";
				return (false);
			}
			cmd->input = *a;
			continue;
		}
		char kind = (*a)[1];
		if ((kind == 'o') || (kind == 'i') || (kind == 'd')) {
			std::string value = a->substr(2);
			if (value.empty()) {
				if ((i + 1) >= args->size()) {
					*err = std::string("no name for -") + kind;
					return (false);
				}
				i++;
				value = (*args)[i];
			}
			if (kind == 'o') {
				cmd->output = value;
			}
			else if (kind == 'i') {
				cmd->paths.push_back(value);
			}
			else {
				if (!IsSymbol(&value)) {
					*err = "illegal symbol name (" + value + ")";
					return (false);
				}
				cmd->config.defines.push_back(value);
			}
			continue;
		}
		if (*a == "-u") {
			cmd->config.undefExtern = true;
		}
		else if (*a == "-z") {
			cmd->config.longBranch = true;
		}
		else if (*a == "-e") {
			cmd->config.noEscape = true;
		}
		else if ((*a == "-s") || (*a == "-S")) {
			cmd->fromStdin = true;
		}
		else if ((*a == "-h") || (*a == "-?")) {
			cmd->help = true;
		}
		else {
			*err = "option not supported (" + *a + ")";
			return (false);
		}
	}
	if (!cmd->help && (cmd->input.empty() != cmd->fromStdin)) {
		*err = cmd->fromStdin ? "both -s and a source file" : "no source file";
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// printBanner
// Desc		: タイトル（バージョンと著作権）を出力する
// Param	: 出力先
//--------------------------------------------------------------------------------------------------
void printBanner(FILE *out)
{
	fprintf(out, "HUZAS Version %d.%d %s\n", HUZAS_VERSION_MAJOR, HUZAS_VERSION_MINOR, HUZAS_COPYRIGHT);
}
//--------------------------------------------------------------------------------------------------
// printUsage
// Desc		: 使い方を出力する（並びは fxas の使い方表示に合わせる。未対応は行末に印を付ける）
// Param	: 出力先
//			: プログラム名
//--------------------------------------------------------------------------------------------------
void printUsage(FILE *out, const char *prog)
{
	fprintf(out, "Usage: %s [options] file\n", prog);
	fprintf(out, "\t-o file\t\toutput file name\n");
	fprintf(out, "\t-i path\t\tset include path\n");
	fprintf(out, "\t-z\t\toptimize jump\n");
	fprintf(out, "\t-d symbol\tdefine symbol\n");
	fprintf(out, "\t-x\t\tlocal symbol output (not supported)\n");
	fprintf(out, "\t-g\t\toutput debug status (not supported)\n");
	fprintf(out, "\t-e\t\tstring escape character skip\n");
	fprintf(out, "\t-u\t\tundefine symbol external\n");
	fprintf(out, "\t-s\t\tinput from stdin\n");
	fprintf(out, "\t-p[file]\toutput prn file (not supported)\n");
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 実行する
// Param	: 引数
//			: 標準入力（-s のとき）
//			: 通常の出力
//			: エラーの出力
// Return	: 成功なら 0、失敗なら 1
//--------------------------------------------------------------------------------------------------
int run(const std::vector<std::string> *args, FILE *in, FILE *out, FILE *errOut)
{
	ASCOMMAND cmd;
	std::string err;
	if (!ParseArgs(args, &cmd, &err)) {
		fprintf(errOut, "huzas: %s\n", err.c_str());
		return (1);
	}
	if (cmd.help) {
		printBanner(out);
		printUsage(out, "huzas");
		return (0);
	}

	std::string source;
	std::string name = cmd.fromStdin ? "stdin" : cmd.input;
	FILE *fp = cmd.fromStdin ? in : fopen(cmd.input.c_str(), "rb");
	bool ok = (fp != nullptr) && ReadAll(fp, &source);
	if ((fp != nullptr) && !cmd.fromStdin) {
		fclose(fp);
	}
	if (!ok) {
		fprintf(errOut, "huzas: %s: file not found\n", name.c_str());
		return (1);
	}

	cmd.config.stamp = (u32)time(nullptr);
	Assembler assembler;
	HUFILE obj;
	if (!assembler.assemble(&source, &cmd.config, &obj)) {
		const std::vector<ASERROR> *errors = assembler.errors();
		for (size_t i = 0; i < errors->size(); i++) {
			const ASERROR *e = &(*errors)[i];
			fprintf(errOut, "\"%s\", line %u: %s error\n", e->file.empty() ? name.c_str() : e->file.c_str(), e->line, e->message.c_str());
			if (!e->source.empty()) {
				fprintf(errOut, "%s\n", e->source.c_str());
			}
		}
		fprintf(errOut, "%u fatal error(s)\n", (u32)errors->size());
		return (1);
	}

	std::vector<u8> bin;
	if (!save(&obj, &bin, &err)) {
		fprintf(errOut, "huzas: %s\n", err.c_str());
		return (1);
	}
	std::string path = !cmd.output.empty() ? cmd.output : (cmd.fromStdin ? std::string("TMP.O") : DefaultOutput(cmd.input));
	if (path == cmd.input) {
		fprintf(errOut, "huzas: output file is the source file (%s)\n", path.c_str());
		return (1);
	}
	fp = fopen(path.c_str(), "wb");
	ok = (fp != nullptr) && (fwrite(bin.data(), 1, bin.size(), fp) == bin.size());
	if (fp != nullptr) {
		ok = (fclose(fp) == 0) && ok;
	}
	if (!ok) {
		fprintf(errOut, "huzas: file can't create (%s)\n", path.c_str());
		return (1);
	}
	return (0);
}

}	// as
}	// c62dev
