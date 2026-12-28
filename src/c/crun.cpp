//--------------------------------------------------------------------------------------------------
// File		: crun.cpp
// Desc		: huzc の実行
//--------------------------------------------------------------------------------------------------
#include "crun.h"
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "dump.h"
#include "emit.h"
#include "parser.h"
#include "version.h"

namespace c62dev {
namespace c {

struct CCOMMAND {
	std::string	input;
	std::string	output;		// 空なら標準出力
	u32			level;
	bool		tree;
	bool		help;
	bool		version;
	CCONFIG		config;
};

//--------------------------------------------------------------------------------------------------
// ReadFile
// Desc		: ファイルを全部読む
// Param	: 場所
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadFile(const std::string *path, std::string *data)
{
	FILE *fp = fopen(path->c_str(), "rb");
	if (fp == nullptr) {
		return (false);
	}
	char buf[4096];
	size_t n;
	data->clear();
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		data->append(buf, n);
	}
	bool ok = (ferror(fp) == 0);
	fclose(fp);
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
static bool ParseArgs(const std::vector<std::string> *args, CCOMMAND *cmd, std::string *err)
{
	cmd->level = 1;
	cmd->tree = false;
	cmd->help = false;
	cmd->version = false;
	initConfig(&cmd->config);
	for (size_t i = 0; i < args->size(); i++) {
		const std::string *a = &(*args)[i];
		if ((a->size() < 2) || ((*a)[0] != '-')) {
			if (!cmd->output.empty()) {
				*err = "too many files (" + *a + ")";
				return (false);
			}
			(cmd->input.empty() ? cmd->input : cmd->output) = *a;
		}
		else if ((a->size() == 3) && ((*a)[1] == 'W') && ((*a)[2] >= '1') && ((*a)[2] <= '3')) {
			cmd->level = (u32)((*a)[2] - '0');
		}
		else if (*a == "-w") {
			cmd->level = 0;
		}
		else if (*a == "-u") {
			cmd->config.unsignedChar = true;
		}
		else if (*a == "-x") {
			cmd->config.nearDefault = true;
		}
		else if (*a == "-q") {
			cmd->config.mergeStrings = true;
		}
		else if (*a == "-O") {
			cmd->config.optimize |= COPT_REGISTER;
		}
		else if (*a == "-T") {
			cmd->tree = true;
		}
		else if (*a == "-v") {
			cmd->version = true;
		}
		else if ((*a == "-h") || (*a == "-?")) {
			cmd->help = true;
		}
		else {
			*err = "option not supported (" + *a + ")";
			return (false);
		}
	}
	if (cmd->input.empty() && !cmd->help && !cmd->version) {
		*err = "no source file";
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
	fprintf(out, "Usage: huzc [options] file [output file]\n");
	fprintf(out, "\t-W1..-W3\twarning level\n");
	fprintf(out, "\t-w\t\tno warning\n");
	fprintf(out, "\t-u\t\tchar is unsigned\n");
	fprintf(out, "\t-x\t\tglobal variables are near\n");
	fprintf(out, "\t-O\t\toptimize\n");
	fprintf(out, "\t-q\t\tmerge same strings\n");
	fprintf(out, "\t-T\t\tprint syntax tree\n");
	fprintf(out, "\t-v\t\tversion\n");
}
//--------------------------------------------------------------------------------------------------
// WriteFile
// Desc		: 結果を書く
// Param	: 場所。空なら標準出力
//			: 中身
//			: 標準出力
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool WriteFile(const std::string *path, const std::string *data, FILE *out)
{
	if (path->empty()) {
#ifdef _WIN32
		// 改行が CR LF に変わらないようにする 
		fflush(out);
		_setmode(_fileno(out), _O_BINARY);
#endif
		return (fwrite(data->data(), 1, data->size(), out) == data->size());
	}
	FILE *fp = fopen(path->c_str(), "wb");
	bool ok = (fp != nullptr) && (fwrite(data->data(), 1, data->size(), fp) == data->size());
	if (fp != nullptr) {
		ok = (fclose(fp) == 0) && ok;
	}
	return (ok);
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
	CCOMMAND cmd;
	std::string err;
	if (!ParseArgs(args, &cmd, &err)) {
		fprintf(errOut, "huzc: %s\n", err.c_str());
		return (1);
	}
	if (cmd.help || cmd.version) {
		fprintf(errOut, "HUZC Version %d.%d %s\n", HUZC_VERSION_MAJOR, HUZC_VERSION_MINOR, HUZC_COPYRIGHT);
		if (cmd.help) {
			PrintUsage(errOut);
		}
		if (cmd.help || cmd.input.empty()) {
			return (0);
		}
	}
	std::string source;
	if (!ReadFile(&cmd.input, &source)) {
		fprintf(errOut, "huzc: %s: file not found\n", cmd.input.c_str());
		return (1);
	}
	UNIT unit;
	MessageList messages;
	unit.files.push_back(cmd.input);
	messages.setLevel(cmd.level);
	Parser parser(&unit, &messages);
	std::string text;
	bool ok = parser.run(&source, &cmd.config);
	if (ok && cmd.tree) {
		text = dumpUnit(&unit);
	}
	else if (ok) {
		Emitter emitter(&unit, &messages);
		ok = emitter.run(&text, cmd.config.mergeStrings);
	}
	const std::vector<CMESSAGE> *list = messages.messages();
	for (size_t i = 0; i < list->size(); i++) {
		const CMESSAGE *m = &(*list)[i];
		fprintf(errOut, "\"%s\", line %u: %s %u: %s\n", m->file.c_str(), (unsigned)m->line, m->warning ? "warning" : "error", (unsigned)m->number, m->text.c_str());
	}
	if (!ok) {
		return (1);
	}
	if (cmd.output == cmd.input) {
		fprintf(errOut, "huzc: output file is the source file (%s)\n", cmd.output.c_str());
		return (1);
	}
	if (!WriteFile(&cmd.output, &text, out)) {
		fprintf(errOut, "huzc: file can't create (%s)\n", cmd.output.c_str());
		return (1);
	}
	return (0);
}

}	// c
}	// c62dev
