//--------------------------------------------------------------------------------------------------
// File		: test_hulib.cpp
// Desc		: hulib のテスト。部品は、コードで組み立てた .o を使う（実物は置かない）。
//			: 環境変数 C62DEV_SAMPLES にフォルダーを入れると、そこの SDK の .A の、読み込み→書き出しが、
//			: 1バイトも変わらないことも調べる（なければ飛ばす）
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lib/hufile/hulib.h"

using namespace c62dev::hufile;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_EQ(a, b)	do { gCount++; if ((u64)(a) != (u64)(b)) { gFail++; printf("FAIL %s:%d: %s == %s (0x%llX vs 0x%llX)\n", __FILE__, __LINE__, #a, #b, (unsigned long long)(a), (unsigned long long)(b)); } } while (0)

static void Put32(std::vector<u8> *v, size_t pos, u32 x)
{
	(*v)[pos] = (u8)(x >> 24);
	(*v)[pos + 1] = (u8)(x >> 16);
	(*v)[pos + 2] = (u8)(x >> 8);
	(*v)[pos + 3] = (u8)x;
}

// 公開シンボルを names の数だけ持つ .o
static std::vector<u8> MakeObjBytes(const char **names, u32 count)
{
	HUFILE f;
	init(&f, HUKIND_OBJ);
	f.stamp = 0x3078AC37u;
	HUSEGMENT cs;
	cs.name = "cseg"; cs.flags = 1; cs.address = 0; cs.kind = HUSEG_KIND_MAKE(1); cs.extra = 0; cs.size = 4;
	cs.data.assign(4, 0x11);
	cs.cmd.push_back(0); cs.cmd.push_back(0);
	f.segments.push_back(cs);
	for (u32 i = 0; i < count; i++) {
		HUSYMBOL s = { names[i], HUSYM_OBJ_MAKE(1, i) };
		f.publics.push_back(s);
	}
	std::vector<u8> bin;
	std::string err;
	save(&f, &bin, &err);
	return (bin);
}

static void MakeLib(HULIB *lib)
{
	initLib(lib);
	lib->stamp = 0x30A7F452u;
	const char *a[] = { "_alpha", "_beta" };
	const char *c[] = { "_gamma" };
	HULIBMEMBER m;
	memset(m.info, 0, sizeof(m.info));
	m.name = "a.o"; m.data = MakeObjBytes(a, 2); m.info[0] = 1;
	lib->members.push_back(m);
	m.name = "data.o"; m.data = MakeObjBytes(nullptr, 0); m.info[0] = 2;		// 公開なし
	lib->members.push_back(m);
	m.name = "c_long_name_of_thirty_one_cha.o";	// 31文字
	m.data = MakeObjBytes(c, 1); m.info[0] = 3;
	lib->members.push_back(m);
}

static void testRoundTrip(void)
{
	HULIB lib;
	MakeLib(&lib);
	CHECK_EQ(lib.members[2].name.size(), 31);
	std::vector<u8> bin;
	std::string err;
	CHECK(saveLib(&lib, &bin, &err));

	// ヘッダ、表、索引を、手計算の値と突き合わせる 
	CHECK(memcmp(&bin[0], "HuLIB001", 8) == 0);
	CHECK_EQ(bin[8], 0x30);
	CHECK_EQ(bin[9], 0xA7);
	CHECK_EQ(bin[0x0F], 3);						// 部品数
	CHECK_EQ(bin[0x13], 3);						// 公開の総数（2+0+1）
	CHECK_EQ(bin[0x17], 0x20 + 0x40 * 3);		// 索引の位置 = 0xE0
	CHECK_EQ(bin[0x1B], 7 + 6 + 7);				// "_alpha\\0_beta\\0" = 13、"_gamma\\0" = 7 → 20
	CHECK_EQ(bin[0x20], 'a');
	CHECK_EQ(bin[0x20 + 0x23], 2);				// 公開数
	CHECK_EQ(bin[0x20 + 0x27], 13);				// 索引の大きさ
	CHECK_EQ(bin[0x20 + 0x40 + 0x23], 0);		// data.o
	CHECK_EQ(bin[0x20 + 0x40 + 0x27], 0);
	CHECK_EQ(bin[0x20 + 0x30], 1);				// info
	CHECK_EQ(bin[0xE0], '_');
	CHECK_EQ(bin[0xE0 + 13], '_');				// 3番目の索引
	size_t objPos = 0xE0 + 20;
	CHECK_EQ(bin[0x20 + 0x2B], objPos & 0xFF);	// 1番目の中身の位置
	CHECK(memcmp(&bin[objPos], "HuOBJ001", 8) == 0);
	CHECK_EQ(bin.size(), objPos + lib.members[0].data.size() + lib.members[1].data.size() + lib.members[2].data.size());

	HULIB g;
	CHECK(loadLib(bin.data(), bin.size(), &g, &err));
	CHECK_EQ(g.members.size(), 3);
	CHECK(g.members[0].name == "a.o");
	CHECK(g.members[0].data == lib.members[0].data);
	CHECK(g.members[2].data == lib.members[2].data);
	CHECK_EQ(g.members[2].info[0], 3);
	CHECK_EQ(g.stamp, lib.stamp);
	CHECK(findMember(&g, "data.o") != nullptr);
	CHECK(findMember(&g, "none.o") == nullptr);
	std::vector<u8> bin2;
	CHECK(saveLib(&g, &bin2, &err));
	CHECK(bin == bin2);

	// 部品なし 
	HULIB z;
	initLib(&z);
	CHECK(saveLib(&z, &bin, &err));
	CHECK_EQ(bin.size(), 0x20);
	CHECK(loadLib(bin.data(), bin.size(), &g, &err));
	CHECK(g.members.empty());
}

static void testSaveErrors(void)
{
	HULIB lib;
	std::vector<u8> bin;
	std::string err;

	MakeLib(&lib);
	lib.members[0].name = "123456789012345678901234567890123";	// 33文字
	CHECK(!saveLib(&lib, &bin, &err));
	CHECK(!err.empty());
	MakeLib(&lib);
	lib.members[0].name = "1234567890123456789012345678901234";
	CHECK(!saveLib(&lib, &bin, &err));
	MakeLib(&lib);
	lib.members[0].name = "";
	CHECK(!saveLib(&lib, &bin, &err));
	MakeLib(&lib);
	lib.members[0].data.resize(5);			// .o として読めない
	CHECK(!saveLib(&lib, &bin, nullptr));
	MakeLib(&lib);
	lib.members[1].data[0] = 'X';
	CHECK(!saveLib(&lib, &bin, &err));
}

static void testLoadErrors(void)
{
	HULIB lib, g;
	MakeLib(&lib);
	std::vector<u8> good;
	std::string err;
	CHECK(saveLib(&lib, &good, &err));

	CHECK(!loadLib(good.data(), 0x1F, &g, &err));
	// どこで切っても失敗する 
	for (size_t n = 0; n < good.size(); n++) {
		CHECK(!loadLib(good.data(), n, &g, &err));
	}
	std::vector<u8> b = good;
	b[0] = 'X';
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x0C, 0xFFFFFFFFu);
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x0C, 0x7FFFFFFFu);
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x10, 4);					// 公開の総数
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x14, 0x20);				// 索引の位置
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x18, 21);					// 索引の大きさ
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x18, 0xFFFFFFF0u);
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x1C, 1);
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x20 + 0x20, 3);			// 部品の公開数
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x20 + 0x24, 12);			// 部品の索引の大きさ
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x20 + 0x28, 0xFFFFFFF0u);	// 中身の位置
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x20 + 0x2C, 0xFFFFFFF0u);	// 中身の大きさ
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; b[0xE0 + 1] = 'X';					// 索引の名前が違う
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	b = good; for (u32 i = 0; i < 0x20; i++) { b[0x20 + i] = 'a'; }		// 名前に NUL がない
	CHECK(!loadLib(b.data(), b.size(), &g, &err));
	CHECK(loadLib(good.data(), good.size(), &g, &err));
}

static bool ReadFile(const std::string &path, std::vector<u8> *bin)
{
	FILE *fp = fopen(path.c_str(), "rb");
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

static void testSamples(void)
{
	const char *dir = getenv("C62DEV_SAMPLES");
	if (dir == nullptr) {
		printf("C62DEV_SAMPLES なし: 実物のテストは飛ばす\n");
		return;
	}
	const char *libs[] = { "PIOLIB.A", "VPSGLIB.A", "FILELIB.A", "LIBAGL.A", "LIBASL.A", "LIBFARL.A", "VLIB.A" };
	for (size_t i = 0; i < sizeof(libs) / sizeof(libs[0]); i++) {
		std::vector<u8> bin;
		if (!ReadFile(std::string(dir) + "/" + libs[i], &bin)) {
			printf("  %s: なし\n", libs[i]);
			continue;
		}
		HULIB lib;
		std::string err;
		bool ok = loadLib(bin.data(), bin.size(), &lib, &err);
		if (!ok) { printf("  %s: %s\n", libs[i], err.c_str()); }
		CHECK(ok);
		std::vector<u8> out;
		CHECK(saveLib(&lib, &out, &err));
		bool same = (out == bin);
		if (!same) { printf("  %s: 書き出しが一致しない (%zu vs %zu)\n", libs[i], out.size(), bin.size()); }
		CHECK(same);
		printf("  %s: 一致 (部品 %zu、%zu バイト)\n", libs[i], lib.members.size(), bin.size());
	}
}

int main(void)
{
	testRoundTrip();
	testSaveErrors();
	testLoadErrors();
	testSamples();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
