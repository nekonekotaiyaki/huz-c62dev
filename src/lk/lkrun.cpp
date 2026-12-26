//--------------------------------------------------------------------------------------------------
// File		: lkrun.cpp
// Desc		: huzlk の実行
//--------------------------------------------------------------------------------------------------
#include "lkrun.h"
#include <string.h>
#include <time.h>
#include "cmdline.h"
#include "linker.h"
#include "mapfile.h"
#include "version.h"

using namespace c62dev::hufile;

namespace c62dev {
namespace lk {

//--------------------------------------------------------------------------------------------------
// ReadAll
// Desc		: ファイルを全部読む
// Param	: パス
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadAll(const std::string *path, std::vector<u8> *out)
{
	FILE *fp = fopen(path->c_str(), "rb");
	if (fp == nullptr) {
		return (false);
	}
	u8 buf[4096];
	size_t n;
	out->clear();
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		out->insert(out->end(), buf, buf + n);
	}
	bool ok = (ferror(fp) == 0);
	fclose(fp);
	return (ok);
}
//--------------------------------------------------------------------------------------------------
// ReadText
// Desc		: インダイレクトファイルを読む（LKReadTextFunc）
//--------------------------------------------------------------------------------------------------
static bool ReadText(const std::string *path, std::string *text, void *user)
{
	(void)user;
	std::vector<u8> bin;
	if (!ReadAll(path, &bin)) {
		return (false);
	}
	text->assign(bin.begin(), bin.end());
	return (true);
}
//--------------------------------------------------------------------------------------------------
// DefaultOutput
// Desc		: -o がないときの出力名（最初の入力の拡張子を、形式の拡張子にする）
//--------------------------------------------------------------------------------------------------
static std::string DefaultOutput(const std::string &first, const char *ext)
{
	size_t slash = first.find_last_of("/\\");
	size_t dot = first.find_last_of('.');
	if ((dot == std::string::npos) || ((slash != std::string::npos) && (dot < slash))) {
		return (first + ext);
	}
	return (first.substr(0, dot) + ext);
}
//--------------------------------------------------------------------------------------------------
// printBanner
// Desc		: タイトル（バージョンと著作権）を出力する
// Param	: 出力先
//--------------------------------------------------------------------------------------------------
void printBanner(FILE *out)
{
	fprintf(out, "HUZLK Version %d.%d %s\n", HUZLK_VERSION_MAJOR, HUZLK_VERSION_MINOR, HUZLK_COPYRIGHT);
}
//--------------------------------------------------------------------------------------------------
// printUsage
// Desc		: 使い方を出力する（並びと書式は fxlk の使い方表示に合わせる。未対応は行末に印を付ける）
// Param	: 出力先
//			: プログラム名
//--------------------------------------------------------------------------------------------------
void printUsage(FILE *out, const char *prog)
{
	fprintf(out, "Usage: %s [options] file [file...]\n", prog);
	fprintf(out, "\t@file\t\t\tindirect file\n");
	fprintf(out, "\t-S nn\t\t\tmaximum segment count (default 64)\n");
	fprintf(out, "\t-s file\t\t\tlink symbol only (not supported)\n");
	fprintf(out, "\t-o file\t\t\toutput file name\n");
	fprintf(out, "\t-l path\t\t\tinput file path\n");
	fprintf(out, "\t-n\t\t\tdebug status not output\n");
	fprintf(out, "\t-v\t\t\tverbose mode\n");
	fprintf(out, "\t-p segname,adr[,len]\tset segment start address\n");
	fprintf(out, "\t-P[adr]\t\t\tset object start address (not supported)\n");
	fprintf(out, "\t-m[file]\t\toutput mapfile\n");
	fprintf(out, "\t-M[file]\t\toutput motorola S format\n");
	fprintf(out, "\t-b[file]\t\toutput bx file\n");
	fprintf(out, "\t-B[file]\t\toutput bin file\n");
	fprintf(out, "\t-H[file]\t\toutput hex file\n");
	fprintf(out, "\t-y[file]\t\toutput sym file\n");
	fprintf(out, "\t-e[mode]\t\tmemory saving mode(1-3) (not supported)\n");
	fprintf(out, "\t-r\t\t\tmake relocatable object (not supported)\n");
	fprintf(out, "\t-I\t\t\tignore address overlap error\n");
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 実行する
// Param	: 引数
//			: 通常の出力
//			: エラーの出力
// Return	: 成功なら 0、失敗なら 1
//--------------------------------------------------------------------------------------------------
int run(const std::vector<std::string> *args, FILE *out, FILE *errOut)
{
	LKCOMMAND cmd;
	std::string err;
	if (!parseCommandLine(args, ReadText, nullptr, &cmd, &err)) {
		fprintf(errOut, "huzlk: %s\n", err.c_str());
		return (1);
	}

	std::vector<LKOBJECT> objs;
	std::vector<LKLIBRARY> libs;
	for (size_t i = 0; i < cmd.inputs.size(); i++) {
		std::vector<u8> bin;
		if (!ReadAll(&cmd.inputs[i], &bin)) {
			fprintf(errOut, "huzlk: %s: file not found\n", cmd.inputs[i].c_str());
			return (1);
		}
		if ((bin.size() >= 8) && (memcmp(bin.data(), "HuOBJ001", 8) == 0)) {
			LKOBJECT o;
			o.name = cmd.inputs[i];
			if (!load(bin.data(), bin.size(), &o.file, &err)) {
				fprintf(errOut, "huzlk: %s: %s\n", cmd.inputs[i].c_str(), err.c_str());
				return (1);
			}
			objs.push_back(o);
		}
		else if ((bin.size() >= 8) && (memcmp(bin.data(), "HuLIB001", 8) == 0)) {
			LKLIBRARY l;
			l.name = cmd.inputs[i];
			l.after = objs.size();
			if (!loadLib(bin.data(), bin.size(), &l.lib, &err)) {
				fprintf(errOut, "huzlk: %s: %s\n", cmd.inputs[i].c_str(), err.c_str());
				return (1);
			}
			libs.push_back(l);
		}
		else {
			fprintf(errOut, "huzlk: %s: illegal object file\n", cmd.inputs[i].c_str());
			return (1);
		}
	}
	if (objs.empty()) {
		fprintf(errOut, "huzlk: no object file\n");
		return (1);
	}

	cmd.config.stamp = (u32)time(nullptr);
	HUFILE ex;
	LKINFO info;
	if (!link(&objs, &libs, &cmd.config, &ex, &err, &info)) {
		fprintf(errOut, "huzlk: %s\n", err.c_str());
		return (1);
	}
	std::vector<u8> bin;
	bool made = (cmd.format == LKFORMAT_EX) ? save(&ex, &bin, &err) : makeOutput(&ex, cmd.format, &bin, &err);
	if (!made) {
		fprintf(errOut, "huzlk: %s\n", err.c_str());
		return (1);
	}
	std::string path = cmd.formatPath;
	if (path.empty()) {
		path = cmd.outputPath.empty() ? DefaultOutput(cmd.inputs[0], formatExtension(cmd.format)) : cmd.outputPath;
	}
	FILE *fp = fopen(path.c_str(), "wb");
	if ((fp == nullptr) || (fwrite(bin.data(), 1, bin.size(), fp) != bin.size())) {
		if (fp != nullptr) {
			fclose(fp);
		}
		fprintf(errOut, "huzlk: file can't create (%s)\n", path.c_str());
		return (1);
	}
	if (fclose(fp) != 0) {
		fprintf(errOut, "huzlk: file can't create (%s)\n", path.c_str());
		return (1);
	}

	// マップ、シンボルファイル（出力ファイルとは別に、追加で書く） 
	for (int k = 0; k < 2; k++) {
		if (!(k ? cmd.sym : cmd.map)) {
			continue;
		}
		std::string p = k ? cmd.symPath : cmd.mapPath;
		if (p.empty()) {
			p = DefaultOutput(path, k ? ".sym" : ".map");
		}
		std::vector<u8> data = k ? makeSymbolFile(&info) : makeMap(&info, &ex);
		FILE *f = fopen(p.c_str(), "wb");
		bool ok = (f != nullptr) && (fwrite(data.data(), 1, data.size(), f) == data.size());
		if (f != nullptr) {
			ok = (fclose(f) == 0) && ok;
		}
		if (!ok) {
			fprintf(errOut, "huzlk: file can't create (%s)\n", p.c_str());
			return (1);
		}
	}

	if (cmd.verbose) {
		fprintf(out, "%-16s %-8s %-8s %-8s\n", "segment", "start", "end", "length");
		for (size_t i = 0; i < ex.segments.size(); i++) {
			const HUSEGMENT *s = &ex.segments[i];
			fprintf(out, "%-16s %08X %08X %08X\n", s->name.c_str(), s->address, s->address + s->size - (s->size ? 1 : 0), s->size);
		}
	}
	return (0);
}

}	// lk
}	// c62dev
