//--------------------------------------------------------------------------------------------------
// File		: test_lkrun.cpp
// Desc		: huzlk の実行のテスト。一時フォルダーに .o、.A を作って、run() で .ex を作らせる
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <filesystem>
#include "lk/lkrun.h"
#include "lib/hufile/hufile.h"
#include "lib/hufile/hulib.h"

using namespace c62dev::hufile;
using namespace c62dev::lk;
namespace fs = std::filesystem;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_EQ(a, b)	do { gCount++; if ((u64)(a) != (u64)(b)) { gFail++; printf("FAIL %s:%d: %s == %s (0x%llX vs 0x%llX)\n", __FILE__, __LINE__, #a, #b, (unsigned long long)(a), (unsigned long long)(b)); } } while (0)

static bool WriteFile(const fs::path &path, const std::vector<u8> &bin)
{
	FILE *fp = fopen(path.string().c_str(), "wb");
	if (fp == nullptr) {
		return (false);
	}
	bool ok = (fwrite(bin.data(), 1, bin.size(), fp) == bin.size());
	fclose(fp);
	return (ok);
}

static bool ReadFile(const fs::path &path, std::vector<u8> *bin)
{
	FILE *fp = fopen(path.string().c_str(), "rb");
	if (fp == nullptr) {
		return (false);
	}
	u8 buf[4096];
	size_t n;
	bin->clear();
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		bin->insert(bin->end(), buf, buf + n);
	}
	fclose(fp);
	return (true);
}

// main（cseg、4バイト）が lib_fn を jal で呼ぶ。位置0のリロケーションは書けないので、nop の後ろ 
static std::vector<u8> MakeMain(void)
{
	HUFILE f;
	init(&f, HUKIND_OBJ);
	HUSEGMENT s;
	s.name = "cseg"; s.flags = 1; s.address = 0; s.kind = HUSEG_KIND_MAKE(1); s.extra = 0; s.size = 6;
	s.data.assign(6, 0);
	s.data[2] = 0x00; s.data[3] = 0xAC;
	HURELOC r = { 2, HUREL_FLAG_REF, HUREL_KIND_JAL26, HUREL_SEG_EXTERN, 1, 0, {} };
	std::vector<HURELOC> rv(1, r);
	std::string err;
	encodeRelocs(&rv, &s.cmd, &err);
	f.segments.push_back(s);
	HUSYMBOL p = { "main", HUSYM_OBJ_MAKE(1, 0) };
	f.publics.push_back(p);
	f.externs.push_back("lib_fn");
	std::vector<u8> bin;
	save(&f, &bin, &err);
	return (bin);
}

static std::vector<u8> MakeLibFn(void)
{
	HUFILE f;
	init(&f, HUKIND_OBJ);
	HUSEGMENT s;
	s.name = "cseg"; s.flags = 1; s.address = 0; s.kind = HUSEG_KIND_MAKE(1); s.extra = 0; s.size = 4;
	s.data.assign(4, 0x22);
	s.cmd.push_back(0); s.cmd.push_back(0);
	f.segments.push_back(s);
	HUSYMBOL p = { "lib_fn", HUSYM_OBJ_MAKE(1, 0) };
	f.publics.push_back(p);
	std::vector<u8> bin;
	std::string err;
	save(&f, &bin, &err);
	return (bin);
}

static std::vector<u8> MakeLibA(void)
{
	HULIB lib;
	initLib(&lib);
	HULIBMEMBER m;
	memset(m.info, 0, sizeof(m.info));
	m.name = "fn.o";
	m.data = MakeLibFn();
	lib.members.push_back(m);
	std::vector<u8> bin;
	std::string err;
	saveLib(&lib, &bin, &err);
	return (bin);
}

static int Run(const std::vector<std::string> &args, std::string *outText, std::string *errText)
{
	FILE *o = tmpfile();
	FILE *e = tmpfile();
	int rc = run(&args, o, e);
	char buf[512];
	size_t n;
	outText->clear();
	errText->clear();
	rewind(o);
	while ((n = fread(buf, 1, sizeof(buf), o)) > 0) { outText->append(buf, n); }
	rewind(e);
	while ((n = fread(buf, 1, sizeof(buf), e)) > 0) { errText->append(buf, n); }
	fclose(o);
	fclose(e);
	return (rc);
}

int main(void)
{
	fs::path dir = fs::temp_directory_path() / "c62dev_test_lkrun";
	fs::remove_all(dir);
	fs::create_directories(dir);
	WriteFile(dir / "main.o", MakeMain());
	WriteFile(dir / "lib.A", MakeLibA());
	std::vector<u8> junk(32, 0x55);
	WriteFile(dir / "junk.bin", junk);
	std::string o, e;

	// 基本: main.o + lib.A → out.ex 
	std::string outPath = (dir / "out.ex").string();
	int rc = Run({ "-o", outPath, "-v", (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
	CHECK_EQ(rc, 0);
	if (rc != 0) { printf("  %s\n", e.c_str()); }
	std::vector<u8> bin;
	CHECK(ReadFile(outPath, &bin));
	HUFILE ex;
	std::string err;
	CHECK(load(bin.data(), bin.size(), &ex, &err));
	CHECK(ex.kind == HUKIND_EXE);
	CHECK_EQ(ex.segments.size(), 1);
	CHECK_EQ(ex.segments[0].address, 0x8000);
	CHECK_EQ(ex.segments[0].size, 10);
	CHECK_EQ(ex.segments[0].data[4], 0x04);			// jal の変位: 0x8006 - 0x8002
	CHECK_EQ(ex.publics.size(), 2);
	CHECK(o.find("cseg") != std::string::npos);
	CHECK(o.find("00008000 00008009 0000000A") != std::string::npos);

	// -p、-l、インダイレクトファイル 
	std::string resp = "-o " + (dir / "out2.ex").string() + "\n-p cseg,9000\nmain.o lib.A\n";
	std::vector<u8> respBin(resp.begin(), resp.end());
	WriteFile(dir / "link.txt", respBin);
	rc = Run({ "-l", dir.string(), "@" + (dir / "link.txt").string() }, &o, &e);		// main.o、lib.A に、-l のフォルダーが付く
	CHECK_EQ(rc, 0);
	if (rc != 0) { printf("  %s\n", e.c_str()); }
	CHECK(ReadFile((dir / "out2.ex").string(), &bin));
	CHECK(load(bin.data(), bin.size(), &ex, &err));
	CHECK_EQ(ex.segments[0].address, 0x9000);
	CHECK(o.empty());

	// -o を省略すると、最初の入力の拡張子を .ex にする 
	rc = Run({ (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
	CHECK_EQ(rc, 0);
	CHECK(fs::exists(dir / "main.ex"));

	// エラー: ファイルがない、.o でも .A でもない、.o がない、未定義、未対応のスイッチ、-I なしの重なり 
	rc = Run({ (dir / "none.o").string() }, &o, &e);
	CHECK_EQ(rc, 1);
	CHECK(e.find("none.o") != std::string::npos);
	rc = Run({ (dir / "junk.bin").string() }, &o, &e);
	CHECK_EQ(rc, 1);
	rc = Run({ (dir / "lib.A").string() }, &o, &e);
	CHECK_EQ(rc, 1);
	rc = Run({ (dir / "main.o").string() }, &o, &e);			// lib_fn が未定義 
	CHECK_EQ(rc, 1);
	CHECK(e.find("lib_fn") != std::string::npos);
	rc = Run({ "-r", (dir / "main.o").string() }, &o, &e);
	CHECK_EQ(rc, 1);
	CHECK(e.find("unsupported") != std::string::npos);
	fs::remove(dir / "main.ex");
	rc = Run({ "-o", (dir / "no_such_dir" / "x.ex").string(), (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
	CHECK_EQ(rc, 1);			// 書き出せない 
	CHECK(e.find("can't create") != std::string::npos);
	rc = Run({ (dir / "junk.bin").string() }, &o, &e);
	CHECK(e.find("illegal object file") != std::string::npos);

	// 出力形式: -B は、.ex の代わりに bin を書く（-o の名前、またはスイッチに付けた名前） 
	{
		std::string binPath = (dir / "o.bin").string();
		rc = Run({ "-o", outPath, "-B", (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
		CHECK_EQ(rc, 0);
		std::vector<u8> b;
		CHECK(ReadFile(outPath, &b));
		CHECK_EQ(b.size(), 10);						// .ex ではなく、生データ（10バイト） 
		rc = Run({ "-B" + binPath, (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
		CHECK_EQ(rc, 0);
		CHECK(ReadFile(binPath, &b));
		CHECK_EQ(b.size(), 10);
		std::string motPath = (dir / "o.mot").string();
		rc = Run({ "-M" + motPath, (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
		CHECK_EQ(rc, 0);
		CHECK(ReadFile(motPath, &b));
		CHECK_EQ(b[0], 'S');
		CHECK_EQ(b[1], '2');
		// 名前の指定がなければ、最初の入力の拡張子を変える 
		rc = Run({ "-H", (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
		CHECK_EQ(rc, 0);
		CHECK(fs::exists(dir / "main.hex"));
	}

	// -m、-y: 出力とは別に、出力名の拡張子を変えた名前（またはスイッチに付けた名前）で書く 
	{
		std::string exPath = (dir / "d.ex").string();
		rc = Run({ "-o", exPath, "-m", "-y", (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
		CHECK_EQ(rc, 0);
		std::vector<u8> b;
		CHECK(ReadFile(dir / "d.ex", &b));
		CHECK(memcmp(b.data(), "HuEXE001", 8) == 0);
		CHECK(ReadFile(dir / "d.map", &b));
		CHECK(std::string(b.begin(), b.end()).find("### symbol table by value ###\r\n") != std::string::npos);
		CHECK(std::string(b.begin(), b.end()).find("lib.A(") != std::string::npos);
		CHECK(ReadFile(dir / "d.sym", &b));
		CHECK(memcmp(b.data(), "HU01SYM\x1A", 8) == 0);
		std::string mp = (dir / "z.txt").string();
		rc = Run({ "-o", exPath, "-m" + mp, (dir / "main.o").string(), (dir / "lib.A").string() }, &o, &e);
		CHECK_EQ(rc, 0);
		CHECK(fs::exists(dir / "z.txt"));
	}

	// バナーと使い方 
	{
		FILE *f = tmpfile();
		printBanner(f);
		printUsage(f, "huzlk");
		rewind(f);
		char buf[4096];
		size_t n = fread(buf, 1, sizeof(buf) - 1, f);
		buf[n] = 0;
		fclose(f);
		std::string t(buf);
		CHECK(t.find("HUZLK Version 0.1 (C)2026 Huz Project\nUsage: huzlk [options] file [file...]\n") == 0);
		CHECK(t.find("\t-p segname,adr[,len]\tset segment start address\n") != std::string::npos);
		CHECK(t.find("-B[file]\t\toutput bin file\n") != std::string::npos);
		CHECK(t.find("-m[file]\t\toutput mapfile") != std::string::npos);
		CHECK(t.find("-o file\t\t\toutput file name\n") != std::string::npos);
		CHECK(t.find("HUDSON") == std::string::npos);
	}

	fs::remove_all(dir);
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
