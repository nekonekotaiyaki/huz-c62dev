//--------------------------------------------------------------------------------------------------
// File		: test_cmdline.cpp
// Desc		: コマンドラインの解釈のテスト
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <map>
#include "lk/cmdline.h"

using namespace c62dev::lk;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_EQ(a, b)	do { gCount++; if ((u64)(a) != (u64)(b)) { gFail++; printf("FAIL %s:%d: %s == %s (0x%llX vs 0x%llX)\n", __FILE__, __LINE__, #a, #b, (unsigned long long)(a), (unsigned long long)(b)); } } while (0)

// インダイレクトファイルの代わりの、文字列の表
static bool FakeRead(const std::string *path, std::string *text, void *user)
{
	std::map<std::string, std::string> *m = (std::map<std::string, std::string> *)user;
	std::map<std::string, std::string>::const_iterator it = m->find(*path);
	if (it == m->end()) {
		return (false);
	}
	*text = it->second;
	return (true);
}

static bool Parse(const char *line, LKCOMMAND *cmd, std::string *err, std::map<std::string, std::string> *files)
{
	std::vector<std::string> args;
	std::string cur;
	for (const char *p = line; ; p++) {
		if ((*p == ' ') || (*p == 0)) {
			if (!cur.empty()) {
				args.push_back(cur);
				cur.clear();
			}
			if (*p == 0) {
				break;
			}
		}
		else {
			cur.push_back(*p);
		}
	}
	return (parseCommandLine(&args, FakeRead, files, cmd, err));
}

static void testHex(void)
{
	u32 v;
	CHECK(parseHex("8000", &v));	CHECK_EQ(v, 0x8000);
	CHECK(parseHex("$8000", &v));	CHECK_EQ(v, 0x8000);
	CHECK(parseHex("0x7fE0", &v));	CHECK_EQ(v, 0x7FE0);
	CHECK(parseHex("FFFFFFFF", &v));	CHECK_EQ(v, 0xFFFFFFFFu);
	CHECK(!parseHex("100000000", &v));
	CHECK(!parseHex("", &v));
	CHECK(!parseHex("$", &v));
	CHECK(!parseHex("0x", &v));
	CHECK(!parseHex("12G", &v));
	CHECK(!parseHex("64*1024", &v));
	CHECK(!parseHex("-1", &v));
}

static void testParse(void)
{
	std::map<std::string, std::string> files;
	LKCOMMAND cmd;
	std::string err;

	CHECK(Parse("-o prog.ex a.o b.o lib.A", &cmd, &err, &files));
	CHECK(cmd.outputPath == "prog.ex");
	CHECK_EQ(cmd.inputs.size(), 3);
	CHECK(cmd.inputs[2] == "lib.A");
	CHECK(!cmd.verbose);
	CHECK(cmd.config.places.empty());
	CHECK(!cmd.config.noOverlapCheck);
	CHECK_EQ(cmd.config.base, 0x8000);

	// つなげた形、-p の書式1、書式2、サイズ、複数のセグメント 
	CHECK(Parse("-oprog.ex -pcseg+dseg,8000 -p bseg,$100000,2000 / vector:7FE0 a.o", &cmd, &err, &files));
	CHECK(cmd.outputPath == "prog.ex");
	CHECK_EQ(cmd.config.places.size(), 3);
	CHECK_EQ(cmd.config.places[0].segments.size(), 2);
	CHECK(cmd.config.places[0].segments[1] == "dseg");
	CHECK_EQ(cmd.config.places[0].address, 0x8000);
	CHECK_EQ(cmd.config.places[0].maxSize, 0);
	CHECK(cmd.config.places[1].segments[0] == "bseg");
	CHECK_EQ(cmd.config.places[1].address, 0x100000);
	CHECK_EQ(cmd.config.places[1].maxSize, 0x2000);
	CHECK(cmd.config.places[2].segments[0] == "vector");
	CHECK_EQ(cmd.config.places[2].address, 0x7FE0);
	CHECK(Parse("/ seg1:1000,,20 a.o", &cmd, &err, &files));		// ROMアドレスが空なら、サイズだけ
	CHECK_EQ(cmd.config.places[0].maxSize, 0x20);
	CHECK(Parse("/cseg+dseg:8000,8000,28000 a.o", &cmd, &err, &files));	// ROMアドレスが先頭アドレスと同じ（SDK のサンプル）
	CHECK_EQ(cmd.config.places[0].address, 0x8000);
	CHECK_EQ(cmd.config.places[0].maxSize, 0x28000);
	CHECK(Parse("/zseg:0 /fxga/lib/_startup.o a.o", &cmd, &err, &files));	// / で始まるファイル名と混ぜる
	CHECK_EQ(cmd.config.places.size(), 1);
	CHECK(cmd.config.places[0].segments[0] == "zseg");
	CHECK_EQ(cmd.inputs.size(), 2);
	CHECK(cmd.inputs[0] == "/fxga/lib/_startup.o");

	// その他のスイッチ 
	CHECK(Parse("-v -I -n -S 100 -l sample a.o b.o", &cmd, &err, &files));
	CHECK(cmd.verbose);
	CHECK(cmd.config.noOverlapCheck);
	CHECK(cmd.inputs[0] == "sample/a.o");
	CHECK(cmd.inputs[1] == "sample/b.o");
	CHECK(Parse("-lsample/ a.o", &cmd, &err, &files));
	CHECK(cmd.inputs[0] == "sample/a.o");

	// インダイレクトファイル（入れ子も） 
	files["link.txt"] = "-o prog.ex\r\n  a.o\n\tb.o @inner.txt\n";
	files["inner.txt"] = "-p cseg,9000\nc.o";
	CHECK(Parse("-v @link.txt d.o", &cmd, &err, &files));
	CHECK(cmd.outputPath == "prog.ex");
	CHECK_EQ(cmd.inputs.size(), 4);
	CHECK(cmd.inputs[2] == "c.o");
	CHECK(cmd.inputs[3] == "d.o");
	CHECK_EQ(cmd.config.places.size(), 1);
	CHECK_EQ(cmd.config.places[0].address, 0x9000);
	CHECK(cmd.verbose);

	// 入れ子が深すぎる、読めない 
	files["loop.txt"] = "@loop.txt";
	CHECK(!Parse("@loop.txt a.o", &cmd, &err, &files));
	CHECK(!Parse("@none.txt a.o", &cmd, &err, &files));
	CHECK(err.find("none.txt") != std::string::npos);
	CHECK(!Parse("@ a.o", &cmd, &err, &files));
}

static void testFormat(void)
{
	std::map<std::string, std::string> files;
	LKCOMMAND cmd;
	std::string err;
	CHECK(Parse("a.o", &cmd, &err, &files));
	CHECK_EQ(cmd.format, LKFORMAT_EX);
	CHECK(cmd.formatPath.empty());
	CHECK(Parse("-B a.o", &cmd, &err, &files));
	CHECK_EQ(cmd.format, LKFORMAT_BIN);
	CHECK(cmd.formatPath.empty());
	CHECK_EQ(cmd.inputs.size(), 1);					// -B の次の a.o は、ファイル名ではなく入力
	CHECK(Parse("-Bx.bin -o y.ex a.o", &cmd, &err, &files));
	CHECK_EQ(cmd.format, LKFORMAT_BIN);
	CHECK(cmd.formatPath == "x.bin");
	CHECK(cmd.outputPath == "y.ex");
	CHECK(Parse("-bx.bx a.o", &cmd, &err, &files));
	CHECK_EQ(cmd.format, LKFORMAT_BX);
	CHECK(Parse("-Mx.mot a.o", &cmd, &err, &files));
	CHECK_EQ(cmd.format, LKFORMAT_MOT);
	CHECK(Parse("-H a.o", &cmd, &err, &files));
	CHECK_EQ(cmd.format, LKFORMAT_HEX);
	// -m、-y は、出力とは別に追加で書く
	CHECK(Parse("a.o", &cmd, &err, &files));
	CHECK(!cmd.map && !cmd.sym);
	CHECK(Parse("-m -y a.o", &cmd, &err, &files));
	CHECK(cmd.map && cmd.sym && cmd.mapPath.empty() && cmd.symPath.empty());
	CHECK_EQ(cmd.inputs.size(), 1);
	CHECK(Parse("-mx.map -yx.sym -o y.ex a.o", &cmd, &err, &files));
	CHECK(cmd.mapPath == "x.map" && cmd.symPath == "x.sym" && cmd.format == LKFORMAT_EX);
	// 複数あれば、最後だけが有効（実機の fxlk と同じ） 
	CHECK(Parse("-Bx.bin -Mx.mot -Hx.hex -bx.bx a.o", &cmd, &err, &files));
	CHECK_EQ(cmd.format, LKFORMAT_BX);
	CHECK(cmd.formatPath == "x.bx");
}

static void testErrors(void)
{
	std::map<std::string, std::string> files;
	LKCOMMAND cmd;
	std::string err;

	CHECK(!Parse("", &cmd, &err, &files));					// 入力なし
	CHECK(!Parse("-o x.ex", &cmd, &err, &files));
	CHECK(!Parse("-o", &cmd, &err, &files));				// 後ろがない
	CHECK(!Parse("a.o -p", &cmd, &err, &files));
	CHECK(!Parse("a.o /", &cmd, &err, &files));
	CHECK(!Parse("a.o -l", &cmd, &err, &files));
	CHECK(!Parse("-pcseg a.o", &cmd, &err, &files));		// アドレスなし
	CHECK(!Parse("-p ,8000 a.o", &cmd, &err, &files));		// セグメント名なし
	CHECK(!Parse("-p cseg+,8000 a.o", &cmd, &err, &files));
	CHECK(!Parse("-p cseg,zz a.o", &cmd, &err, &files));
	CHECK(!Parse("-p cseg,8000,1,2 a.o", &cmd, &err, &files));
	CHECK(!Parse("-p cseg,8000,64*1024 a.o", &cmd, &err, &files));
	CHECK(!Parse("/ seg:1000,2000 a.o", &cmd, &err, &files));	// ROMアドレス
	CHECK(!Parse("/ seg:1000,null a.o", &cmd, &err, &files));
	CHECK(!Parse("/ seg,1000 a.o", &cmd, &err, &files));		// 書式の取り違え
	CHECK(!Parse("-S abc a.o", &cmd, &err, &files));
	CHECK(!Parse("-vv a.o", &cmd, &err, &files));
	const char *unsupported[] = { "-s x.ex", "-r", "-P", "-e1", "-z" };
	for (size_t i = 0; i < sizeof(unsupported) / sizeof(unsupported[0]); i++) {
		std::string line = std::string(unsupported[i]) + " a.o";
		CHECK(!Parse(line.c_str(), &cmd, &err, &files));
		CHECK(err.find("unsupported") != std::string::npos);
	}
}

int main(void)
{
	testHex();
	testParse();
	testFormat();
	testErrors();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
