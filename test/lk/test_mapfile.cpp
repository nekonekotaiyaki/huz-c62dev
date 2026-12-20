//--------------------------------------------------------------------------------------------------
// File		: test_mapfile.cpp
// Desc		: マップファイル、シンボルファイルのテスト。cseg 24バイト、sym_a と main を 0xFFFFC000 に置いた形は、
//			: 実機の fxlk のマップ（336バイト）、シンボルファイル（62バイト）と同じ並びと書式になる
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string.h>
#include "lk/mapfile.h"

using namespace c62dev::hufile;
using namespace c62dev::lk;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_EQ(a, b)	do { gCount++; if ((u64)(a) != (u64)(b)) { gFail++; printf("FAIL %s:%d: %s == %s (0x%llX vs 0x%llX)\n", __FILE__, __LINE__, #a, #b, (unsigned long long)(a), (unsigned long long)(b)); } } while (0)

static void AddSeg(HUFILE *f, const char *name, u32 id, u32 flags, u32 size)
{
	HUSEGMENT s;
	s.name = name; s.flags = flags; s.address = 0; s.kind = HUSEG_KIND_MAKE(id); s.extra = 0; s.size = size;
	if (!(flags & HUSEG_FLAG_BSS)) {
		s.data.assign(size, 0);
	}
	f->segments.push_back(s);
}

static void AddPub(HUFILE *f, const char *name, u32 id, u32 off)
{
	HUSYMBOL s = { name, HUSYM_OBJ_MAKE(id, off) };
	f->publics.push_back(s);
}

static std::string Text(const std::vector<u8> &v)
{
	return (std::string(v.begin(), v.end()));
}

static bool Link(const HUFILE *o, u32 base, HUFILE *ex, LKINFO *info)
{
	std::vector<LKOBJECT> objs;
	LKOBJECT lo;
	lo.name = "test3.o";
	lo.file = *o;
	objs.push_back(lo);
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	cfg.base = base;
	std::string err;
	return (link(&objs, &libs, &cfg, ex, &err, info));
}

// 実機の fxlk の出力と同じ（336バイト、62バイト）
static void testReal(void)
{
	HUFILE o;
	init(&o, HUKIND_OBJ);
	AddSeg(&o, "cseg", 1, 1, 24);
	AddPub(&o, "sym_a", 1, 0);
	AddPub(&o, "main", 1, 4);
	HUFILE ex;
	LKINFO info;
	CHECK(Link(&o, 0xFFFFC000u, &ex, &info));

	std::string map = Text(makeMap(&info, &ex));
	std::string want =
		"test3.o\r\n"
		"\tcseg            FFFFC000\tFFFFC017\t(00000018)\r\n"
		"All\r\n"
		"\tcseg            FFFFC000\tFFFFC017\t(00000018)\tFFFFC000\r\n"
		"\r\n"
		"### symbol table by value ###\r\n"
		"FFFFC000:01:sym_a\r\n"
		"FFFFC000:01:_Scseg\r\n"
		"FFFFC004:01:main\r\n"
		"FFFFC018:01:_Ecseg\r\n"
		"\r\n"
		"### symbol table by name ###\r\n"
		"FFFFC018:01:_Ecseg\r\n"
		"FFFFC000:01:_Scseg\r\n"
		"FFFFC004:01:main\r\n"
		"FFFFC000:01:sym_a\r\n";
	CHECK(map == want);
	CHECK_EQ(map.size(), 336);

	std::vector<u8> sym = makeSymbolFile(&info);
	CHECK_EQ(sym.size(), 62);
	CHECK(memcmp(sym.data(), "HU01SYM\x1A", 8) == 0);
	CHECK_EQ(sym[16], 10);					// len = 4 + 1 + 5 ("sym_a")
	CHECK_EQ(sym[17], 0x00);
	CHECK_EQ(sym[19], 0xFF);
	CHECK_EQ(sym[20], 0xFF);
	CHECK_EQ(sym[21], 0x01);
	CHECK_EQ(sym.back(), 0);
}

// offset クラス（gp 相対）の書式
static void testGp(void)
{
	HUFILE o;
	init(&o, HUKIND_OBJ);
	AddSeg(&o, "cseg", 1, 1, 4);
	AddSeg(&o, "gdseg", 5, 0x42, 4);
	AddPub(&o, "main", 1, 0);
	AddPub(&o, "v2", 5, 0);
	HUFILE ex;
	LKINFO info;
	CHECK(Link(&o, 0x8000, &ex, &info));
	std::string map = Text(makeMap(&info, &ex));
	CHECK(map.find("00010004/008004/01:_Sgdseg\r\n") != std::string::npos);
	CHECK(map.find("FFFF8000/008004/01:v2\r\n") != std::string::npos);
	CHECK(map.find("00008000:01:main\r\n") != std::string::npos);
}

int main(void)
{
	testReal();
	testGp();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
