//--------------------------------------------------------------------------------------------------
// File		: cprun.cpp
// Desc		: huzcp の実行
//--------------------------------------------------------------------------------------------------
#include "cprun.h"
#include <stdlib.h>
#include <time.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "lib/toolhome/toolhome.h"
#include "preproc.h"
#include "version.h"

namespace c62dev {
namespace cp {

struct CPCOMMAND {
	std::string	input;
	std::string	output;		// 空なら標準出力
	bool		help;
	bool		version;
	CPCONFIG	config;
};

//--------------------------------------------------------------------------------------------------
// ReadFile
// Desc		: ファイルを全部読む（CPReadFunc）。
//			:  は、フォルダーの区切りとして扱う
// Param	: 場所
//			: 格納先
//			: （使わない）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadFile(const std::string *path, std::string *data, void *user)
{
	(void)user;
	std::string name = *path;
	for (size_t i = 0; i < name.size(); i++) {
		name[i] = (name[i] == '\\') ? '/' : name[i];
	}
	FILE *fp = fopen(name.c_str(), "rb");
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
// AddPaths
// Desc		: ; で区切ったフォルダーを足す
// Param	: 環境変数の値
//			: 格納先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void AddPaths(const char *text, std::vector<std::string> *paths)
{
	std::string path;
	for (const char *p = text; ; p++) {
		if ((*p != ';') && (*p != 0)) {
			path.push_back(*p);
			continue;
		}
		if (!path.empty()) {
			paths->push_back(path);
			path.clear();
		}
		if (*p == 0) {
			return;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// SetDate
// Desc		: __DATE__ と __TIME__ を、今の日時にする
// Param	: 設定
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SetDate(CPCONFIG *config)
{
	static const char *const Months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	time_t now = time(nullptr);
	const struct tm *t = localtime(&now);
	char buf[64];
	if (t == nullptr) {
		return;
	}
	snprintf(buf, sizeof(buf), "%s %2d %d", Months[t->tm_mon], t->tm_mday, t->tm_year + 1900);
	config->date = buf;
	snprintf(buf, sizeof(buf), "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
	config->time = buf;
}
//--------------------------------------------------------------------------------------------------
// ParseArgs
// Desc		: コマンドラインを解釈する
// Param	: 引数
//			: 結果の格納先
//			: エラーの理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ParseArgs(const std::vector<std::string> *args, CPCOMMAND *cmd, std::string *err)
{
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
			continue;
		}
		char kind = (*a)[1];
		if ((kind == 'D') || (kind == 'U') || (kind == 'I')) {
			std::string value = a->substr(2);
			if (value.empty() && ((i + 1) < args->size())) {
				i++;
				value = (*args)[i];
			}
			if (value.empty()) {
				*err = std::string("no name for -") + kind;
				return (false);
			}
			if (kind == 'I') {
				cmd->config.paths.push_back(value);
			}
			else {
				CPDEFINE d = { (kind == 'U'), value };
				cmd->config.defines.push_back(d);
			}
		}
		else if (*a == "-P") {
			cmd->config.noMarker = true;
		}
		else if ((*a == "-v") || (*a == "-Vv")) {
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
// PrintBanner
// Desc		: バージョンと著作権を表示する
// Param	: 出力先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void PrintBanner(FILE *out)
{
	fprintf(out, "HUZCP Version %d.%d %s\n", HUZCP_VERSION_MAJOR, HUZCP_VERSION_MINOR, HUZCP_COPYRIGHT);
}
//--------------------------------------------------------------------------------------------------
// PrintUsage
// Desc		: 使い方を表示する
// Param	: 出力先
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void PrintUsage(FILE *out)
{
	fprintf(out, "Usage: huzcp [options] file [output file]\n");
	fprintf(out, "\t-Dxx[=yy]\tdefine macro\n");
	fprintf(out, "\t-Uxxx\t\tundefine macro\n");
	fprintf(out, "\t-Ixxx\t\tinclude path\n");
	fprintf(out, "\t-P\t\tno line number output\n");
	fprintf(out, "\t-v\t\tversion\n");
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
	CPCOMMAND cmd;
	std::string err;
	if (!ParseArgs(args, &cmd, &err)) {
		fprintf(errOut, "huzcp: %s\n", err.c_str());
		return (1);
	}
	if (cmd.help || cmd.version) {
		// 標準出力は、処理した結果が出るところなので、使わない 
		PrintBanner(errOut);
		if (cmd.help) {
			PrintUsage(errOut);
		}
		if (cmd.help || cmd.input.empty()) {
			return (0);
		}
	}
	std::string source;
	if (!ReadFile(&cmd.input, &source, nullptr)) {
		fprintf(errOut, "huzcp: %s: file not found\n", cmd.input.c_str());
		return (1);
	}
	const char *env = getenv("VINCLUDE");
	if (env != nullptr) {
		AddPaths(env, &cmd.config.paths);
	}
	std::string include = toolhome::folder("include");
	if (!include.empty()) {
		cmd.config.paths.push_back(include);
	}
	cmd.config.readFile = ReadFile;
	cmd.config.version = std::to_string(HUZCP_VERSION_MAJOR) + "." + std::to_string(HUZCP_VERSION_MINOR);
	SetDate(&cmd.config);

	Preprocessor preprocessor;
	std::string text;
	bool ok = preprocessor.run(&cmd.input, &source, &cmd.config, &text);
	const std::vector<CPERROR> *errors = preprocessor.errors();
	for (size_t i = 0; i < errors->size(); i++) {
		const CPERROR *e = &(*errors)[i];
		fprintf(errOut, "\"%s\", line %u: %s: %s\n", e->file.c_str(), (unsigned)e->line, e->warning ? "warning" : "error", e->message.c_str());
	}
	if (!ok) {
		return (1);
	}
	if (cmd.output.empty()) {
#ifdef _WIN32
		// 改行が CR LF に変わらないようにする 
		fflush(out);
		_setmode(_fileno(out), _O_BINARY);
#endif
		return ((fwrite(text.data(), 1, text.size(), out) == text.size()) ? 0 : 1);
	}
	if (cmd.output == cmd.input) {
		fprintf(errOut, "huzcp: output file is the source file (%s)\n", cmd.output.c_str());
		return (1);
	}
	FILE *fp = fopen(cmd.output.c_str(), "wb");
	ok = (fp != nullptr) && (fwrite(text.data(), 1, text.size(), fp) == text.size());
	if (fp != nullptr) {
		ok = (fclose(fp) == 0) && ok;
	}
	if (!ok) {
		fprintf(errOut, "huzcp: file can't create (%s)\n", cmd.output.c_str());
		return (1);
	}
	return (0);
}

}	// cp
}	// c62dev
