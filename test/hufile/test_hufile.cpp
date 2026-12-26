//--------------------------------------------------------------------------------------------------
// File		: test_hufile.cpp
// Desc		: hufile のテスト。ファイルの中身は、すべてコードで組み立てる（実物は置かない）。
//			: 環境変数 C62DEV_SAMPLES にフォルダーを入れると、そこの実物（LIST1.O など）の
//			: 読み込み→書き出しが、1バイトも変わらないことも調べる（なければ飛ばす）
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lib/hufile/hufile.h"
#include "lib/hufile/hucalc.h"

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

// .o の例（cseg 8バイト、bss 16バイト、公開2、外部1、デバッグあり）
static void MakeObj(HUFILE *f)
{
	init(f, HUKIND_OBJ);
	f->stamp = 0x31123456u;

	HUSEGMENT cs;
	cs.name = "cseg"; cs.flags = 1; cs.address = 0; cs.kind = HUSEG_KIND_MAKE(1); cs.extra = 0; cs.size = 8;
	for (u32 i = 0; i < 8; i++) { cs.data.push_back((u8)(0xA0 + i)); }
	cs.cmd.push_back(0x00); cs.cmd.push_back(0x08); cs.cmd.push_back(0x00);
	f->segments.push_back(cs);

	HUSEGMENT bs;
	bs.name = "bseg"; bs.flags = HUSEG_FLAG_BSS | 1; bs.address = 0; bs.kind = HUSEG_KIND_MAKE(3); bs.extra = 0; bs.size = 16;
	f->segments.push_back(bs);

	HUSYMBOL s1 = { "main", HUSYM_OBJ_MAKE(1, 0) };
	HUSYMBOL s2 = { "buf", HUSYM_OBJ_MAKE(2, 4) };
	f->publics.push_back(s1);
	f->publics.push_back(s2);
	f->externs.push_back("pio_putstr");

	f->debugCount = 1;
	const u8 tbl[8] = { 0xFF, 0x02, 0, 0, 0, 0, 0, 0 };
	f->debugTable.assign(tbl, tbl + 8);
	const char *str = "a.c";
	f->debugStrings.assign(str, str + 4);
}

static bool SameFile(const HUFILE *a, const HUFILE *b)
{
	if ((a->kind != b->kind) || (a->stamp != b->stamp) ||
		(a->reserved != b->reserved) || (a->segments.size() != b->segments.size()) ||
		(a->publics.size() != b->publics.size()) || (a->externs != b->externs) ||
		(a->debugCount != b->debugCount) || (a->debugTable != b->debugTable) || (a->debugStrings != b->debugStrings)) {
		return (false);
	}
	for (size_t i = 0; i < a->segments.size(); i++) {
		const HUSEGMENT *x = &a->segments[i];
		const HUSEGMENT *y = &b->segments[i];
		if ((x->name != y->name) || (x->flags != y->flags) || (x->address != y->address) || (x->kind != y->kind) ||
			(x->extra != y->extra) || (x->size != y->size) || (x->data != y->data) || (x->cmd != y->cmd)) {
			return (false);
		}
	}
	for (size_t i = 0; i < a->publics.size(); i++) {
		if ((a->publics[i].name != b->publics[i].name) || (a->publics[i].value != b->publics[i].value) || (a->publics[i].attr != b->publics[i].attr) || (a->publics[i].address != b->publics[i].address)) {
			return (false);
		}
	}
	return (true);
}

static void testRoundTrip(void)
{
	HUFILE f;
	MakeObj(&f);
	std::vector<u8> bin;
	std::string err;
	CHECK(save(&f, &bin, &err));

	// ヘッダの位置を、手計算の値と突き合わせる 
	CHECK(memcmp(&bin[0], "HuOBJ001", 8) == 0);
	CHECK_EQ(bin[8], 0x31);
	CHECK_EQ(bin[9], 0x12);
	CHECK_EQ(bin[11], 0x56);
	CHECK_EQ(bin[0x0F], 2);							// セグメント数
	CHECK_EQ(bin[0x13], 2);							// 公開数
	// 0x40 + 0x30*2 = 0xA0 が cseg の生データ。bss はなし。コマンドは 0xA8 
	CHECK_EQ(bin[0x40 + 0x13], 0xA0);
	CHECK_EQ(bin[0x40 + 0x17], 8);
	CHECK_EQ(bin[0x40 + 0x1B], 0xA8);
	CHECK_EQ(bin[0x40 + 0x1F], 3);
	CHECK_EQ(bin[0x40 + 0x30 + 0x13], 0xA8);		// bss: データ位置 = その時点
	CHECK_EQ(bin[0x40 + 0x30 + 0x17], 16);
	// 公開表: 0xAB、4×2、文字列 "main\0buf\0" = 9 
	CHECK_EQ(bin[0x17], 0xAB);
	CHECK_EQ(bin[0x1B], 8);
	CHECK_EQ(bin[0x1F], 9);
	CHECK_EQ(bin[0xAB], 0xA0);
	CHECK_EQ(bin[0xAC], 1);
	CHECK_EQ(bin[0xAB + 8], 'm');
	// 外部: 0xAB+8+9 = 0xBC、"pio_putstr\0" = 11 
	CHECK_EQ(bin[0x27], 0xBC);
	CHECK_EQ(bin[0x2B], 11);
	// デバッグ: 0xBC+11 = 0xC7 
	CHECK_EQ(bin[0x37], 0xC7);
	CHECK_EQ(bin[0x3B], 8);
	CHECK_EQ(bin[0x3F], 4);
	CHECK_EQ(bin.size(), 0xC7 + 8 + 4);

	HUFILE g;
	CHECK(load(bin.data(), bin.size(), &g, &err));
	CHECK(SameFile(&f, &g));
	std::vector<u8> bin2;
	CHECK(save(&g, &bin2, &err));
	CHECK(bin == bin2);

	// .ex（コマンドなし、外部なし、デバッグなし） 
	HUFILE e;
	init(&e, HUKIND_EXE);
	HUSEGMENT cs;
	cs.name = "cseg"; cs.flags = 0x1001; cs.address = 0x8000; cs.kind = HUSEG_KIND_MAKE(1); cs.extra = 0; cs.size = 4;
	cs.data.assign(4, 0x5A);
	e.segments.push_back(cs);
	HUSYMBOL m = { "main", HUSYM_EXE_MAKE(0x8000) };
	e.publics.push_back(m);
	CHECK(save(&e, &bin, &err));
	CHECK(memcmp(&bin[0], "HuEXE001", 8) == 0);
	CHECK_EQ(bin[0x40 + 0x1B], 0);					// コマンド位置 0
	CHECK_EQ(bin[0x27], 0);							// 外部位置 0
	CHECK_EQ(bin[0x37], 0);
	CHECK_EQ(bin.size(), 0x70 + 4 + 4 + 5);
	CHECK_EQ(bin[0x70 + 4], 0xA0);
	CHECK_EQ(bin[0x70 + 5], 0x00);
	CHECK_EQ(bin[0x70 + 6], 0x80);
	CHECK_EQ(HUSYM_EXE_ADDR(0xA0008000u), 0x8000);
	CHECK(load(bin.data(), bin.size(), &g, &err));
	CHECK(SameFile(&e, &g));
	CHECK(g.kind == HUKIND_EXE);

	// .ex の 0xA2 の形（6バイト）。0xA0（4バイト）と混ぜても、読み書きできる 
	{
		HUFILE w;
		init(&w, HUKIND_EXE);
		w.segments.push_back(cs);
		HUSYMBOL wide;
		wide.name = "sym_a";
		wide.attr = HUSYM_ATTR_WIDE;
		wide.value = 0xFFFFC000u;
		w.publics.push_back(wide);
		HUSYMBOL narrow = { "main", HUSYM_EXE_MAKE(0x8004) };
		w.publics.push_back(narrow);
		wide.name = "x";
		wide.value = 0x01000000u;
		w.publics.push_back(wide);
		std::vector<u8> wb;
		CHECK(save(&w, &wb, &err));
		CHECK_EQ(wb[0x1B], 6 + 4 + 6);							// 表の大きさ（下位1バイト）
		CHECK_EQ(wb[0x70 + 4], 0xA2);
		CHECK_EQ(wb[0x70 + 5], 0x00);
		CHECK_EQ(wb[0x70 + 6], 0xFF);
		CHECK_EQ(wb[0x70 + 9], 0x00);
		CHECK_EQ(wb[0x70 + 10], 0xA0);
		CHECK_EQ(wb[0x70 + 14], 0xA2);
		CHECK_EQ(wb[0x70 + 16], 0x01);
		HUFILE wg;
		CHECK(load(wb.data(), wb.size(), &wg, &err));
		CHECK(SameFile(&w, &wg));
		CHECK_EQ(wg.publics[0].value, 0xFFFFC000u);
		CHECK(wg.publics[0].attr == HUSYM_ATTR_WIDE);
		CHECK(wg.publics[1].attr == HUSYM_ATTR);
		CHECK_EQ(wg.publics[2].value, 0x01000000u);
		// 2バイト目が 0 でない、表の大きさが合わない 
		std::vector<u8> bad = wb;
		bad[0x70 + 5] = 0x01;
		CHECK(!load(bad.data(), bad.size(), &wg, &err));
		bad = wb;
		bad[0x1B] = 15;										// 表の大きさを、1つ減らす（文字列の位置もずれる）
		CHECK(!load(bad.data(), bad.size(), &wg, &err));
	}

	// .ex の 0xA6 の形（10バイト。gp との差とアドレス）。実物の fxlk の出力（near 変数2つと main）と同じ並び 
	{
		HUFILE w;
		init(&w, HUKIND_EXE);
		w.segments.push_back(cs);
		HUSYMBOL mn = { "main", HUSYM_EXE_MAKE(0x8000) };
		w.publics.push_back(mn);
		HUSYMBOL gp;
		gp.name = "v2";
		gp.attr = HUSYM_ATTR_GP;
		gp.value = 0xFFFF8000u;
		gp.address = 0x00008004u;
		w.publics.push_back(gp);
		gp.name = "v1";
		gp.value = 0xFFFF8004u;
		gp.address = 0x00008008u;
		w.publics.push_back(gp);
		std::vector<u8> wb;
		CHECK(save(&w, &wb, &err));
		CHECK_EQ(wb[0x1B], 4 + 10 + 10);						// 実物は 0x18
		CHECK_EQ(wb[0x70 + 4], 0xA0);
		CHECK_EQ(wb[0x70 + 8], 0xA6);
		CHECK_EQ(wb[0x70 + 9], 0x00);
		CHECK_EQ(wb[0x70 + 10], 0xFF);
		CHECK_EQ(wb[0x70 + 12], 0x80);
		CHECK_EQ(wb[0x70 + 13], 0x00);
		CHECK_EQ(wb[0x70 + 16], 0x80);
		CHECK_EQ(wb[0x70 + 17], 0x04);
		CHECK_EQ(wb[0x70 + 18], 0xA6);
		CHECK_EQ(wb[0x70 + 23], 0x04);
		CHECK_EQ(wb[0x70 + 27], 0x08);
		HUFILE wg;
		CHECK(load(wb.data(), wb.size(), &wg, &err));
		CHECK(SameFile(&w, &wg));
		CHECK(wg.publics[1].attr == HUSYM_ATTR_GP);
		CHECK_EQ(wg.publics[1].value, 0xFFFF8000u);
		CHECK_EQ(wg.publics[2].address, 0x8008u);
		std::vector<u8> bad = wb;
		bad[0x70 + 9] = 0x01;
		CHECK(!load(bad.data(), bad.size(), &wg, &err));
	}

	// 空（セグメントも、シンボルもない） 
	HUFILE z;
	init(&z, HUKIND_OBJ);
	CHECK(save(&z, &bin, &err));
	CHECK_EQ(bin.size(), 0x40);
	CHECK(load(bin.data(), bin.size(), &g, &err));
	CHECK(SameFile(&z, &g));
}

static void testSaveErrors(void)
{
	HUFILE f;
	std::vector<u8> bin;
	std::string err;

	MakeObj(&f);
	f.segments[0].name = "12345678901234567";
	CHECK(!save(&f, &bin, &err));
	CHECK(!err.empty());

	MakeObj(&f);
	f.segments[0].size = 9;
	CHECK(!save(&f, &bin, &err));

	MakeObj(&f);
	f.segments[1].data.push_back(1);
	CHECK(!save(&f, &bin, &err));

	MakeObj(&f);
	f.publics[0].name = std::string("a\0b", 3);
	CHECK(!save(&f, &bin, &err));

	MakeObj(&f);
	f.kind = HUKIND_EXE;
	CHECK(!save(&f, &bin, &err));		// .ex にコマンドは置けない

	MakeObj(&f);
	f.debugCount = 0;
	CHECK(!save(&f, &bin, &err));
}

static void testLoadErrors(void)
{
	HUFILE f, g;
	MakeObj(&f);
	std::vector<u8> good;
	std::string err;
	CHECK(save(&f, &good, &err));

	// 短い 
	CHECK(!load(good.data(), 0x3F, &g, &err));
	CHECK(!load(good.data(), 0, &g, nullptr));
	// 途中で切れている（どこで切っても失敗する） 
	for (size_t n = 0x40; n < good.size(); n++) {
		bool ok = load(good.data(), n, &g, &err);
		// 末尾（デバッグ文字列の一部）が足りないものも含めて、すべて失敗する 
		CHECK(!ok);
	}
	// 識別子 
	std::vector<u8> b = good;
	b[0] = 'X';
	CHECK(!load(b.data(), b.size(), &g, &err));
	b = good; b[5] = '2';
	CHECK(!load(b.data(), b.size(), &g, &err));
	// 数が大きすぎる 
	b = good; Put32(&b, 0x0C, 0xFFFFFFFFu);
	CHECK(!load(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x10, 0xFFFFFFFFu);
	CHECK(!load(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x20, 0xFFFFFFFFu);
	CHECK(!load(b.data(), b.size(), &g, &err));
	// 位置があふれる 
	b = good; Put32(&b, 0x14, 0xFFFFFFF0u);
	CHECK(!load(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x40 + 0x10, 0xFFFFFFF0u);
	CHECK(!load(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x40 + 0x18, 0xFFFFFFF0u);
	CHECK(!load(b.data(), b.size(), &g, &err));
	b = good; Put32(&b, 0x34, 0xFFFFFFF0u);
	CHECK(!load(b.data(), b.size(), &g, &err));
	// 公開表の大きさが合わない 
	b = good; Put32(&b, 0x18, 4);
	CHECK(!load(b.data(), b.size(), &g, &err));
	// 文字列の NUL がない（"main\0buf\0" の最後の NUL を潰す） 
	b = good; b[0xAB + 8 + 8] = 'x';
	CHECK(!load(b.data(), b.size(), &g, &err));
	// 文字列が余る（個数を減らす） 
	b = good; Put32(&b, 0x10, 1); Put32(&b, 0x18, 4);
	CHECK(!load(b.data(), b.size(), &g, &err));
	// 個数が0なのに外部文字列がある 
	b = good; Put32(&b, 0x20, 0);
	CHECK(!load(b.data(), b.size(), &g, &err));
	// デバッグ個数があるのに大きさ0 
	b = good; Put32(&b, 0x38, 0); Put32(&b, 0x3C, 0);
	CHECK(!load(b.data(), b.size(), &g, &err));
	// 元は読める 
	CHECK(load(good.data(), good.size(), &g, &err));
}

static std::vector<u8> Bytes(const char *hex)
{
	std::vector<u8> v;
	unsigned x;
	for (const char *p = hex; *p != 0; ) {
		if (*p == ' ') { p++; continue; }
		sscanf(p, "%2x", &x);
		v.push_back((u8)x);
		p += 2;
	}
	return (v);
}

static void testRelocs(void)
{
	// LIST1.O と同じ形（hi1、lo、jal）
	std::vector<u8> cmd = Bytes("00 08 80 00 17 01 00 1a 00 04 80 00 10 01 00 1a 00 02 80 00 1b ff 00 01 00 00");
	std::vector<HURELOC> r;
	std::string err;
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK_EQ(r.size(), 3);
	CHECK_EQ(r[0].pos, 8);
	CHECK_EQ(r[0].kind, HUREL_KIND_HI1);
	CHECK_EQ(r[0].seg, 1);
	CHECK_EQ(r[0].value, 0x1A);
	CHECK_EQ(r[1].pos, 12);
	CHECK_EQ(r[1].kind, HUREL_KIND_LO16);
	CHECK_EQ(r[2].pos, 14);
	CHECK_EQ(r[2].kind, HUREL_KIND_JAL26);
	CHECK_EQ(r[2].seg, HUREL_SEG_EXTERN);
	CHECK_EQ(r[2].value, 1);
	std::vector<u8> back;
	CHECK(encodeRelocs(&r, &back, &err));
	CHECK(back == cmd);

	// 絶対アドレス（_STARTUP.O の jal）
	cmd = Bytes("06 66 81 00 1b 00 ff f0 00 0c 00 00");
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK_EQ(r.size(), 1);
	CHECK_EQ(r[0].pos, 0x666);
	CHECK_EQ(r[0].flag, HUREL_FLAG_ABS);
	CHECK_EQ(r[0].value, 0xFFF0000Cu);
	CHECK(encodeRelocs(&r, &back, &err));
	CHECK(back == cmd);

	// 先頭（位置0）の記録は、進める量なしで始まる
	cmd = Bytes("80 00 1b 02 00 00 00 04 80 00 1b 02 00 06 00 00");
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK_EQ(r.size(), 2);
	CHECK_EQ(r[0].pos, 0);
	CHECK_EQ(r[1].pos, 4);
	CHECK_EQ(r[1].value, 6);
	CHECK(encodeRelocs(&r, &back, &err));
	CHECK(back == cmd);

	// 0x7FFF を超えて進めるときは、分ける
	{
		struct { u32 pos; const char *cmd; } gaps[] = {
			{ 0x7FFF, "7f ff 80 00 1b 02 00 00 00 00" },
			{ 0x8000, "7f ff 00 01 80 00 1b 02 00 00 00 00" },
			{ 0xFFFE, "7f ff 7f ff 80 00 1b 02 00 00 00 00" },
			{ 0x12345, "7f ff 7f ff 23 47 80 00 1b 02 00 00 00 00" },
		};
		for (size_t i = 0; i < sizeof(gaps) / sizeof(gaps[0]); i++) {
			cmd = Bytes(gaps[i].cmd);
			CHECK(decodeRelocs(&cmd, &r, &err));
			CHECK_EQ(r.size(), 1);
			CHECK_EQ(r[0].pos, gaps[i].pos);
			CHECK(encodeRelocs(&r, &back, &err));
			CHECK(back == cmd);
		}
	}

	// 0x81 で、セグメント番号つき（オフセットが 0xFFFF を超える参照）
	cmd = Bytes("00 02 81 00 17 07 00 01 23 44 00 00");
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK_EQ(r.size(), 1);
	CHECK_EQ(r[0].seg, 7);
	CHECK_EQ(r[0].value, 0x12344);
	CHECK(encodeRelocs(&r, &back, &err));
	CHECK(back == cmd);

	// シンボルに足す数。16ビットは符号つき
	cmd = Bytes("00 02 82 05 00 01 ff fc 00 04 83 03 00 02 00 01 23 45 00 00");
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK_EQ(r.size(), 2);
	CHECK_EQ(r[0].kind, HUREL_KIND_DISP16);
	CHECK_EQ(r[0].seg, HUREL_SEG_EXTERN);
	CHECK_EQ(r[0].value, 1);
	CHECK_EQ(r[0].addend, 0xFFFFFFFCu);
	CHECK_EQ(r[1].addend, 0x12345);
	CHECK(encodeRelocs(&r, &back, &err));
	CHECK(back == cmd);

	// 計算の手順（2 + 外部シンボル1、-(セグメント2 の 0x12344)）
	cmd = Bytes("00 2c 84 00 00 02 84 ff 00 01 89 0e 88 05 00 04 85 02 00 01 23 44 89 02 88 03 00 00");
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK_EQ(r.size(), 2);
	CHECK_EQ(r[0].flag, HUREL_FLAG_STORE);
	CHECK_EQ(r[0].kind, HUREL_KIND_DISP16);
	CHECK_EQ(r[0].terms.size(), 3);
	CHECK(r[0].terms[2].isOp);
	CHECK_EQ(r[0].terms[2].code, HUOP_ADD);
	CHECK_EQ(r[1].pos, 0x30);
	CHECK_EQ(r[1].terms[0].value, 0x12344);
	CHECK(encodeRelocs(&r, &back, &err));
	CHECK(back == cmd);

	// 記録なし
	cmd = Bytes("00 00");
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK(r.empty());
	CHECK(encodeRelocs(&r, &back, &err));
	CHECK(back == cmd);
	cmd.clear();
	CHECK(decodeRelocs(&cmd, &r, &err));
	CHECK(r.empty());

	// 解釈できないもの
	static const char *Bad[] = {
		"00 02 84 00 00 00 00 00",						// 計算の手順が、書き込みの前に終わっている
		"00 02 8a 00 00 00 00 00",						// 知らないフラグ
		"00 02 84 ff 00 01 89 0e 88 03 00 00",			// + の右がない
		"00 02 84 ff 00 01 84 00 00 01 88 03 00 00",	// 値が2つ残る
		"00 02 88 03 00 00",							// 値がない
		"00 02 84 ff 00 01 88 99 00 00",				// 種類
		"00 02 82 99 00 01 00 00 00 00",				// 種類
		"00 02 85 ff 00 00",							// 途中まで
		"00 02 83 03 00 01 00 00",						// 途中まで
	};
	for (size_t i = 0; i < sizeof(Bad) / sizeof(Bad[0]); i++) {
		cmd = Bytes(Bad[i]);
		CHECK(!decodeRelocs(&cmd, &r, &err));
	}
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("00 02 80 00 99 01 00 00 00 00");	// 種類
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("00 02 80 00 17 01 00");			// 途中まで
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("00 02 80 00 17 01 00 00");			// 終端なし
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("00 02");							// 終端なし（短い）
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("00 00 00 00");						// 終端の後ろに続き
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("00 02 81 00 1b ff 00 00 00 01 00 00");	// 0x81 の外部シンボル
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("00 02 00 00");						// 進めた後に、記録がない
	CHECK(!decodeRelocs(&cmd, &r, &err));
	cmd = Bytes("80 00 1b 02 00 00 80 00 1b 02 00 00 00 00");	// 同じ位置に2つ
	CHECK(!decodeRelocs(&cmd, &r, &err));

	// 書き出しの入力エラー
	HURELOC a = { 4, HUREL_FLAG_REF, HUREL_KIND_LO16, 1, 0, 0, {} };
	HURELOC b = { 4, HUREL_FLAG_REF, HUREL_KIND_LO16, 1, 0, 0, {} };
	std::vector<HURELOC> two;
	two.push_back(a); two.push_back(b);
	CHECK(!encodeRelocs(&two, &back, &err));		// 位置が増えていない
	two.clear();
	a.pos = 4; a.value = 0x10000;
	two.push_back(a);
	CHECK(!encodeRelocs(&two, &back, &err));		// オフセットが大きい
	two.clear();
	a.value = 0; a.flag = 0x8A;
	two.push_back(a);
	CHECK(!encodeRelocs(&two, &back, &err));		// フラグ
}

// 実物のコマンドデータが、解釈→書き出しで同じになるか（解釈できないものは数えるだけ）
static void CheckRelocsOf(const HUFILE *f, int *okCount, int *skipCount)
{
	for (size_t i = 0; i < f->segments.size(); i++) {
		const std::vector<u8> *cmd = &f->segments[i].cmd;
		if (cmd->empty()) {
			continue;
		}
		std::vector<HURELOC> r;
		std::string err;
		if (!decodeRelocs(cmd, &r, &err)) {
			(*skipCount)++;
			continue;
		}
		std::vector<u8> back;
		CHECK(encodeRelocs(&r, &back, &err));
		CHECK(back == *cmd);
		(*okCount)++;
	}
}

static void testSamples(void)
{
	const char *dir = getenv("C62DEV_SAMPLES");
	if (dir == nullptr) {
		printf("C62DEV_SAMPLES なし: 実物のテストは飛ばす\n");
		return;
	}
	// フォルダーの中の、これらの名前を探す（なければ飛ばす） 
	const char *names[] = { "LIST1.O", "LIST1.EX", "_STACK.O", "_STARTUP.O", "p_entry.o", "TEST1.O", "TEST2A.O", "TEST2B.O" };
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		std::string path = std::string(dir) + "/" + names[i];
		FILE *fp = fopen(path.c_str(), "rb");
		if (fp == nullptr) {
			printf("  %s: なし\n", names[i]);
			continue;
		}
		std::vector<u8> bin;
		u8 buf[4096];
		size_t n;
		while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
			bin.insert(bin.end(), buf, buf + n);
		}
		fclose(fp);
		HUFILE f;
		std::string err;
		bool ok = load(bin.data(), bin.size(), &f, &err);
		if (!ok) { printf("  %s: %s\n", names[i], err.c_str()); }
		CHECK(ok);
		std::vector<u8> out;
		CHECK(save(&f, &out, &err));
		bool same = (out == bin);
		if (!same) { printf("  %s: 書き出しが一致しない (%zu vs %zu)\n", names[i], out.size(), bin.size()); }
		CHECK(same);
		printf("  %s: 一致 (%zu バイト)\n", names[i], bin.size());
		int relOk = 0, relSkip = 0;
		CheckRelocsOf(&f, &relOk, &relSkip);
		printf("    リロケーション: 一致 %d、未対応 %d\n", relOk, relSkip);
	}

	// ライブラリ（.A）: 中の HuOBJ を探して、1つずつ読む
	const char *libs[] = { "PIOLIB.A", "VPSGLIB.A", "FILELIB.A", "LIBAGL.A", "LIBASL.A", "LIBFARL.A", "VLIB.A" };
	for (size_t i = 0; i < sizeof(libs) / sizeof(libs[0]); i++) {
		std::string path = std::string(dir) + "/" + libs[i];
		FILE *fp = fopen(path.c_str(), "rb");
		if (fp == nullptr) {
			continue;
		}
		std::vector<u8> bin;
		u8 buf[4096];
		size_t n;
		while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
			bin.insert(bin.end(), buf, buf + n);
		}
		fclose(fp);
		int members = 0, ok = 0, skip = 0;
		for (size_t off = 0; off + 9 <= bin.size(); off++) {
			if (memcmp(&bin[off], "HuOBJ001", 8) != 0) {
				continue;
			}
			HUFILE f;
			std::string err;
			if (!load(&bin[off], bin.size() - off, &f, &err)) {
				continue;
			}
			members++;
			CheckRelocsOf(&f, &ok, &skip);
		}
		printf("  %s: 部品 %d、リロケーション 一致 %d、未対応 %d\n", libs[i], members, ok, skip);
	}
}

int main(void)
{
	testRoundTrip();
	testSaveErrors();
	testLoadErrors();
	testRelocs();
	testSamples();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
