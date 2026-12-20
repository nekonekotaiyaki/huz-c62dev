//--------------------------------------------------------------------------------------------------
// File		: test_outfmt.cpp
// Desc		: .ex 以外の出力形式（bin、bx、mot、hex）のテスト。
//			: 期待値は、実機の fxlk の出力から確かめた書式（チェックサムまで）で、別の計算で作った
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string.h>
#include "lk/outfmt.h"

using namespace c62dev::hufile;
using namespace c62dev::lk;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_EQ(a, b)	do { gCount++; if ((u64)(a) != (u64)(b)) { gFail++; printf("FAIL %s:%d: %s == %s (0x%llX vs 0x%llX)\n", __FILE__, __LINE__, #a, #b, (unsigned long long)(a), (unsigned long long)(b)); } } while (0)

static void AddSeg(HUFILE *f, const char *name, u32 flags, u32 address, const std::vector<u8> &data, u32 bssSize = 0)
{
	HUSEGMENT s;
	s.name = name;
	s.flags = flags;
	s.address = address;
	s.kind = HUSEG_KIND_MAKE((u32)f->segments.size() + 1);
	s.extra = 0;
	if (flags & HUSEG_FLAG_BSS) {
		s.size = bssSize;
	}
	else {
		s.size = (u32)data.size();
		s.data = data;
	}
	f->segments.push_back(s);
}

static std::string Text(const std::vector<u8> &v)
{
	return (std::string(v.begin(), v.end()));
}

static std::vector<u8> Seq(u8 first, u32 n)
{
	std::vector<u8> v;
	for (u32 i = 0; i < n; i++) {
		v.push_back((u8)(first + i));
	}
	return (v);
}

static void testOne(void)
{
	// cseg 24バイト 1つ（実機の fxlk で試した形。データは別の値） 
	HUFILE ex;
	init(&ex, HUKIND_EXE);
	std::vector<u8> d = Seq(0x10, 24);
	AddSeg(&ex, "cseg", 0x1001, 0xFFFFC000u, d);
	std::vector<u8> out;
	std::string err;

	CHECK(makeOutput(&ex, LKFORMAT_BIN, &out, &err));
	CHECK(out == d);

	CHECK(makeOutput(&ex, LKFORMAT_BX, &out, &err));
	CHECK_EQ(out.size(), 16 + 6 + 24 + 2);
	CHECK(memcmp(out.data(), "HU00BIN\x1A", 8) == 0);
	CHECK_EQ(out[8], 0);
	CHECK_EQ(out[15], 0);
	CHECK_EQ(out[16], 0x18);
	CHECK_EQ(out[17], 0x00);
	CHECK_EQ(out[18], 0x00);
	CHECK_EQ(out[19], 0xC0);
	CHECK_EQ(out[20], 0xFF);
	CHECK_EQ(out[21], 0xFF);
	CHECK_EQ(out[22], 0x10);
	CHECK_EQ(out[16 + 6 + 24], 0);
	CHECK_EQ(out[16 + 6 + 25], 0);

	CHECK(makeOutput(&ex, LKFORMAT_MOT, &out, &err));
	CHECK(Text(out) == "S21CFFC000101112131415161718191A1B1C1D1E1F202122232425262790\r\nS804000000FB\r\n");

	CHECK(makeOutput(&ex, LKFORMAT_HEX, &out, &err));
	CHECK(Text(out) == ":03000002FFF0000C\r\n:18C00000101112131415161718191A1B1C1D1E1F202122232425262794\r\n:00000001FF\r\n");
}

static void testTwo(void)
{
	// cseg 0x8000（4バイト）、dseg 0x9000（4バイト）、bss（出さない）。間の隙間は、bin で 0xFF 
	HUFILE ex;
	init(&ex, HUKIND_EXE);
	AddSeg(&ex, "cseg", 0x1001, 0x8000, std::vector<u8>{ 0xA1, 0xA2, 0xA3, 0xA4 });
	AddSeg(&ex, "dseg", 0x1002, 0x9000, std::vector<u8>{ 1, 2, 3, 4 });
	AddSeg(&ex, "bseg", 0x1004, 0xA000, std::vector<u8>(), 100);
	std::vector<u8> out;
	std::string err;

	CHECK(makeOutput(&ex, LKFORMAT_BIN, &out, &err));
	CHECK_EQ(out.size(), 0x1004);
	CHECK_EQ(out[0], 0xA1);
	CHECK_EQ(out[3], 0xA4);
	CHECK_EQ(out[4], 0xFF);
	CHECK_EQ(out[0xFFF], 0xFF);
	CHECK_EQ(out[0x1000], 1);
	CHECK_EQ(out[0x1003], 4);

	CHECK(makeOutput(&ex, LKFORMAT_BX, &out, &err));
	CHECK_EQ(out.size(), 16 + 10 + 10 + 2);
	CHECK_EQ(out[16], 4);
	CHECK_EQ(out[18], 0x00);
	CHECK_EQ(out[19], 0x80);
	CHECK_EQ(out[26], 4);
	CHECK_EQ(out[28], 0x00);
	CHECK_EQ(out[29], 0x90);
	CHECK_EQ(out[32], 1);

	CHECK(makeOutput(&ex, LKFORMAT_MOT, &out, &err));
	CHECK(Text(out) == "S208008000A1A2A3A4ED\r\nS208009000010203045D\r\nS804000000FB\r\n");

	CHECK(makeOutput(&ex, LKFORMAT_HEX, &out, &err));
	CHECK(Text(out) == ":04800000A1A2A3A4F2\r\n:049000000102030462\r\n:00000001FF\r\n");
}

static void testSplit(void)
{
	// 40バイトは、32 + 8 に分ける。上位16bitが 0x1234 の配置 
	HUFILE ex;
	init(&ex, HUKIND_EXE);
	AddSeg(&ex, "cseg", 0x1001, 0x12348000u, Seq(0, 40));
	std::vector<u8> out;
	std::string err;
	CHECK(makeOutput(&ex, LKFORMAT_MOT, &out, &err));
	CHECK(Text(out) ==
		"S224348000000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F37\r\n"
		"S20C348020202122232425262703\r\n"
		"S804000000FB\r\n");
	CHECK(makeOutput(&ex, LKFORMAT_HEX, &out, &err));
	CHECK(Text(out) ==
		":0300000223400098\r\n"
		":20800000000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F70\r\n"
		":0880200020212223242526273C\r\n"
		":00000001FF\r\n");

	// 64KB の境目をまたぐ（推測の動き。CAUTION） 
	HUFILE ex2;
	init(&ex2, HUKIND_EXE);
	AddSeg(&ex2, "cseg", 0x1001, 0x0000FFFCu, Seq(0x50, 8));
	CHECK(makeOutput(&ex2, LKFORMAT_HEX, &out, &err));
	CHECK(Text(out) ==
		":04FFFC0050515253BB\r\n"
		":03000002001000EB\r\n"
		":0400000054555657A6\r\n"
		":00000001FF\r\n");
}

static void testEdge(void)
{
	std::vector<u8> out;
	std::string err;
	// データがない 
	HUFILE e;
	init(&e, HUKIND_EXE);
	AddSeg(&e, "bseg", 0x1004, 0x8000, std::vector<u8>(), 16);
	CHECK(makeOutput(&e, LKFORMAT_BIN, &out, &err));
	CHECK(out.empty());
	CHECK(makeOutput(&e, LKFORMAT_BX, &out, &err));
	CHECK_EQ(out.size(), 18);
	CHECK(makeOutput(&e, LKFORMAT_MOT, &out, &err));
	CHECK(Text(out) == "S804000000FB\r\n");
	CHECK(makeOutput(&e, LKFORMAT_HEX, &out, &err));
	CHECK(Text(out) == ":00000001FF\r\n");

	// bin が大きすぎる 
	HUFILE big;
	init(&big, HUKIND_EXE);
	AddSeg(&big, "a", 0x1001, 0x0, std::vector<u8>{ 1 });
	AddSeg(&big, "b", 0x1001, 0xF0000000u, std::vector<u8>{ 2 });
	CHECK(!makeOutput(&big, LKFORMAT_BIN, &out, &err));
	CHECK(makeOutput(&big, LKFORMAT_BX, &out, &err));		// bx は、アドレスが離れていてもよい

	// bx の長さは u16。0xFFFF バイトを超えるセグメントは、分ける（推測の動き。CAUTION） 
	HUFILE large;
	init(&large, HUKIND_EXE);
	AddSeg(&large, "cseg", 0x1001, 0x20000, std::vector<u8>(0x10005, 0x77));
	CHECK(makeOutput(&large, LKFORMAT_BX, &out, &err));
	CHECK_EQ(out.size(), 16 + (6 + 0xFFFF) + (6 + 6) + 2);
	CHECK_EQ(out[16], 0xFF);
	CHECK_EQ(out[17], 0xFF);
	size_t second = 16 + 6 + 0xFFFF;
	CHECK_EQ(out[second], 6);
	CHECK_EQ(out[second + 1], 0);
	CHECK_EQ(out[second + 2], 0xFF);			// 0x20000 + 0xFFFF = 0x2FFFF
	CHECK_EQ(out[second + 3], 0xFF);
	CHECK_EQ(out[second + 4], 0x02);

	// 形式でないもの 
	CHECK(!makeOutput(&big, LKFORMAT_EX, &out, &err));

	// 拡張子 
	CHECK(strcmp(formatExtension(LKFORMAT_EX), ".ex") == 0);
	CHECK(strcmp(formatExtension(LKFORMAT_BIN), ".bin") == 0);
	CHECK(strcmp(formatExtension(LKFORMAT_BX), ".bx") == 0);
	CHECK(strcmp(formatExtension(LKFORMAT_MOT), ".mot") == 0);
	CHECK(strcmp(formatExtension(LKFORMAT_HEX), ".hex") == 0);
}

int main(void)
{
	testOne();
	testTwo();
	testSplit();
	testEdge();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
