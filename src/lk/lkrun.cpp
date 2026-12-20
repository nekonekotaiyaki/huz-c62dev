//--------------------------------------------------------------------------------------------------
// File		: lkrun.cpp
// Desc		: huzlk の実行
//--------------------------------------------------------------------------------------------------
#include "lkrun.h"
#include <string.h>
#include <time.h>
#include "cmdline.h"
#include "linker.h"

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
// Desc		: -o がないときの出力名（最初の入力の拡張子を .ex にする）
//--------------------------------------------------------------------------------------------------
static std::string DefaultOutput(const std::string &first)
{
	size_t slash = first.find_last_of("/\\");
	size_t dot = first.find_last_of('.');
	if ((dot == std::string::npos) || ((slash != std::string::npos) && (dot < slash))) {
		return (first + ".ex");
	}
	return (first.substr(0, dot) + ".ex");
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
			fprintf(errOut, "huzlk: ファイルが読めない: %s\n", cmd.inputs[i].c_str());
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
			if (!loadLib(bin.data(), bin.size(), &l.lib, &err)) {
				fprintf(errOut, "huzlk: %s: %s\n", cmd.inputs[i].c_str(), err.c_str());
				return (1);
			}
			libs.push_back(l);
		}
		else {
			fprintf(errOut, "huzlk: %s: オブジェクトファイル（.o）でもライブラリ（.A）でもない\n", cmd.inputs[i].c_str());
			return (1);
		}
	}
	if (objs.empty()) {
		fprintf(errOut, "huzlk: オブジェクトファイル（.o）がない\n");
		return (1);
	}

	cmd.config.stamp = (u32)time(nullptr);
	HUFILE ex;
	if (!link(&objs, &libs, &cmd.config, &ex, &err)) {
		fprintf(errOut, "huzlk: %s\n", err.c_str());
		return (1);
	}
	std::vector<u8> bin;
	if (!save(&ex, &bin, &err)) {
		fprintf(errOut, "huzlk: %s\n", err.c_str());
		return (1);
	}
	std::string path = cmd.outputPath.empty() ? DefaultOutput(cmd.inputs[0]) : cmd.outputPath;
	FILE *fp = fopen(path.c_str(), "wb");
	if ((fp == nullptr) || (fwrite(bin.data(), 1, bin.size(), fp) != bin.size())) {
		if (fp != nullptr) {
			fclose(fp);
		}
		fprintf(errOut, "huzlk: 書き出せない: %s\n", path.c_str());
		return (1);
	}
	if (fclose(fp) != 0) {
		fprintf(errOut, "huzlk: 書き出せない: %s\n", path.c_str());
		return (1);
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
