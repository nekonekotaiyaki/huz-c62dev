//--------------------------------------------------------------------------------------------------
// File		: test_aslk.cpp
// Desc		: アセンブラとリンカーをつないだテスト
//
// 同じ1行を、2通りに作って比べる。
//   数の版: シンボルを equ で決めて、アセンブラだけで値まで決める（この計算は、実物の fxas で確かめてある）
//   外部の版: シンボルを別の .o に置いて、値はリンカーが決める
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include "as/assembler.h"
#include "lk/linker.h"

using namespace c62dev;
using namespace c62dev::hufile;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_STR(a, b)	do { gCount++; std::string _a = (a), _b = (b); if (_a != _b) { gFail++; printf("FAIL %s:%d: %s\n  %s\n  %s\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } } while (0)

//--------------------------------------------------------------------------------------------------
// Link
// Desc		: ソースを1つずつアセンブルして、リンクする
// Param	: ソース
//			: ソースの数
//			: 失敗したときの理由
//			: 出力先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Link(const std::string *src, size_t count, std::string *err, HUFILE *out)
{
	std::vector<lk::LKOBJECT> objs;
	for (size_t i = 0; i < count; i++) {
		as::Assembler a;
		as::ASCONFIG c = { false, false, false, 0 };
		lk::LKOBJECT o;
		o.name = "t" + std::to_string(i) + ".o";
		HUFILE f;
		if (!a.assemble(&src[i], &c, &f)) {
			*err = "as: " + a.errors()->at(0).message;
			return (false);
		}
		// ファイルの形を通す 
		std::vector<u8> bin;
		if (!save(&f, &bin, err) || !load(bin.data(), bin.size(), &o.file, err)) {
			return (false);
		}
		objs.push_back(o);
	}
	std::vector<lk::LKLIBRARY> libs;
	lk::LKCONFIG cfg;
	lk::initConfig(&cfg);
	return (lk::link(&objs, &libs, &cfg, out, err));
}
//--------------------------------------------------------------------------------------------------
// Code
// Desc		: リンクした結果の cseg の中身
// Param	: ソース
//			: ソースの数
// Return	: 16進数の並び。失敗なら、その理由
//--------------------------------------------------------------------------------------------------
static std::string Code(const std::string *src, size_t count)
{
	HUFILE out;
	std::string err;
	if (!Link(src, count, &err, &out)) {
		return (err);
	}
	std::string s;
	for (size_t i = 0; i < out.segments.size(); i++) {
		for (size_t k = 0; (out.segments[i].name == "cseg") && (k < out.segments[i].data.size()); k++) {
			char buf[4];
			snprintf(buf, sizeof(buf), "%02X", out.segments[i].data[k]);
			s += buf;
		}
	}
	return (s);
}
//--------------------------------------------------------------------------------------------------
// testTwin
// Desc		: 数の版と、外部の版が、同じになるか
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testTwin(void)
{
	static const char *Lines[] = {
		// 書き込み方 
		"db s", "db -s", "dh s", "dh h", "dh -s", "dw e", "dw e,f,s",
		"movea #lo(e),r0,rg0", "movhi #hi1(e),r0,rg0", "movhi #hi(e),r0,rg0", "movea #lo(e+4),r0,rg0", "movhi #hi1(e+$8000),r0,rg0",
		"shl #s,rg0", "mov.b #s,rg0", "mov.b #-s,rg0", "addi #h,rg0,rg1", "ori #h,rg0,rg1",
		"ld.w h[rg0],rg1", "st.b rg1,h[rg0]", "ld.h h+2[rg0],rg1", "st.w rg1,-h[rg0]",
		"jr n", "jal n", "jal n+4",
		// 式。左右の順、符号、シフトの数 
		"dw e+4", "dw e-4", "dw 4-e", "dw e+$12345", "dw e-f", "dw f-e", "dw e-f*2", "dw (e-f)*2", "dw e*3+f", "dw -e", "dw ~e",
		"dw (f-e)/3", "dw (e-f)/3", "dw (e-f)%7", "dw 100/s", "dw e>>4", "dw (e-f)>>4", "dw e<<4", "dw 1<<s", "dw e<<33",
		"dw e&$FF", "dw e|1", "dw e^f", "dw e&f|s", "dw e==f", "dw e!=f", "dw e<f", "dw e<=f", "dw e>f", "dw e>=f",
		"dw (e-f)<1", "dw e&&f", "dw !e", "dw !(e-e)", "dw hi(e)", "dw lo(f)", "dw hi1(f)", "dw high(e)", "dw low(e)",
		"dh hi(e),lo(e)", "db high(e)", "db (f-e)>>16", "db e-e+5",
	};
	static const char *Const = "e\tequ $1A864\nf\tequ $2C358\nh\tequ $1234\ns\tequ 5\nn\tequ $8040\n";
	static const char *Extern = "\textern e,f,h,s,n\n";
	static const char *Def = "\tglobl e,f,h,s,n\ne\tequ $1A864\nf\tequ $2C358\nh\tequ $1234\ns\tequ 5\nn\tequ $8040\n";
	for (size_t i = 0; i < sizeof(Lines) / sizeof(Lines[0]); i++) {
		std::string line = std::string("\tnop\n\t") + Lines[i] + "\n";
		std::string a = Const + line;
		std::string b[2] = { Extern + line, Def };
		std::string x = Code(&a, 1);
		std::string y = Code(b, 2);
		gCount++;
		if ((x != y) || (x.find_first_not_of("0123456789ABCDEF") != std::string::npos)) {
			gFail++;
			printf("FAIL %s\n  数  : %s\n  外部: %s\n", Lines[i], x.c_str(), y.c_str());
		}
	}
}
//--------------------------------------------------------------------------------------------------
// testRange
// Desc		: 範囲の境目
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testRange(void)
{
	static const struct {
		const char	*line;
		const char	*good[2];
		const char	*bad[2];
		const char	*error;
	} Table[] = {
		{ "db e",					{ "-128", "255" },		{ "-129", "256" },		"byte out of range" },
		{ "dh e",					{ "-32768", "65535" },	{ "-32769", "65536" },	"word out of range" },
		{ "ld.w e[rg0],rg1",		{ "-32768", "32767" },	{ "-32769", "32768" },	"16 bit offset" },
		{ "mov.b #e,rg0",			{ "-16", "15" },		{ "-17", "16" },		"immediate" },
		{ "shl #e,rg0",				{ "0", "31" },			{ "-1", "32" },			"immediate" },
		{ "br e",					{ "$7F00", "$80FE" },	{ "$7EFE", "$8100" },	"9 bit" },
		{ "br e",					{ "$8000", "$8002" },	{ "$8001", "$7F01" },	"odd" },
	};
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		for (int k = 0; k < 4; k++) {
			const char *v = (k < 2) ? Table[i].good[k] : Table[i].bad[k - 2];
			std::string s[2] = { std::string("\textern e\n\t") + Table[i].line + "\n", std::string("\tglobl e\ne\tequ ") + v + "\n" };
			HUFILE out;
			std::string err;
			bool ok = Link(s, 2, &err, &out);
			gCount++;
			if ((ok != (k < 2)) || (!ok && (err.find(Table[i].error) == std::string::npos))) {
				gFail++;
				printf("FAIL %s e=%s: %s\n", Table[i].line, v, err.c_str());
			}
		}
	}
	std::string z[2] = { "\textern e\n\tdw 1/e\n", "\tglobl e\ne\tequ 0\n" };
	CHECK(Code(z, 2).find("t0.o: ") == 0);
}
//--------------------------------------------------------------------------------------------------
// testClass
// Desc		: zero、offset クラスと、ほかのセグメントのラベル
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testClass(void)
{
	// gdseg は cseg（12バイト）の後ろの 0x800C。先頭の gp との差は -0x8000 
	std::string g[2] = {
		"\t.zextern[gp] a\n\tld.w a[gp],rg0\n\tld.w a+4[gp],rg0\n\tdw a\n",
		"\tglobl a\n\tseg gdseg\n\tds 4\na:\tds 8\n"
	};
	std::string s = Code(g, 2);
	CHECK_STR(s.substr(4, 4), "0480");
	CHECK_STR(s.substr(12, 4), "0880");
	CHECK_STR(s.substr(16, 8), "10800000");				// 32ビットには、アドレスが入る 
	// 別の .o の dseg のラベル同士の差は、つないだ後の位置で決まる 
	std::string d[2] = {
		"\textern a,b\n\tdw b-a\n\tseg dseg\n\tds 12\n",
		"\tglobl a,b\n\tseg dseg\na:\tds 4\nb:\tds 4\n"
	};
	CHECK_STR(Code(d, 2), "04000000");
	std::string l[2] = { "\tnop\n", "\tseg dseg\n\tds 4\nx:\tds 4\n\tseg cseg\ny:\tdw x-y,x+1\n" };
	CHECK_STR(Code(l, 2), "009A0000" "0C000000" "11800000");
}
//--------------------------------------------------------------------------------------------------
// testOrigin
// Desc		: アドレスを決めたセグメント
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testOrigin(void)
{
	std::string s[2] = { "\t.text \"t\",$100\na::\tnop\n\tseg cseg\n\tdw a\n", "\tnop\n" };
	HUFILE out;
	std::string err;
	CHECK(Link(s, 2, &err, &out));
	CHECK_STR(Code(s, 2).substr(0, 8), "00010000");
	for (size_t i = 0; i < out.segments.size(); i++) {
		if (out.segments[i].name == "t") {
			CHECK(out.segments[i].address == 0x100);
			CHECK(out.segments[i].flags == (HUSEG_FLAG_TEXT | HUSEG_FLAG_EXE));
		}
	}
	s[1] = "\t.text \"t\",$200\n\tnop\n";
	CHECK(!Link(s, 2, &err, &out));
	CHECK(err.find("origin") != std::string::npos);
}

int main(void)
{
	testTwin();
	testRange();
	testClass();
	testOrigin();
	printf("%d checks, %d failed\n", gCount, gFail);
	return ((gFail != 0) ? 1 : 0);
}
