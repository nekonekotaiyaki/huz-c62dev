//--------------------------------------------------------------------------------------------------
// File		: test_linker.cpp
// Desc		: リンカーのテスト。入力は、コードで組み立てる（実物は置かない）。
//			: 環境変数 C62DEV_SAMPLES に、LIST1.O、LIST1.EX、PIOLIB.A の入ったフォルダーを入れると、
//			: LIST1.O と PIOLIB.A をリンクした結果が LIST1.EX と一致することも調べる（なければ飛ばす）
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lk/linker.h"
#include "lk/outfmt.h"

using namespace c62dev::hufile;
using namespace c62dev::lk;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_EQ(a, b)	do { gCount++; if ((u64)(a) != (u64)(b)) { gFail++; printf("FAIL %s:%d: %s == %s (0x%llX vs 0x%llX)\n", __FILE__, __LINE__, #a, #b, (unsigned long long)(a), (unsigned long long)(b)); } } while (0)

// セグメントを足す。id は種類番号
static HUSEGMENT *AddSeg(HUFILE *f, const char *name, u32 id, u32 flags, u32 size)
{
	HUSEGMENT s;
	s.name = name; s.flags = flags; s.address = 0; s.kind = HUSEG_KIND_MAKE(id); s.extra = 0; s.size = size;
	if (!(flags & HUSEG_FLAG_BSS)) {
		s.data.assign(size, 0);
	}
	f->segments.push_back(s);
	return (&f->segments.back());
}

static void AddPub(HUFILE *f, const char *name, u32 id, u32 off)
{
	HUSYMBOL s = { name, HUSYM_OBJ_MAKE(id, off) };
	f->publics.push_back(s);
}

static void SetRelocs(HUSEGMENT *s, const std::vector<HURELOC> &r)
{
	std::string err;
	encodeRelocs(&r, &s->cmd, &err);
}

static HURELOC Rel(u32 pos, u16 kind, u8 seg, u32 value)
{
	HURELOC r = { pos, HUREL_FLAG_REF, kind, seg, value, 0, {} };
	return (r);
}

static void SetHw(HUSEGMENT *s, u32 pos, u32 v)
{
	s->data[pos] = (u8)v;
	s->data[pos + 1] = (u8)(v >> 8);
}

static u32 Hw(const HUSEGMENT *s, u32 pos)
{
	return ((u32)s->data[pos] | ((u32)s->data[pos + 1] << 8));
}

static const HUSEGMENT *FindSeg(const HUFILE *f, const char *name)
{
	for (size_t i = 0; i < f->segments.size(); i++) {
		if (f->segments[i].name == name) {
			return (&f->segments[i]);
		}
	}
	return (nullptr);
}

static u32 PubAddr(const HUFILE *f, const char *name)
{
	for (size_t i = 0; i < f->publics.size(); i++) {
		if (f->publics[i].name == name) {
			if (f->publics[i].attr == HUSYM_ATTR_GP) {
				return (f->publics[i].address);
			}
			return ((f->publics[i].attr == HUSYM_ATTR_WIDE) ? f->publics[i].value : HUSYM_EXE_ADDR(f->publics[i].value));
		}
	}
	return (0xFFFFFFFFu);
}

// 基本の2ファイル 
//   A: cseg 16バイト（movhi@0、movea@4、jal@8、word32@12）、dseg 8バイト
//   B: cseg 8バイト（func = +4）、dseg 8バイト（sym_b = +0）
static void MakeA(HUFILE *a)
{
	init(a, HUKIND_OBJ);
	HUSEGMENT *cs = AddSeg(a, "cseg", 1, 1, 16);
	SetHw(cs, 0, 0xE000); SetHw(cs, 4, 0xA000); SetHw(cs, 8, 0xAC00);
	std::vector<HURELOC> r;
	r.push_back(Rel(2, HUREL_KIND_HI1, HUREL_SEG_EXTERN, 1));
	r.push_back(Rel(6, HUREL_KIND_LO16, HUREL_SEG_EXTERN, 1));
	r.push_back(Rel(8, HUREL_KIND_JAL26, HUREL_SEG_EXTERN, 2));
	r.push_back(Rel(12, HUREL_KIND_WORD32, 2, 4));
	SetRelocs(cs, r);
	AddSeg(a, "dseg", 2, 2, 8);
	AddPub(a, "main", 1, 0);
	a->externs.push_back("sym_b");
	a->externs.push_back("func");
}

static void MakeB(HUFILE *b)
{
	init(b, HUKIND_OBJ);
	HUSEGMENT *cs = AddSeg(b, "cseg", 1, 1, 8);
	cs->data[4] = 0x11;
	std::vector<HURELOC> r;
	SetRelocs(cs, r);
	AddSeg(b, "dseg", 2, 2, 8);
	AddPub(b, "func", 1, 4);
	AddPub(b, "sym_b", 2, 0);
}

static LKOBJECT Obj(const char *name, const HUFILE &f)
{
	LKOBJECT o;
	o.name = name;
	o.file = f;
	return (o);
}

static void testBasic(void)
{
	HUFILE a, b, out;
	MakeA(&a);
	MakeB(&b);
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	LKPLACE pl;
	pl.segments.push_back("dseg");
	pl.address = 0x18010;
	pl.maxSize = 16;
	cfg.places.push_back(pl);
	cfg.stamp = 0x31000000u;
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	if (!err.empty()) { printf("  %s\n", err.c_str()); }

	CHECK(out.kind == HUKIND_EXE);
	CHECK_EQ(out.stamp, 0x31000000u);
	CHECK_EQ(out.segments.size(), 2);
	const HUSEGMENT *cs = FindSeg(&out, "cseg");
	const HUSEGMENT *ds = FindSeg(&out, "dseg");
	CHECK(cs != nullptr);
	CHECK(ds != nullptr);
	if ((cs == nullptr) || (ds == nullptr)) {
		return;
	}
	CHECK_EQ(cs->address, 0x8000);
	CHECK_EQ(cs->size, 24);
	CHECK_EQ(cs->flags, 0x1001);
	CHECK_EQ(HUSEG_KIND_NO(cs->kind), 2);			// -p に書いた dseg が 1
	CHECK_EQ(ds->address, 0x18010);
	CHECK_EQ(ds->size, 16);
	CHECK_EQ(HUSEG_KIND_NO(ds->kind), 1);
	// 手計算: sym_b = 0x18010 + 8 = 0x18018、func = 0x8000 + 16 + 4 = 0x8014、jal の pc = 0x8008 
	CHECK_EQ(Hw(cs, 0), 0xE000);
	CHECK_EQ(Hw(cs, 2), 0x0002);		// hi1(0x18018) = 1 + bit15
	CHECK_EQ(Hw(cs, 6), 0x8018);		// lo
	CHECK_EQ(Hw(cs, 8), 0xAC00);
	CHECK_EQ(Hw(cs, 10), 0x000C);		// 0x8014 - 0x8008
	CHECK_EQ(Hw(cs, 12), 0x8014);		// word32 = 0x18014（A の dseg + 4）
	CHECK_EQ(Hw(cs, 14), 0x0001);
	CHECK_EQ(cs->data[16 + 4], 0x11);	// B の cseg は、そのまま
	// 公開シンボルは、アドレスの順 
	CHECK_EQ(out.publics.size(), 3);
	CHECK(out.publics[0].name == "main");
	CHECK(out.publics[1].name == "func");
	CHECK(out.publics[2].name == "sym_b");
	CHECK_EQ(PubAddr(&out, "main"), 0x8000);
	CHECK_EQ(PubAddr(&out, "func"), 0x8014);
	CHECK_EQ(PubAddr(&out, "sym_b"), 0x18018);
	CHECK_EQ(out.publics[0].value >> 24, 0xA0);

	// 作ったものは、.ex として書き出して、読み直せる 
	std::vector<u8> bin;
	HUFILE back;
	CHECK(save(&out, &bin, &err));
	CHECK(load(bin.data(), bin.size(), &back, &err));
	CHECK(back.kind == HUKIND_EXE);

	// 配置指定がないときは、cseg、dseg の順に連続（dseg は cseg の直後） 
	cfg.places.clear();
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	CHECK_EQ(FindSeg(&out, "dseg")->address, 0x8000 + 24);
	// 先頭の指定 
	cfg.base = 0x100000;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	CHECK_EQ(FindSeg(&out, "cseg")->address, 0x100000);
	CHECK_EQ(PubAddr(&out, "func"), 0x100014);
}

// 公開シンボルの形（0xA0 と 0xA2）と、_E 
static void testWide(void)
{
	// cseg 24バイトだけの .o（公開 sym_a = 0、main = 4） 
	HUFILE o;
	init(&o, HUKIND_OBJ);
	HUSEGMENT *cs = AddSeg(&o, "cseg", 1, 1, 24);
	(void)cs;
	AddPub(&o, "sym_a", 1, 0);
	AddPub(&o, "main", 1, 4);
	struct CASE {
		u32		address;
		bool	wide;
	};
	// 実物の fxlk の結果: 0xFFFF までは 0xA0、0x10026 から上は 0xA2 
	CASE cases[] = { { 0x8000, false }, { 0xFFFA, false }, { 0x10000, true }, { 0x00FFFFF0, true }, { 0x01000000, true }, { 0xFFFFC000u, true } };
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		std::vector<LKOBJECT> objs;
		objs.push_back(Obj("t.o", o));
		std::vector<LKLIBRARY> libs;
		LKCONFIG cfg;
		initConfig(&cfg);
		cfg.base = cases[i].address;
		HUFILE out;
		std::string err;
		CHECK(link(&objs, &libs, &cfg, &out, &err));
		CHECK_EQ(out.publics.size(), 2);
		for (size_t k = 0; k < out.publics.size(); k++) {
			CHECK_EQ(out.publics[k].attr == HUSYM_ATTR_WIDE, cases[i].wide);
		}
		CHECK_EQ(PubAddr(&out, "sym_a"), cases[i].address);
		CHECK_EQ(PubAddr(&out, "main"), cases[i].address + 4);
		// 書き出して読み直しても同じ 
		std::vector<u8> bin;
		HUFILE back;
		CHECK(save(&out, &bin, &err));
		CHECK(load(bin.data(), bin.size(), &back, &err));
		CHECK_EQ(PubAddr(&back, "main"), cases[i].address + 4);
		CHECK_EQ(bin.size(), 0x40 + 0x30 + 24 + (cases[i].wide ? 12 : 8) + 11 + 0);
	}
}

// offset クラスのシンボルは 0xA6（実物の fxlk の near 変数2つの出力と同じ値）。cseg の main は 0xA0 のまま 
static void testGpSymbols(void)
{
	HUFILE o;
	init(&o, HUKIND_OBJ);
	AddSeg(&o, "cseg", 1, 0x01, 4);
	AddSeg(&o, "gdseg", 5, 0x42, 4);
	AddSeg(&o, "gbseg", 6, 0x44, 4);
	AddPub(&o, "main", 1, 0);
	AddPub(&o, "v2", 5, 0);
	AddPub(&o, "v1", 6, 0);
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("t.o", o));
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	HUFILE out;
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	CHECK_EQ(FindSeg(&out, "gdseg")->address, 0x8004);
	CHECK_EQ(FindSeg(&out, "gbseg")->address, 0x8008);
	CHECK_EQ(out.publics.size(), 3);
	CHECK(out.publics[0].attr == HUSYM_ATTR);
	CHECK_EQ(HUSYM_EXE_ADDR(out.publics[0].value), 0x8000);
	CHECK(out.publics[1].attr == HUSYM_ATTR_GP);
	CHECK_EQ(out.publics[1].value, 0xFFFF8000u);		// 0x8004 - gp（0x10004）
	CHECK_EQ(out.publics[1].address, 0x8004u);
	CHECK(out.publics[2].attr == HUSYM_ATTR_GP);
	CHECK_EQ(out.publics[2].value, 0xFFFF8004u);
	CHECK_EQ(out.publics[2].address, 0x8008u);
	// 実物の fxlk のマップと同じ _S、_E（gp の分の 0x8000 を足す） 
	std::vector<u8> bin;
	HUFILE back;
	CHECK(save(&out, &bin, &err));
	CHECK_EQ(bin.size(), 0x40 + 0x30 * 3 + 4 + 4 + 24 + 11);
	CHECK(load(bin.data(), bin.size(), &back, &err));
	CHECK_EQ(back.publics[2].address, 0x8008u);
}

static void testLibrary(void)
{
	// A（main）が lib_x を呼び、lib の中の x.o が lib_y を呼ぶ。y.o は x.o の後ろに取り込まれる。
	// z.o は誰も呼ばないので、取り込まれない。各 cseg は nop（2バイト）から始める
	HUFILE a, x, y, z;
	init(&a, HUKIND_OBJ);
	HUSEGMENT *cs = AddSeg(&a, "cseg", 1, 1, 6);
	SetHw(cs, 2, 0xAC00);
	std::vector<HURELOC> r;
	r.push_back(Rel(2, HUREL_KIND_JAL26, HUREL_SEG_EXTERN, 1));
	SetRelocs(cs, r);
	AddPub(&a, "main", 1, 0);
	a.externs.push_back("lib_x");

	init(&x, HUKIND_OBJ);
	cs = AddSeg(&x, "cseg", 1, 1, 8);
	SetHw(cs, 2, 0xAC00);
	SetRelocs(cs, r);
	x.segments[0].cmd.clear();
	std::vector<HURELOC> rx;
	rx.push_back(Rel(2, HUREL_KIND_JAL26, HUREL_SEG_EXTERN, 1));
	SetRelocs(&x.segments[0], rx);
	AddPub(&x, "lib_x", 1, 0);
	x.externs.push_back("lib_y");

	init(&y, HUKIND_OBJ);
	AddSeg(&y, "cseg", 1, 1, 4);
	AddPub(&y, "lib_y", 1, 0);
	init(&z, HUKIND_OBJ);
	AddSeg(&z, "cseg", 1, 1, 4);
	AddPub(&z, "lib_z", 1, 0);

	// 表の順は、z、y、x（取り込みの順が、表の順でないことを確かめる） 
	LKLIBRARY lib;
	lib.name = "t.A";
	initLib(&lib.lib);
	const HUFILE *list[] = { &z, &y, &x };
	const char *names[] = { "z.o", "y.o", "x.o" };
	for (int i = 0; i < 3; i++) {
		HULIBMEMBER m;
		memset(m.info, 0, sizeof(m.info));
		m.name = names[i];
		std::string err;
		save(list[i], &m.data, &err);
		lib.lib.members.push_back(m);
	}
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	std::vector<LKLIBRARY> libs;
	libs.push_back(lib);
	LKCONFIG cfg;
	initConfig(&cfg);
	HUFILE out;
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	if (!err.empty()) { printf("  %s\n", err.c_str()); }
	CHECK_EQ(out.publics.size(), 3);
	CHECK(out.publics[0].name == "main");
	CHECK(out.publics[1].name == "lib_x");
	CHECK(out.publics[2].name == "lib_y");
	CHECK_EQ(PubAddr(&out, "lib_x"), 0x8006);
	CHECK_EQ(PubAddr(&out, "lib_y"), 0x800E);
	const HUSEGMENT *s = FindSeg(&out, "cseg");
	CHECK_EQ(s->size, 18);
	CHECK_EQ(Hw(s, 4), 4);				// main の jal（pc 0x8002）: 0x8006 - 0x8002
	CHECK_EQ(Hw(s, 6 + 4), 6);			// x の jal（pc 0x8008）: 0x800E - 0x8008

	// 入力の .o が先に定義していれば、.A からは取り込まない（重複にならない） 
	objs.push_back(Obj("y2.o", y));
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	CHECK_EQ(out.publics.size(), 3);
	CHECK(out.publics[1].name == "lib_y");
	CHECK(out.publics[2].name == "lib_x");
	CHECK_EQ(PubAddr(&out, "lib_y"), 0x8006);
	CHECK_EQ(PubAddr(&out, "lib_x"), 0x800A);
	CHECK_EQ(Hw(FindSeg(&out, "cseg"), 12), 0xAFFF);		// x の jal（pc 0x800C）: 0x8006 - 0x800C = -6
	CHECK_EQ(Hw(FindSeg(&out, "cseg"), 14), 0xFFFA);
}

static void testSpecial(void)
{
	// _S、_E、gp 相対 
	HUFILE a;
	init(&a, HUKIND_OBJ);
	HUSEGMENT *cs = AddSeg(&a, "cseg", 1, 1, 16);
	SetHw(cs, 0, 0xA000); SetHw(cs, 4, 0xA000); SetHw(cs, 8, 0xA000);
	std::vector<HURELOC> r;
	r.push_back(Rel(2, HUREL_KIND_LO16, HUREL_SEG_EXTERN, 1));		// _Sgdseg
	r.push_back(Rel(6, HUREL_KIND_LO16, HUREL_SEG_EXTERN, 2));		// _Ecseg
	r.push_back(Rel(10, HUREL_KIND_DISP16, HUREL_SEG_EXTERN, 3));	// data2（gp 相対）
	SetRelocs(cs, r);
	AddSeg(&a, "gdseg", 5, 0x42, 16);
	AddPub(&a, "data2", 5, 8);
	AddPub(&a, "main", 1, 0);
	a.externs.push_back("_Sgdseg");
	a.externs.push_back("_Ecseg");
	a.externs.push_back("data2");
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	LKPLACE pl;
	pl.segments.push_back("gdseg");
	pl.address = 0x100000;
	pl.maxSize = 0;
	cfg.places.push_back(pl);
	HUFILE out;
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	if (!err.empty()) { printf("  %s\n", err.c_str()); }
	const HUSEGMENT *s = FindSeg(&out, "cseg");
	CHECK_EQ(Hw(s, 2), 0x8000);			// _Sgdseg = 0x100000 + 0x8000 の下位16ビット
	CHECK_EQ(Hw(s, 6), 0x8010);			// _Ecseg = 0x8000 + 16（最後のバイトの次。実物の fxlk のマップと同じ）
	CHECK_EQ(Hw(s, 10), 0x8008);		// 8 - 0x8000 の下位16ビット
	CHECK_EQ(PubAddr(&out, "data2"), 0x100008);

	// gp 相対の参照先が特殊シンボルのときは、エラー（gdseg だけの入力でも） 
	{
		HUFILE g;
		init(&g, HUKIND_OBJ);
		HUSEGMENT *gs = AddSeg(&g, "gdseg", 5, 0x42, 16);
		std::vector<HURELOC> gr;
		gr.push_back(Rel(2, HUREL_KIND_DISP16, HUREL_SEG_EXTERN, 1));
		SetRelocs(gs, gr);
		g.externs.push_back("_Sgdseg");
		std::vector<LKOBJECT> go;
		go.push_back(Obj("g.o", g));
		LKCONFIG gc;
		initConfig(&gc);
		CHECK(!link(&go, &libs, &gc, &out, &err));
	}

	// gp 相対でない参照先、範囲外 
	HUFILE b = a;
	b.segments[0].cmd.clear();
	r.clear();
	r.push_back(Rel(2, HUREL_KIND_DISP16, 1, 0));
	SetRelocs(&b.segments[0], r);
	objs.clear();
	objs.push_back(Obj("b.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	// gp 相対の範囲外: gdseg の合計が 64KB を超えて、data2 のオフセットが 0x10008 になる
	HUFILE big, c;
	init(&big, HUKIND_OBJ);
	AddSeg(&big, "gdseg", 5, 0x42, 0x10000);
	c = a;
	objs.clear();
	objs.push_back(Obj("a.o", c));
	objs.push_back(Obj("big.o", big));
	cfg.places.clear();
	CHECK(link(&objs, &libs, &cfg, &out, &err));			// a が先なら、data2 のオフセットは 8
	objs.clear();
	objs.push_back(Obj("big.o", big));
	objs.push_back(Obj("a.o", c));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));			// big が先なら、0x10008
	CHECK(err.find("gp") != std::string::npos);
}

static void testClasses(void)
{
	// フラグで zero、offset クラスを見分ける。名前は何でもよい（Zx、Gx、Gy は fxcc の #pragma defseg と同じ名前の例）
	// cseg: nop@0 の後ろに、ld（16ビットのオフセット）が 3 つ（位置 2、6、10）
	HUFILE a;
	init(&a, HUKIND_OBJ);
	HUSEGMENT *cs = AddSeg(&a, "cseg", 1, 1, 12);
	std::vector<HURELOC> r;
	r.push_back(Rel(2, HUREL_KIND_DISP16, 7, 4));					// Zx の +4（zero クラス）
	r.push_back(Rel(6, HUREL_KIND_DISP16, 8, 0));					// Gx の先頭（offset クラス）
	r.push_back(Rel(10, HUREL_KIND_DISP16, 9, 0));					// Gy の先頭（offset クラス）
	SetRelocs(cs, r);
	AddSeg(&a, "Gx", 8, HUSEG_FLAG_DATA | HUSEG_FLAG_OFFSET, 4);
	AddSeg(&a, "Gy", 9, HUSEG_FLAG_BSS | HUSEG_FLAG_OFFSET, 4);
	AddSeg(&a, "Zx", 7, HUSEG_FLAG_BSS | HUSEG_FLAG_ZERO, 8);

	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	LKPLACE pz, pg;
	pz.segments.push_back("Zx");
	pz.address = 0x7F00;
	pz.maxSize = 0;
	pg.segments.push_back("Gx");
	pg.segments.push_back("Gy");
	pg.address = 0x20000;
	pg.maxSize = 0;
	cfg.places.push_back(pz);
	cfg.places.push_back(pg);
	HUFILE out;
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	if (!err.empty()) { printf("  %s\n", err.c_str()); }
	const HUSEGMENT *s = FindSeg(&out, "cseg");
	// gp = 一番低い offset クラス（Gx）+ 0x8000 = 0x28000 
	CHECK_EQ(Hw(s, 2), 0x7F04);			// Qa: 絶対アドレス 0x7F04
	CHECK_EQ(Hw(s, 6), 0x8000);			// Gx: 0x20000 - 0x28000 = -0x8000
	CHECK_EQ(Hw(s, 10), 0x8004);		// Gy: 0x20004 - 0x28000 = -0x7FFC
	CHECK_EQ(FindSeg(&out, "Zx")->flags, 0x1084);
	CHECK_EQ(FindSeg(&out, "Gx")->flags, 0x1042);
	// 標準の gdseg があれば、その先頭が基準になる 
	HUFILE d;
	init(&d, HUKIND_OBJ);
	AddSeg(&d, "gdseg", 5, 0x42, 4);
	objs.push_back(Obj("d.o", d));
	cfg.places.clear();
	pg.segments.clear();
	pg.segments.push_back("Gx");
	pg.segments.push_back("Gy");
	pg.address = 0x20004;
	cfg.places.push_back(pz);
	cfg.places.push_back(pg);
	LKPLACE pd;
	pd.segments.push_back("gdseg");
	pd.address = 0x20000;
	pd.maxSize = 0;
	cfg.places.push_back(pd);
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	s = FindSeg(&out, "cseg");
	CHECK_EQ(Hw(s, 6), 0x8004);			// Gx: 0x20004 - 0x28000
	// zero クラスは、符号付き16ビットの範囲だけ: 0x7FFF まで、0xFFFF8000 から。Qa は Zx の +4 
	std::vector<LKOBJECT> zo;
	zo.push_back(Obj("a.o", a));
	struct ZCase { u32 zxBase; bool ok; u32 field; };
	const ZCase cases[] = {
		{ 0x7FFB, true, 0x7FFF },		// Qa = 0x7FFF
		{ 0x7FFC, false, 0 },			// Qa = 0x8000
		{ 0xFFFF8000u, true, 0x8004 },	// Qa = 0xFFFF8004
		{ 0xFFFF7FFCu, true, 0x8000 },	// Qa = 0xFFFF8000
		{ 0xFFFF7FFBu, false, 0 },		// Qa = 0xFFFF7FFF
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		LKCONFIG c2;
		initConfig(&c2);
		c2.noOverlapCheck = true;
		LKPLACE q1, q2;
		q1.segments.push_back("Zx");
		q1.address = cases[i].zxBase;
		q1.maxSize = 0;
		q2.segments.push_back("Gx");
		q2.segments.push_back("Gy");
		q2.address = 0x20000;
		q2.maxSize = 0;
		c2.places.push_back(q1);
		c2.places.push_back(q2);
		bool ok = link(&zo, &libs, &c2, &out, &err);
		CHECK(ok == cases[i].ok);
		if (ok && cases[i].ok) {
			CHECK_EQ(Hw(FindSeg(&out, "cseg"), 2), cases[i].field);
		}
		if (!ok && !cases[i].ok) {
			CHECK(err.find("16") != std::string::npos);
		}
	}
	// 普通のセグメント（text、data）への参照はエラー 
	HUFILE e;
	init(&e, HUKIND_OBJ);
	HUSEGMENT *es = AddSeg(&e, "cseg", 1, 1, 8);
	std::vector<HURELOC> er;
	er.push_back(Rel(2, HUREL_KIND_DISP16, 1, 0));
	SetRelocs(es, er);
	objs.clear();
	objs.push_back(Obj("e.o", e));
	cfg.places.clear();
	cfg.noOverlapCheck = false;
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
}

//--------------------------------------------------------------------------------------------------
// testOrder
// Desc		: セグメントの並び（実物の fxlk の 3DTEST.EX、STEST.EX の決まり）と、番号
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testOrder(void)
{
	HUFILE a, b;
	init(&a, HUKIND_OBJ);
	AddSeg(&a, "cseg", 1, 0x01, 4);
	AddSeg(&a, "gdseg", 5, 0x42, 4);
	AddSeg(&a, "stk", 7, 0x04, 0x20);
	AddSeg(&a, "dseg", 2, 0x02, 8);
	init(&b, HUKIND_OBJ);
	AddSeg(&b, "l_code", 7, 0x01, 0x0C);
	AddSeg(&b, "l_data", 8, 0x02, 0x10);
	AddSeg(&b, "l_zero", 9, 0x84, 0x10);
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	LKPLACE pl;
	pl.segments.push_back("zseg");			// 使われない名前も、番号には数える 
	pl.segments.push_back("l_zero");
	pl.address = 0x100;
	pl.maxSize = 0;
	cfg.places.push_back(pl);
	HUFILE out;
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	static const struct {
		const char	*name;
		u32			no;
		u32			address;
	} Want[] = {
		{ "l_zero", 2, 0x100 }, { "cseg", 3, 0x8000 }, { "gdseg", 4, 0x8028 }, { "stk", 5, 0x802C },
		{ "dseg", 6, 0x8010 }, { "l_code", 7, 0x8004 }, { "l_data", 8, 0x8018 },
	};
	CHECK_EQ(out.segments.size(), 7);
	for (size_t i = 0; (i < 7) && (i < out.segments.size()); i++) {
		CHECK(out.segments[i].name == Want[i].name);
		CHECK_EQ(HUSEG_KIND_NO(out.segments[i].kind), Want[i].no);
		CHECK_EQ(out.segments[i].address, Want[i].address);
	}
}
//--------------------------------------------------------------------------------------------------
// testPlaced
// Desc		: -p で置いたものがあるときの、残りの置き方（SDK の ADPPLAY.EX、BULLYOFF.EX の決まり）
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testPlaced(void)
{
	HUFILE a;
	init(&a, HUKIND_OBJ);
	AddSeg(&a, "cseg", 1, 0x01, 0x10);
	AddSeg(&a, "buf", 7, 0x04, 0x40);
	AddSeg(&a, "l_code", 8, 0x01, 0x20);
	AddSeg(&a, "pio", 9, 0x01, 8);
	AddSeg(&a, "dseg", 2, 0x02, 0x10);
	AddSeg(&a, "l_bss", 10, 0x04, 0x30);
	AddSeg(&a, "gdseg", 5, 0x42, 4);
	AddSeg(&a, "zseg", 6, 0x84, 0x50);
	AddSeg(&a, "l_zero", 11, 0x84, 0x10);
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	LKPLACE pt, pd, pb;
	pt.segments.push_back("cseg");
	pt.segments.push_back("l_code");
	pt.address = 0x8100;
	pt.maxSize = 0;
	pd.segments.push_back("dseg");
	pd.address = 0x12000;
	pd.maxSize = 0;
	pb.segments.push_back("l_bss");
	pb.address = 0x10000;
	pb.maxSize = 0;
	cfg.places.push_back(pt);
	cfg.places.push_back(pd);
	cfg.places.push_back(pb);
	HUFILE out;
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	static const struct {
		const char	*name;
		u32			address;
	} Want[] = {
		{ "cseg", 0x8100 }, { "l_code", 0x8110 }, { "pio", 0x8130 },		// text の後ろ
		{ "dseg", 0x12000 }, { "gdseg", 0x12010 },							// data の後ろ
		{ "l_bss", 0x10000 }, { "buf", 0x12014 },							// gdseg の後ろ。l_bss の後ろではない
		{ "zseg", 0 }, { "l_zero", 0x50 },									// zero クラスは 0 から
	};
	for (size_t i = 0; i < sizeof(Want) / sizeof(Want[0]); i++) {
		const HUSEGMENT *s = FindSeg(&out, Want[i].name);
		CHECK(s != nullptr);
		if (s != nullptr) {
			CHECK_EQ(s->address, Want[i].address);
		}
	}
	// bss を高いところに置けば、その後ろ 
	cfg.places[2].address = 0xD0000;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	CHECK_EQ(FindSeg(&out, "buf")->address, 0xD0030);
}
//--------------------------------------------------------------------------------------------------
// testLibraryOrder
// Desc		: .A を調べる順。前の .A には戻らない。部品は表の順で、取り込んだら先頭からもう一度
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testLibraryOrder(void)
{
	// main → p1、p3。p1 → p2。p3 → p0。表は p0〜p3 の順なので、1回目に p1、p2、p3、2回目に p0 
	HUFILE m;
	init(&m, HUKIND_OBJ);
	AddSeg(&m, "cseg", 1, 1, 4);
	m.externs.push_back("p3");
	m.externs.push_back("p1");
	static const char *Names[] = { "p0", "p1", "p2", "p3" };
	static const char *Refs[] = { nullptr, "p2", nullptr, "p0" };
	LKLIBRARY lib, low;
	initLib(&lib.lib);
	initLib(&low.lib);
	std::string err;
	for (int i = 0; i < 4; i++) {
		HUFILE f;
		init(&f, HUKIND_OBJ);
		AddSeg(&f, "cseg", 1, 1, 4);
		AddPub(&f, Names[i], 1, 0);
		if (Refs[i] != nullptr) {
			f.externs.push_back(Refs[i]);
		}
		HULIBMEMBER mem;
		memset(mem.info, 0, sizeof(mem.info));
		mem.name = Names[i];
		CHECK(save(&f, &mem.data, &err));
		lib.lib.members.push_back(mem);
	}
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("m.o", m));
	std::vector<LKLIBRARY> libs;
	libs.push_back(lib);
	LKCONFIG cfg;
	initConfig(&cfg);
	HUFILE out;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	CHECK_EQ(PubAddr(&out, "p1"), 0x8004);
	CHECK_EQ(PubAddr(&out, "p2"), 0x8008);
	CHECK_EQ(PubAddr(&out, "p3"), 0x800C);
	CHECK_EQ(PubAddr(&out, "p0"), 0x8010);

	// p0 だけを前の .A に置くと、見つからない。後ろに置けば、見つかる 
	low.lib.members.push_back(lib.lib.members[0]);
	lib.lib.members.erase(lib.lib.members.begin());
	libs.clear();
	libs.push_back(low);
	libs.push_back(lib);
	m.externs.pop_back();
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	CHECK(err.find("p0") != std::string::npos);
	libs.push_back(low);
	CHECK(link(&objs, &libs, &cfg, &out, &err));

	// .o の間に書いた .A は、その位置に入る。後ろの .o だけが使うものは、見つからない 
	HUFILE t;
	init(&t, HUKIND_OBJ);
	AddSeg(&t, "cseg", 1, 1, 4);
	AddPub(&t, "tail", 1, 0);
	objs.push_back(Obj("t.o", t));
	libs.clear();
	libs.push_back(lib);
	libs.push_back(low);
	libs[0].after = 1;
	libs[1].after = 1;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	CHECK_EQ(PubAddr(&out, "p0"), 0x8010);
	CHECK_EQ(PubAddr(&out, "tail"), 0x8014);
	objs[1].file.externs.push_back("p0");
	objs[0].file.externs.clear();
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	libs[1].after = 2;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
}

static void testErrors(void)
{
	HUFILE a, b, out;
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	std::string err;

	// 未定義 
	MakeA(&a);
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	CHECK(err.find("sym_b") != std::string::npos);
	CHECK(err.find("func") != std::string::npos);

	// 公開シンボルの重複 
	MakeB(&b);
	objs.clear();
	objs.push_back(Obj("b.o", b));
	objs.push_back(Obj("b2.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));

	// .ex は入力にできない 
	HUFILE e = b;
	e.kind = HUKIND_EXE;
	objs.clear();
	objs.push_back(Obj("e.ex", e));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));

	// フラグが違う 
	HUFILE c = b;
	c.publics.clear();
	c.segments[0].flags = 5;
	c.segments[0].data.clear();
	objs.clear();
	MakeA(&a);
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	objs.push_back(Obj("c.o", c));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));

	// 書き込み場所に値がある 
	MakeA(&a);
	MakeB(&b);
	a.segments[0].data[2] = 1;
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	MakeA(&a);
	a.segments[0].data[9] = 0x01;			// jal の変位の部分
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	MakeA(&a);
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	CHECK(link(&objs, &libs, &cfg, &out, &err));

	// 配置が重なる、大きさの指定を超える、同じセグメントを2回指定 
	LKPLACE pl;
	pl.segments.push_back("dseg");
	pl.address = 0x8004;
	pl.maxSize = 0;
	cfg.places.push_back(pl);
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	cfg.places[0].address = 0x20000;
	cfg.places[0].maxSize = 15;
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	cfg.places[0].maxSize = 16;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	cfg.places.push_back(cfg.places[0]);
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	cfg.places.clear();

	// 重なりの確認を止める（-I） 
	cfg.places.push_back(pl);
	cfg.places[0].address = 0x8004;
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	cfg.noOverlapCheck = true;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	cfg.noOverlapCheck = false;
	cfg.places.clear();

	// jal の範囲外（26ビット = ±32MB を超える） 
	HUFILE near, far;
	init(&near, HUKIND_OBJ);
	HUSEGMENT *ns = AddSeg(&near, "cseg", 1, 1, 8);
	SetHw(ns, 2, 0xAC00);
	std::vector<HURELOC> nr;
	nr.push_back(Rel(2, HUREL_KIND_JAL26, HUREL_SEG_EXTERN, 1));
	SetRelocs(ns, nr);
	near.externs.push_back("far_func");
	init(&far, HUKIND_OBJ);
	AddSeg(&far, "far", 7, 1, 4);
	AddPub(&far, "far_func", 7, 0);
	objs.clear();
	objs.push_back(Obj("near.o", near));
	objs.push_back(Obj("far.o", far));
	LKPLACE pf;
	pf.segments.push_back("far");
	pf.address = 0x4000000;
	pf.maxSize = 0;
	LKPLACE pn;
	pn.segments.push_back("cseg");		// far と同じクラスなので、指定しないと far の後ろに続く
	pn.address = 0x8000;
	pn.maxSize = 0;
	cfg.places.clear();
	cfg.places.push_back(pf);
	cfg.places.push_back(pn);
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	CHECK(err.find("26") != std::string::npos);
	cfg.places[0].address = 0x800000;		// 範囲内なら通る
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	if (!err.empty()) { printf("  %s\n", err.c_str()); }
	// 負の向きの境界: 変位 -0x2000000 は通り、-0x2000002 は通らない 
	LKPLACE pc;
	pc.segments.push_back("cseg");
	pc.address = 0x20000FE;
	pc.maxSize = 0;
	cfg.places.clear();
	cfg.places.push_back(pc);
	pf.address = 0x100;
	cfg.places.push_back(pf);
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	if (!err.empty()) { printf("  %s\n", err.c_str()); }
	cfg.places[1].address = 0xFE;
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	CHECK(err.find("26") != std::string::npos);
	cfg.places.clear();

	MakeA(&a);
	MakeB(&b);
	b.publics[0].value = HUSYM_OBJ_MAKE(1, 5);		// func = 奇数
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	cfg.places.clear();
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	CHECK(err.find("odd") != std::string::npos);

	// 未対応のリロケーション、bss のリロケーション、外部シンボルの番号が範囲外 
	MakeA(&a);
	MakeB(&b);
	a.segments[0].cmd = { 0x00, 0x02, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00 };
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	MakeA(&a);
	std::vector<HURELOC> r;
	r.push_back(Rel(2, HUREL_KIND_HI1, HUREL_SEG_EXTERN, 9));
	SetRelocs(&a.segments[0], r);
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
	MakeA(&a);
	HUSEGMENT *bs = AddSeg(&a, "bseg", 3, HUSEG_FLAG_BSS | 1, 8);
	r.clear();
	r.push_back(Rel(2, HUREL_KIND_HI1, HUREL_SEG_EXTERN, 1));
	SetRelocs(bs, r);
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));

	// 位置がセグメントの外 
	MakeA(&a);
	r.clear();
	r.push_back(Rel(15, HUREL_KIND_LO16, HUREL_SEG_EXTERN, 1));
	SetRelocs(&a.segments[0], r);
	objs.clear();
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	CHECK(!link(&objs, &libs, &cfg, &out, &err));
}

static void testBss(void)
{
	// bss は、生データを持たない。サイズだけ連なる 
	HUFILE a, b, out;
	init(&a, HUKIND_OBJ);
	AddSeg(&a, "cseg", 1, 1, 4);
	AddSeg(&a, "bseg", 3, HUSEG_FLAG_BSS | 1, 10);
	AddPub(&a, "main", 1, 0);
	AddPub(&a, "buf_a", 3, 2);
	init(&b, HUKIND_OBJ);
	AddSeg(&b, "bseg", 3, HUSEG_FLAG_BSS | 1, 6);
	AddPub(&b, "buf_b", 3, 0);
	std::vector<LKOBJECT> objs;
	objs.push_back(Obj("a.o", a));
	objs.push_back(Obj("b.o", b));
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	std::string err;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	const HUSEGMENT *bs = FindSeg(&out, "bseg");
	CHECK_EQ(bs->size, 16);
	CHECK(bs->data.empty());
	CHECK_EQ(bs->flags, 0x1005);
	CHECK_EQ(bs->address, 0x8004);
	CHECK_EQ(PubAddr(&out, "buf_a"), 0x8006);
	CHECK_EQ(PubAddr(&out, "buf_b"), 0x800E);
	std::vector<u8> bin;
	CHECK(save(&out, &bin, &err));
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
	std::vector<u8> o, ex, a;
	if (!ReadFile(std::string(dir) + "/LIST1.O", &o) || !ReadFile(std::string(dir) + "/LIST1.EX", &ex) ||
		!ReadFile(std::string(dir) + "/PIOLIB.A", &a)) {
		printf("  LIST1.O、LIST1.EX、PIOLIB.A がそろっていない: 飛ばす\n");
		return;
	}
	std::string err;
	LKOBJECT obj;
	obj.name = "LIST1.O";
	CHECK(load(o.data(), o.size(), &obj.file, &err));
	HUFILE want;
	CHECK(load(ex.data(), ex.size(), &want, &err));
	LKLIBRARY lib;
	lib.name = "PIOLIB.A";
	CHECK(loadLib(a.data(), a.size(), &lib.lib, &err));

	std::vector<LKOBJECT> objs;
	objs.push_back(obj);
	std::vector<LKLIBRARY> libs;
	libs.push_back(lib);
	LKCONFIG cfg;
	initConfig(&cfg);
	cfg.stamp = want.stamp;
	HUFILE got;
	bool ok = link(&objs, &libs, &cfg, &got, &err);
	if (!ok) { printf("  %s\n", err.c_str()); }
	CHECK(ok);
	if (!ok) {
		return;
	}
	CHECK_EQ(got.segments.size(), want.segments.size());
	for (size_t i = 0; i < want.segments.size() && i < got.segments.size(); i++) {
		const HUSEGMENT *x = &got.segments[i];
		const HUSEGMENT *y = &want.segments[i];
		CHECK(x->name == y->name);
		CHECK_EQ(x->flags, y->flags);
		CHECK_EQ(x->address, y->address);
		CHECK_EQ(x->kind, y->kind);
		CHECK_EQ(x->size, y->size);
		CHECK(x->data == y->data);
	}
	CHECK_EQ(got.publics.size(), want.publics.size());
	for (size_t i = 0; i < want.publics.size() && i < got.publics.size(); i++) {
		CHECK(got.publics[i].name == want.publics[i].name);
		CHECK_EQ(got.publics[i].value, want.publics[i].value);
	}
	printf("  LIST1.O + PIOLIB.A: LIST1.EX と一致（セグメントと公開シンボル。デバッグ情報は除く）\n");
}

// fxcc で作った .o（zero、near、#pragma defseg）を、リンクできるか
static void testFxccSamples(void)
{
	const char *dir = getenv("C62DEV_SAMPLES");
	if (dir == nullptr) {
		return;
	}
	std::vector<u8> bin;
	if (!ReadFile(std::string(dir) + "/TEST2A.O", &bin)) {
		printf("  TEST2A.O: なし\n");
		return;
	}
	LKOBJECT obj;
	obj.name = "TEST2A.O";
	std::string err;
	CHECK(load(bin.data(), bin.size(), &obj.file, &err));
	std::vector<LKOBJECT> objs;
	objs.push_back(obj);
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	LKPLACE pz, pg;
	pz.segments.push_back("Zx");
	pz.address = 0x7F00;
	pz.maxSize = 0;
	pg.segments.push_back("Gx");
	pg.segments.push_back("Gy");
	pg.address = 0x20000;
	pg.maxSize = 0;
	cfg.places.push_back(pz);
	cfg.places.push_back(pg);
	HUFILE out;
	bool ok = link(&objs, &libs, &cfg, &out, &err);
	if (!ok) { printf("  %s\n", err.c_str()); }
	CHECK(ok);
	if (!ok) {
		return;
	}
	const HUSEGMENT *s = FindSeg(&out, "cseg");
	CHECK_EQ(Hw(s, 2), 0x8000);			// Qb（Gx の先頭）: 0x20000 - (0x20000 + 0x8000)
	CHECK_EQ(Hw(s, 6), 0x8004);			// Qc（Gy の先頭）: 0x20004 - 0x28000
	CHECK_EQ(Hw(s, 22), 0x7F00);		// Qa（Zx の先頭、zero クラスの絶対アドレス）
	CHECK_EQ(Hw(s, 16), 0x801C);		// Qd（Dx。cseg の直後）の lo
	printf("  TEST2A.O: zero、offset クラスをリンクできた\n");
}

// ROM の形: 先頭（位置0）の jr、アドレス空間の最後で終わるセグメント、64KB を超えた先のシンボル
static void testRom(void)
{
	HUFILE o;
	init(&o, HUKIND_OBJ);
	HUSEGMENT *s = AddSeg(&o, "entry", 7, 1, 8);
	SetHw(s, 0, 0xA800);
	SetHw(s, 4, 0xA800);
	std::vector<HURELOC> r;
	r.push_back(Rel(0, HUREL_KIND_JAL26, 8, 0));
	r.push_back(Rel(4, HUREL_KIND_JAL26, 8, 6));
	SetRelocs(s, r);
	AddSeg(&o, "rtext", 8, 1, 0x20);
	s = AddSeg(&o, "font", 9, 2, 0x12348);
	s = AddSeg(&o, "ptr", 11, 2, 8);
	HURELOC far = { 0, HUREL_FLAG_ABS, HUREL_KIND_WORD32, 9, 0x12344, 0, {} };
	HURELOC abs = { 4, HUREL_FLAG_ABS, HUREL_KIND_WORD32, 0, 0x12344, 0, {} };
	r.clear();
	r.push_back(far);
	r.push_back(abs);
	SetRelocs(s, r);
	s = AddSeg(&o, "reset", 10, 1, 16);
	SetHw(s, 0, 0xA800);
	r.clear();
	r.push_back(Rel(0, HUREL_KIND_JAL26, 7, 0));
	SetRelocs(s, r);
	HUSYMBOL y = { "last", 0x12344 };
	y.attr = HUSYM_ATTR_WIDE;
	y.seg = 9;
	o.publics.push_back(y);

	// 保存して読み直しても同じ（.o の 0xA2 は、2バイト目がセグメント番号）
	std::vector<u8> bin;
	std::string err;
	HUFILE back;
	CHECK(save(&o, &bin, &err));
	CHECK(load(bin.data(), bin.size(), &back, &err));
	CHECK(back.publics[0].attr == HUSYM_ATTR_WIDE);
	CHECK_EQ(back.publics[0].seg, 9);
	CHECK_EQ(back.publics[0].value, 0x12344);

	LKOBJECT lo;
	lo.name = "rom.o";
	lo.file = back;
	std::vector<LKOBJECT> objs;
	objs.push_back(lo);
	std::vector<LKLIBRARY> libs;
	LKCONFIG cfg;
	initConfig(&cfg);
	const struct { const char *name; u32 address; } places[] = {
		{ "entry", 0xFFF00000u }, { "rtext", 0xFFF00100u }, { "font", 0xFFF10000u }, { "ptr", 0xFFF80000u }, { "reset", 0xFFFFFFF0u },
	};
	for (size_t i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
		LKPLACE p = LKPLACE();
		p.segments.push_back(places[i].name);
		p.address = places[i].address;
		cfg.places.push_back(p);
	}
	HUFILE out;
	CHECK(link(&objs, &libs, &cfg, &out, &err));
	const HUSEGMENT *e = FindSeg(&out, "entry");
	CHECK_EQ(Hw(e, 0), 0xA800);
	CHECK_EQ(Hw(e, 2), 0x0100);				// 0xFFF00000 → 0xFFF00100
	CHECK_EQ(Hw(e, 6), 0x0102);				// 0xFFF00004 → 0xFFF00106
	const HUSEGMENT *v = FindSeg(&out, "reset");
	CHECK_EQ(Hw(v, 0), 0xABF0);				// 0xFFFFFFF0 → 0xFFF00000（-0xFFFF0）
	CHECK_EQ(Hw(v, 2), 0x0010);
	const HUSEGMENT *p = FindSeg(&out, "ptr");
	CHECK_EQ(Hw(p, 0) | (Hw(p, 2) << 16), 0xFFF22344u);
	CHECK_EQ(Hw(p, 4) | (Hw(p, 6) << 16), 0x12344);
	CHECK_EQ(out.publics[0].value, 0xFFF22344u);
	CHECK_EQ(out.publics[0].seg, 0);

	// bin は、ちょうど 1MB。隙間は 0xFF
	std::vector<u8> rom;
	CHECK(makeOutput(&out, LKFORMAT_BIN, &rom, &err));
	CHECK_EQ(rom.size(), 0x100000);
	CHECK_EQ(rom[0x80], 0xFF);
	CHECK_EQ(rom[0xFFFF1], 0xAB);
}

int main(void)
{
	testBasic();
	testWide();
	testGpSymbols();
	testLibrary();
	testSpecial();
	testClasses();
	testOrder();
	testPlaced();
	testLibraryOrder();
	testErrors();
	testRom();
	testBss();
	testSamples();
	testFxccSamples();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
