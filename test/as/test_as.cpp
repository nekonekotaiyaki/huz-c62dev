//--------------------------------------------------------------------------------------------------
// File		: test_as.cpp
// Desc		: アセンブラのテスト（式、命令、疑似命令、リロケーション、エラー）
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string.h>
#include "as/assembler.h"
#include "as/asrun.h"
#include "lib/sjis/sjisenc.h"

using namespace c62dev;
using namespace c62dev::as;
using namespace c62dev::hufile;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_STR(a, b)	do { gCount++; std::string _a = (a), _b = (b); if (_a != _b) { gFail++; printf("FAIL %s:%d: %s\n  %s\n  %s\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } } while (0)

static std::string Hex(const std::vector<u8> *v)
{
	std::string s;
	char buf[4];
	for (size_t i = 0; i < v->size(); i++) {
		snprintf(buf, sizeof(buf), "%02X", (*v)[i]);
		s += buf;
	}
	return (s);
}

// .include などのファイル。chain1〜chain17 は、次の番号をインクルードする
static bool ReadTestFile(const std::string *name, std::string *data, void *user)
{
	static const struct {
		const char	*name;
		std::string	data;
	} Files[] = {
		{ "one.inc",	"\tdb 1\n" },
		{ "sub/two.inc", "\xEF\xBB\xBF\tdb 2\r\n\x1A\tdb 3\n" },
		{ "err.inc",	"\tnop\n\tfoo\n" },
		{ "mac.inc",	"im\tmacro x\n\tdb x\n\tendm\n" },
		{ "endif.inc",	"\tdb 7\n\tendif\n" },
		{ "exitm.inc",	"\tdb 1\n\texitm\n\tdb 2\n" },
		{ "a.bin",		std::string("\x01\x00\x1A\x04\x05", 5) },
	};
	(void)user;
	for (size_t i = 0; i < sizeof(Files) / sizeof(Files[0]); i++) {
		if (*name == Files[i].name) {
			*data = Files[i].data;
			return (true);
		}
	}
	int no;
	if (sscanf(name->c_str(), "chain%d", &no) == 1) {
		*data = (no < 17) ? ("\tinclude chain" + std::to_string(no + 1) + "\n\tdb 1\n") : std::string("\tdb 9\n");
		return (true);
	}
	return (false);
}

static bool Assemble(const std::string &src, HUFILE *out, std::string *err)
{
	Assembler a;
	ASCONFIG c;
	initConfig(&c);
	c.readFile = ReadTestFile;
	c.defines.push_back("OPTION");
	bool ok = a.assemble(&src, &c, out);
	err->clear();
	if (!ok) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%u:", a.errors()->at(0).line);
		*err = buf + a.errors()->at(0).message;
	}
	return (ok);
}

// 1つ目のセグメントの中身。失敗なら、エラーの行と理由
static std::string Bytes(const std::string &src)
{
	HUFILE f;
	std::string err;
	if (!Assemble(src, &f, &err)) {
		return (err);
	}
	return (f.segments.empty() ? std::string("(empty)") : Hex(&f.segments[0].data));
}

// 1つ目のセグメントのコマンドデータ
static std::string Relocs(const std::string &src)
{
	HUFILE f;
	std::string err;
	return (Assemble(src, &f, &err) ? Hex(&f.segments[0].cmd) : err);
}

// 式を1つ計算する
static std::string Word(const char *expr)
{
	return (Bytes(std::string("\tdw\t") + expr + "\n"));
}

static void testNumber(void)
{
	CHECK_STR(Word("$1234_5678"), "78563412");
	CHECK_STR(Word("0x1F"), "1F000000");
	CHECK_STR(Word("0C9h"), "C9000000");
	CHECK_STR(Word("\\17"), "0F000000");
	CHECK_STR(Word("0o17"), "0F000000");
	CHECK_STR(Word("177Q"), "7F000000");
	CHECK_STR(Word("%110"), "06000000");
	CHECK_STR(Word("111b"), "07000000");
	CHECK_STR(Word("0177"), "B1000000");			// 先頭の 0 だけでは、8進にならない
	CHECK_STR(Word("$123456789"), "89674523");		// 下の32ビット
	CHECK_STR(Word("1.5"), "0000C03F");
	CHECK_STR(Word("-1.1E+1"), "000030C1");
	CHECK_STR(Word("'ab'"), "62610000");
	CHECK_STR(Word("'\\x41'"), "41000000");
	CHECK_STR(Word("''"), "00000000");
	CHECK_STR(Word("'abcde'"), "1:string constant too long");
	CHECK_STR(Word("$"), "1:illegal number character");
	CHECK_STR(Word("%2"), "1:illegal number character");
	CHECK_STR(Word("0b101"), "1:illegal number character");
	CHECK_STR(Word("'a"), "1:string unterminated");
	CHECK_STR(Word("'\\"), "1:string unterminated");
}

static void testExpr(void)
{
	CHECK_STR(Word("1+2*3"), "07000000");
	CHECK_STR(Word("(1+2)*3"), "09000000");
	CHECK_STR(Word("10-3-2"), "05000000");
	CHECK_STR(Word("2+3<<1"), "08000000");			// シフトは * と同じ段
	CHECK_STR(Word("6&2==2"), "01000000");			// 比較は、& | ^ より後
	CHECK_STR(Word("1|2&4"), "01000000");
	CHECK_STR(Word("-7/2"), "FDFFFFFF");
	CHECK_STR(Word("-7 % 3"), "FFFFFFFF");
	CHECK_STR(Word("7 MOD 4"), "03000000");
	CHECK_STR(Word("-$80000000/-1"), "00000080");
	CHECK_STR(Word("1<<32"), "01000000");
	CHECK_STR(Word("-16 asr 2"), "FCFFFFFF");
	CHECK_STR(Word("-16 lsr 28"), "0F000000");
	CHECK_STR(Word("-1<3"), "00000000");			// 符号なし
	CHECK_STR(Word("-1 slt 3"), "01000000");
	CHECK_STR(Word("0||2"), "01000000");
	CHECK_STR(Word("!0"), "01000000");
	CHECK_STR(Word("~0"), "FFFFFFFF");
	CHECK_STR(Word("hi1($12348000)"), "35120000");
	CHECK_STR(Word("hi $12348000"), "34120000");
	CHECK_STR(Word("lo($12348000)"), "00800000");
	CHECK_STR(Word("high($1234)"), "12000000");
	CHECK_STR(Word("low($1234)"), "34000000");
	CHECK_STR(Word("rev($1234)"), "12340000");
	CHECK_STR(Word("sbyte(-128)"), "80FFFFFF");
	CHECK_STR(Word("sbyte(200)"), "1:relative byte out of range");
	CHECK_STR(Word("1/0"), "1:division by zero");
	CHECK_STR(Word("1 2"), "1:illegal operand");
	CHECK_STR(Word("1+"), "1:illegal operand");
	CHECK_STR(Word("(1"), "1:illegal operand");
	CHECK_STR(Word("r1"), "1:illegal operand");
	CHECK_STR(Word("1.5+1"), "1:illegal operand");
	CHECK_STR(Word((std::string(1000, '(') + "1").c_str()), "1:expression too long");
	CHECK_STR(Word((std::string(1000, '-') + "1").c_str()), "1:expression too long");
}

// 命令を1つ。期待する値は、V810 のマニュアルの形式から
static void testInstruction(void)
{
	static const struct {
		const char	*src;
		const char	*bytes;		// 4の倍数までの 0 も含む
	} Table[] = {
		{ "mov r3,r29",				"A3030000" },
		{ "add rg0,rs9",			"AA070000" },		// r10,r29
		{ "sub zero,sp",			"60080000" },
		{ "cmp #-1,r1",				"3F4C0000" },
		{ "mov #15,r1",				"2F400000" },
		{ "shl #31,r1",				"3F500000" },
		{ "sar r1,r2",				"411C0000" },
		{ "setf #15,r5",			"AF480000" },
		{ "not at,hsp",				"413C0000" },
		{ "addi #-5,r1,r2",			"41A4FBFF" },
		{ "movea #65535,r1,r2",		"41A0FFFF" },
		{ "movhi #-1,r1,r2",		"41BCFFFF" },
		{ "ld.b $10(r3),r29",		"A3C31000" },
		{ "ld.w -4[r3],r29",		"A3CFFCFF" },
		{ "LD.H (R3) , R29",		"A3C70000" },
		{ "ld.w [r3],r29",			"A3CF0000" },
		{ "ld.w (4+4)(r1),r2",		"41CC0800" },
		{ "ld.w lo($1FFFF)(r1),r2",	"41CCFFFF" },
		{ "ld.w -4,r2",				"40CCFCFF" },		// ゼロページ
		{ "st.h r29,$10(r3)",		"A3D71000" },
		{ "in.b $10(r3),r29",		"A3E31000" },
		{ "out.w r29,$10(r3)",		"A3FF1000" },
		{ "caxi $10(r3),r29",		"A3EB1000" },
		{ "jmp link",				"1F180000" },
		{ "rts",					"1F180000" },
		{ "nop",					"009A0000" },
		{ "halt",					"00680000" },
		{ "reti",					"00640000" },
		{ "trap $1F",				"1F600000" },
		{ "ldsr r1,psw",			"25700000" },
		{ "stsr adtre,r2",			"59740000" },
		{ "br .+254",				"FE8A0000" },
		{ "bne .-256",				"00950000" },
		{ "bhs .+2",				"02920000" },
		{ "jr .-2",					"FFABFEFF" },
		{ "jal .+$12346",			"01AC4623" },
		{ "cmpf.s r3,r29",			"A3FB0000" },
		{ "trnc.sw r3,r29",			"A3FB002C" },
		{ "movbsu",					"0B7C0000" },
		{ "sch1bsd",				"037C0000" },
		// 範囲と形のエラー
		{ "shl #32,r1",				"1:immediate bit field over" },
		{ "addi #32768,r1,r2",		"1:relative word out of range" },
		{ "movea #65536,r1,r2",		"1:word out of range" },
		{ "ld.w 32768(r1),r2",		"1:relative word out of range" },
		{ "ld.w 32768,r2",			"1:illegal addressing mode" },
		{ "br .+256",				"1:immediate bit field over" },
		{ "br .+3",					"1:illegal range value" },
		{ "jr .+$2000000",			"1:immediate bit field over" },
		{ "trap #3",				"1:illegal operand" },
		{ "jmp [r5]",				"1:illegal addressing mode" },
		{ "add r1,r2,r3",			"1:illegal operand" },
		{ "movhi $12,r1,r2",		"1:illegal addressing mode" },
		{ "bogus r1",				"1:bad opecode" },
	};
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		std::string src = std::string("\t") + Table[i].src + "\n\textern e\n";
		CHECK_STR(Bytes(src), Table[i].bytes);
	}
}

// 命令の展開（FXAS.TXT の第6章）。期待する値は、展開した後の命令を書いて、アセンブルしたもの
static void testMacro(void)
{
	static const struct {
		const char	*src;
		const char	*expand;	// | は行の区切り。! で始まるものは、エラー
	} Table[] = {
		// 6.1 と 6.3 の mov
		{ "mov #$7fff,rg0",			"movea #$7fff,zero,rg0" },
		{ "mov #$1fff0000,rg0",		"movhi #$1fff,zero,rg0" },
		{ "mov #$7fffffff,rg0",		"movhi #$8000,zero,rg0|movea #$ffff,rg0,rg0" },
		{ "mov #e,rg0",				"movhi #hi1(e),zero,rg0|movea #lo(e),rg0,rg0" },
		{ "mov #late,rg0",			"movhi #0,zero,rg0|movea #7,rg0,rg0" },		// 後ろで決まる数は、32ビットの形
		{ "mov #1.5,rg0",			"movhi #$3fc0,zero,rg0" },
		{ "mov e,rg0",				"movhi #hi1(e),zero,at|ld.w lo(e)(at),rg0" },
		{ "mov.uh e,rg0",			"movhi #hi1(e),zero,at|ld.h lo(e)(at),rg0|andi #$ffff,rg0,rg0" },
		{ "mov z,rg0",				"ld.w z(zero),rg0" },
		{ "mov.b rg0,g",			"st.b rg0,g(gp)" },
		{ "mov $8000,rg0",			"movhi #1,zero,at|ld.w -$8000(at),rg0" },
		{ "mov.h rg1,2(rg0-)",		"st.h rg1,2(rg0)|add #-2,rg0" },
		{ "mov.ub 1[+rg0],rg1",		"add #1,rg0|ld.b 1(rg0),rg1|andi #$ff,rg1,rg1" },
		{ "mov.w 4[e],rg0",			"movhi #hi1(e),zero,at|ld.w lo(e)(at),at|ld.w 4(at),rg0" },
		{ "mov.w rg0,[e]",			"movhi #hi1(e),zero,at|ld.w lo(e)(at),at|st.w rg0,0(at)" },
		{ "mov.h #e,2(rg0)",		"movea #e,zero,at|st.h at,2(rg0)" },
		{ "mov.w #40000,z",			"movhi #1,zero,at|movea #40000,at,at|st.w at,z(zero)" },
		{ "mov.b rg0,rg1",			"mov rg0,rg1|shl #24,rg1|sar #24,rg1" },
		{ "mov.uh rg0,rg1",			"andi #$ffff,rg0,rg1" },
		{ "mov eipc,rg0",			"stsr eipc,rg0" },
		{ "mov rg0,eipc",			"ldsr rg0,eipc" },
		{ "lea e,rg0",				"movhi #hi1(e),zero,rg0|movea #lo(e),rg0,rg0" },
		{ "lea z,rg0",				"movea #z,zero,rg0" },
		{ "lea 4(sp),rg0",			"movea #4,sp,rg0" },
		{ "lea #32768,rg0",			"movhi #1,zero,rg0|movea #32768,rg0,rg0" },
		// 6.1 と 6.4 の計算
		{ "add #$7fff,rg0",			"addi #$7fff,rg0,rg0" },
		{ "add #$12345,rg0",		"movhi #1,zero,at|movea #$2345,at,at|add at,rg0" },
		{ "add rg0",				"add #1,rg0" },
		{ "add.ub rg0,4(rg1)",		"ld.b 4(rg1),at|andi #$ff,at,at|add rg0,at|st.b at,4(rg1)" },
		{ "add.s 0(rg0),rg1",		"ld.w 0(rg0),at|addf.s at,rg1" },
		{ "add.w #e,z",				"ld.w z(zero),at|addi #e,at,at|st.w at,z(zero)" },
		{ "add.b #e,(rg0+)",		"ld.b (rg0),at|add #0,at|st.b at,(rg0)|add #1,rg0" },
		{ "sub #15,rg0",			"add #-15,rg0" },
		{ "sub #32768,rg0",			"addi #-32768,rg0,rg0" },
		{ "sub #-32768,rg0",		"movea #-32768,zero,at|sub at,rg0" },
		{ "cmp #$7fff,rg0",			"movea #$7fff,zero,at|cmp at,rg0" },
		{ "cmp rg0,(rg1+)",			"ld.w (rg1),at|add #4,rg1|cmp rg0,at" },		// 比べた後に、フラグを変えない
		{ "and #65535,rg0",			"andi #65535,rg0,rg0" },
		{ "or #-1,rg0",				"mov #-1,at|or at,rg0" },
		{ "xor.h #3,2(rg0)",		"ld.h 2(rg0),at|xori #3,at,at|st.h at,2(rg0)" },
		{ "mul #3,rg0",				"mov #3,at|mul at,rg0" },
		{ "shr rg0",				"shr #1,rg0" },
		{ "inc rg0",				"add #1,rg0" },
		{ "dec rg0",				"add #-1,rg0" },
		{ "neg rg0,rg1",			"not rg0,rg1|add #1,rg1" },
		{ "ld.ub 1(rg0),rg1",		"ld.b 1(rg0),rg1|andi #$ff,rg1,rg1" },
		{ "in.uh 2(rg0),rg1",		"in.h 2(rg0),rg1" },
		{ "setfge rg0",				"setf #14,rg0" },
		{ "call e",					"jal e" },
		{ "jeq e",					"bne .+6|jr e" },
		{ "jvc e",					"bvs .+6|jr e" },
		{ "jlt .",					"bge .+6|jr .-2" },
		// 使えない形
		{ "add.b rg0,rg1",			"!register operation is not word size" },
		{ "mov 4(rg0),4(rg1)",		"!illegal addressing mode" },
		{ "mov #5,e",				"!illegal addressing mode" },
		{ "add rg0,e",				"!illegal addressing mode" },
		{ "ld.w e,rg0",				"!illegal addressing mode" },
		{ "mul #3,4(rg0)",			"!illegal addressing mode" },
		{ "add.b #16,4(rg0)",		"!immediate bit field over" },
		{ "mov 40000(rg0),rg1",		"!relative word out of range" },
		{ "mov at,e",				"!register at is used by macro expansion" },
		{ "add 4(rg0),at",			"!register at is used by macro expansion" },
		{ "ld (rg0),rg1",			"!bad opecode" },
		{ "add.x rg0,rg1",			"!bad opecode" },
	};
	static const char *Pre = "\textern e\n\t.zextern z\n\t.zextern[gp] g\n";
	static const char *Post = "late equ 7\n";
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		std::string want = Table[i].expand;
		std::string src = std::string(Pre) + "\t" + Table[i].src + "\n" + Post;
		if (want[0] == '!') {
			CHECK_STR(Bytes(src), "4:" + want.substr(1));
			continue;
		}
		// add.b #外部シンボル は、展開後の命令としては書けない。リロケーションは、下で調べる 
		std::string expand = std::string(Pre) + "\t";
		for (size_t k = 0; k < want.size(); k++) {
			expand += (want[k] == '|') ? std::string("\n\t") : std::string(1, want[k]);
		}
		expand += std::string("\n") + Post;
		CHECK_STR(Bytes(src), Bytes(expand));
		if (std::string(Table[i].src).find("add.b #e") != 0) {
			CHECK_STR(Relocs(src), Relocs(expand));
		}
	}
	CHECK_STR(Relocs(std::string(Pre) + "\tadd.b #e,(rg0+)\n"), "0004" "800019FF0001" "0000");
	CHECK_STR(Relocs(std::string(Pre) + "\tmov #z,rg0\n"), "0002" "800010FF0001" "0000");		// ゼロページは lo
	CHECK_STR(Relocs(std::string(Pre) + "\tmov #g,rg0\n"), "0002" "800001FF0001" "0000");

	// 自分で定義した、zero と offset クラスのセグメントのラベル 
	CHECK_STR(Bytes("\tnop\n\tmov z,rg0\n\tmov g,rg0\n\tseg zseg\nz:\tds 4\n\tseg gbseg\ng:\tds 4\n").substr(0, 4), "009A");
	CHECK_STR(Relocs("\tseg zseg\nz:\tds 4\n\tseg gbseg\ng:\tds 4\n\tseg cseg\n\tmov z,rg0\n\tmov g,rg0\n"),
		"0002" "800005040000" "0004" "800005060000" "0000");
	CHECK_STR(Bytes("\t.zextern[gp z\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tzglobl a\n\tzglobl[gp] b\n\tmov.w #a,r10\n\tmov.w #b,r10\n"), Bytes("\t.zextern a\n\t.zextern[gp] b\n\tmov.w #a,r10\n\tmov.w #b,r10\n"));
}

// -z。届かない条件分岐を広げる
static void testLongBranch(void)
{
	Assembler a;
	HUFILE f;
	ASCONFIG c;
	initConfig(&c);
	c.longBranch = true;
	std::string src = "\tbz x\n\tbz x\n\tds 252\nx:\n\tds 256\n\tbr x\n\tbr x\n";
	CHECK(a.assemble(&src, &c, &f));
	// 1つ目は 6 バイトに広がる。2つ目は、届くので 2 バイトのまま 
	std::string hex = Hex(&f.segments[0].data);
	CHECK_STR(hex.substr(0, 16), "069400A80201" "FE84");
	CHECK_STR(hex.substr((8 + 252 + 256) * 2, 12), "008B" "FFABFEFE");

	c.longBranch = false;
	CHECK(!a.assemble(&src, &c, &f));
}

static void testLabel(void)
{
	CHECK_STR(Bytes("a\tnop\n  b: br a\nc:br b\n"), "009AFE8BFE8B0000");
	CHECK_STR(Bytes("\tbr x\n\tnop\nx:\n"), "048A009A");		// 後ろのラベル
	CHECK_STR(Bytes("a: equ 5\nB = 1\nB = B+1\n\tdb a,B,C\nC .equ 3\n"), "05020300");
	CHECK_STR(Bytes("a:\tnop\nb:\tdh b-a\n"), "009A0200");
	CHECK_STR(Bytes("a:\na:\n"), "2:multi definition");
	CHECK_STR(Bytes("a equ 5\na equ 5\n"), "2:multi definition");
	CHECK_STR(Bytes("a equ 5\na = 6\n"), "2:symbol type not match");
	CHECK_STR(Bytes("r1:\tnop\n"), "1:multi definition");
	CHECK_STR(Bytes("lo:\tnop\n"), "1:multi definition");
	CHECK_STR(Bytes("a equ b\nb equ 1\n"), "1:expression not decide");
	CHECK_STR(Bytes("\tdb b\nb = 1\n"), "1:expression not decide");
	CHECK_STR(Bytes("\tdw zz\n"), "1:undefined symbol (zz)");
	CHECK_STR(Bytes("Abc:\n\tdw abc\n"), "2:undefined symbol (abc)");
	CHECK_STR(Bytes("  abc nop\n"), "1:bad opecode");
	CHECK_STR(Bytes("\tnop 1\n"), "1:illegal operand");
	CHECK_STR(Bytes("# x\n; y\n\n   ; z\n\tnop ; w\n\tend\n\tzzz\n"), "009A0000");
	CHECK_STR(Bytes("\xEF\xBB\xBF\tnop\r\n\x1A\tzzz\n"), "009A0000");
	CHECK_STR(Bytes("\tnop"), "009A0000");
	CHECK_STR(Bytes(""), "(empty)");
	CHECK_STR(Bytes("; \x82\xA0\n"), "1:source is not UTF-8");
}

// . で始まる名前は、直前のラベルの中だけの名前
static void testScope(void)
{
	HUFILE f;
	std::string err;
	CHECK_STR(Bytes("x:\tdb 1\n.l:\tdb .l-x\ny\tdb 3\n.l\tdb .l-x\n"), "01010303");
	CHECK_STR(Bytes("x:\tdb .l-.-1\n\tdb 0\n.l:\n"), "01000000");
	CHECK_STR(Bytes("x:\n.k equ 2\n@a:\nz equ 9\n\tdb .k\ny:\n.k = 4\n\tdb .k\n"), "02040000");
	CHECK_STR(Bytes("a:\n.a:\n.a:\n"), "3:multi definition");
	CHECK_STR(Bytes("x:\n.l:\ny:\n\tdw .l\n"), "4:undefined symbol (y.l)");
	CHECK_STR(Bytes("x:\n.l:\tifdef .l\n\tdb 1\n\tendif\ny:\tifdef .l\n\tdb 2\n\tendif\n"), "01000000");
	CHECK_STR(Bytes(".db 5\n"), "05000000");
	CHECK_STR(Bytes("\tdb .+4-.\n"), "04000000");
	CHECK(Assemble("x:\n.a::\tdb 1\n\tglobl .b\n.b:\tdb 2\n", &f, &err));
	CHECK((f.publics.size() == 2) && (f.publics[0].name == "x.a") && (f.publics[1].name == "x.b"));
}

static void testData(void)
{
	CHECK_STR(Bytes("\tdb 1,-1,\"a;\\n\",'b'\n"), "01FF613B0A620000");
	CHECK_STR(Bytes("\tdh -2,'ab'\n\tdw $12345678\n"), "FEFF626178563412");
	CHECK_STR(Bytes("\tds 2,$FF\n\talign 4\n\t.strz \"a\"\n\tstr \"b\"\n"), "FFFF000061006200");
	CHECK_STR(Bytes("\tdb 256\n"), "1:byte out of range");
	CHECK_STR(Bytes("\tdh 65536\n"), "1:word out of range");
	CHECK_STR(Bytes("\tdb \"ab\"+1\n"), "1:byte out of range");
	CHECK_STR(Bytes("\tds 0\n"), "1:illegal range value");
	CHECK_STR(Bytes("\talign 4097\n"), "1:illegal range value");
	CHECK(Bytes("\tdb 1\n\talign 4096\n").size() == 4096 * 2);
	CHECK_STR(Bytes("\tds x\nx equ 1\n"), "1:expression not decide");
	CHECK_STR(Bytes("\tdb 1,\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tfail \"stop\"\n"), "1:stop");
	CHECK_STR(Bytes("\tcomm a,4\n"), "1:not supported yet");

	// 日本語は Shift-JIS になる。「表」の2バイト目は \ と同じ 5C 
	CHECK_STR(Bytes("\tdb \"\xE8\xA1\xA8\\n\"\n"), "955C0A00");
	CHECK_STR(Bytes("\tdb \"\xE3\x80\x9C\xEF\xBD\x9E\"\n"), "81608160");		// 2種類の「〜」
	CHECK_STR(Bytes("\tdb \"\\x81\\x40\"\n"), "81400000");
	CHECK_STR(Bytes("\tdb \"\xF0\x9F\x98\x80\"\n"), "1:character not in Shift-JIS");
}

static void testSegment(void)
{
	HUFILE f;
	std::string err;
	CHECK(Assemble("\tdefseg z,\"data,zero\"\n\tseg z\n\tdb 1\n\tseg bseg\nb:\tds 5\n\tseg dseg\n\tseg cseg\n\tnop\n", &f, &err));
	CHECK(f.segments.size() == 3);				// 何も置いていない dseg は、書かない
	if (f.segments.size() == 3) {
		CHECK(f.segments[0].name == "cseg");
		CHECK(HUSEG_KIND_NO(f.segments[0].kind) == 1);
		CHECK(f.segments[1].name == "bseg");
		CHECK(f.segments[1].size == 8);
		CHECK(f.segments[1].data.empty() && f.segments[1].cmd.empty());
		CHECK(f.segments[2].name == "z");
		CHECK(HUSEG_KIND_NO(f.segments[2].kind) == 7);
		CHECK(f.segments[2].flags == (HUSEG_FLAG_DATA | HUSEG_FLAG_ZERO));
	}
	CHECK(Assemble("\t.text \"t\",$100\n\tnop\n\t.data\n\tdb 1\n\t.bss\n\tlcomm a,3\n\tlcomm b,4,4\n\tglobl a,b\n", &f, &err));
	CHECK(f.segments.size() == 3);
	if (f.segments.size() == 3) {
		CHECK(f.segments[2].name == "t");
		CHECK(f.segments[2].flags == (HUSEG_FLAG_TEXT | HUSEG_FLAG_EXE));
		CHECK(f.segments[2].address == 0x100);
		CHECK(f.segments[1].size == 8);
	}
	CHECK_STR(Bytes("\tseg foo\n"), "1:illegal segment name");
	CHECK_STR(Bytes("\tdefseg cseg\n"), "1:illegal segment name");
	CHECK_STR(Bytes("\tdefseg s,\"text,data\"\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tdefseg s,\"zero\"\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tseg bseg\n\tdb 1\n"), "2:data in bss segment");
	CHECK_STR(Bytes("\tlcomm a,3\n"), "1:not in bss segment");
	CHECK(!Assemble("\t.text \"a\",0\n\tnop\n\t.text \"b\",2\n\tnop\n", &f, &err));		// 重なり

	std::string many;
	for (int i = 0; i < 70; i++) {
		many += "\tdefseg s" + std::to_string(i) + "\n";
	}
	CHECK_STR(Bytes(many), "59:too many segments");		// 標準の6つと合わせて64まで
}

static void testReloc(void)
{
	static const char *Pre = "\textern e,f\n\tseg dseg\n\tds 4\nd:\tds 4\n\tseg cseg\nc:\n";
	static const struct {
		const char	*src;
		const char	*cmd;
	} Table[] = {
		{ "dw d",						"800003020004" },
		{ "dw d+$12345",				"81000302" "00012349" },
		{ "dw e",						"800003FF0001" },
		{ "dw e+4",						"820300010004" },
		{ "dw e-(2*3)",					"82030001FFFA" },
		{ "dw e+$8000",					"8303000100008000" },
		{ "dw e*2",						"84FF000184000002" "8908" "8803" },
		{ "dw e&$10000",				"84FF0001850000010000" "891A" "8803" },
		{ "dw e-f",						"84FF000184FF0002" "890F" "8803" },
		{ "dw lo(e)",					"84FF00018921" "8803" },
		{ "dh lo(e)",					"800010FF0001" },
		{ "dh d>>16",					"800011020004" },
		{ "dh e&$FFFF",					"800010FF0001" },
		{ "db d",						"800000020004" },
		{ "movhi #hi1(d+2),r0,r1",		"0002" "800017020006" },
		{ "ld.w e(r1),r2",				"0002" "800005FF0001" },
		{ "st.w r2,lo(e+4)(r1)",		"0002" "821000010004" },
		{ "jal e",						"80001BFF0001" },
		{ "jr d",						"80001B020004" },
		{ "jr $fffffffe",				"81001B00FFFFFFFE" },
		{ "bz e",						"80001AFF0001" },
		{ "shl #e,r1",					"800018FF0001" },
		{ "jr c",						"" },
	};
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		CHECK_STR(Relocs(std::string(Pre) + "\t" + Table[i].src + "\n"), std::string(Table[i].cmd) + "0000");
	}
	CHECK_STR(Relocs(std::string(Pre) + "\tdw d*2\n"), "7:illegal relative expression");
	CHECK_STR(Relocs(std::string(Pre) + "\tdw e||1\n"), "7:illegal external expression");
	CHECK_STR(Relocs("\tds 40000\n\tdw x\nx:\n"), "7FFF1C41" "800003019C44" "0000");

	// 外部シンボルの番号は、セグメントの順 
	HUFILE f;
	std::string err;
	CHECK(Assemble("\textern a,b,c\n\tdw a\n\tseg dseg\n\tdw b\n\tseg cseg\n\tdw c\n", &f, &err));
	CHECK(f.externs.size() == 3);
	if (f.externs.size() == 3) {
		CHECK((f.externs[0] == "a") && (f.externs[1] == "c") && (f.externs[2] == "b"));
	}
}

static void testPublic(void)
{
	HUFILE f;
	std::string err;
	CHECK(Assemble("a::\tnop\n\tglobl b,k,x,y\nb:\tnop\nc:\tnop\nk equ 5\n\tdw x\n", &f, &err));
	CHECK(f.publics.size() == 3);
	CHECK(f.externs.size() == 1);				// 使わない y は、書かない
	if (f.publics.size() == 3) {
		CHECK(f.publics[0].name == "a");
		CHECK(f.publics[1].name == "b");
		CHECK(f.publics[1].value == HUSYM_OBJ_MAKE(1, 2));
		CHECK(f.publics[2].value == HUSYM_OBJ_MAKE(0, 5));
	}
	CHECK(Assemble("\tallpub\na:\n@b:\n\tds 70000\nc:\n", &f, &err));
	CHECK(f.publics.size() == 2);
	if (f.publics.size() == 2) {
		CHECK((f.publics[1].attr == HUSYM_ATTR_WIDE) && (f.publics[1].value == 70000) && (f.publics[1].seg == 1));
	}
	CHECK_STR(Bytes("\tglobl @a\n"), "1:illegal public symbol (@a)");
	CHECK_STR(Bytes("\tpublic z\n\tdw z\n"), "2:undefined symbol (z)");

	std::string n = "zeta";
	CHECK(symbolHash(&n) == ((((((((2u * 8164 + 'z') & 0xFFFF) * 8164 + 'e') & 0xFFFF) * 8164 + 't') & 0xFFFF) * 8164 + 'a') & 0xFFFF) % 2000);

	// .file 
	CHECK(Assemble("\tfile \"D:\\n.c\"\n\tfile \"b\"\n\tnop\n", &f, &err));
	CHECK(f.debugCount == 2);
	CHECK_STR(Hex(&f.debugTable), "FF0200000000FF02000000070000");
	CHECK((f.debugStrings.size() == 9) && (memcmp(f.debugStrings.data(), "D:\\n.c\0b", 9) == 0));
}

static void testOption(void)
{
	Assembler a;
	HUFILE f;
	ASCONFIG c;
	initConfig(&c);
	c.undefExtern = true;
	c.noEscape = true;
	c.stamp = 0x12345678;
	std::string src = "\tdw zz\n\tdb \"\\n\"\n";
	CHECK(a.assemble(&src, &c, &f));
	CHECK(f.stamp == 0x12345678);
	CHECK((f.externs.size() == 1) && (f.externs[0] == "zz"));
	CHECK_STR(Hex(&f.segments[0].data), "000000005C6E0000");

	// 書き出して読み直す 
	std::vector<u8> bin;
	std::string err;
	HUFILE g;
	CHECK(save(&f, &bin, &err));
	CHECK(load(bin.data(), bin.size(), &g, &err));
	CHECK(g.segments.size() == 1);

	// 同じ Assembler で、もう一度使える。前のエラーやシンボルは残らない 
	src = "a:\n\tdw qq\n";
	c.undefExtern = false;
	CHECK(!a.assemble(&src, &c, &f));
	CHECK(a.errors()->size() == 1);
	src = "a:\n\tnop\n";
	CHECK(a.assemble(&src, &c, &f));
	CHECK(a.errors()->empty());
}

// 期待する値は、実物の fxas の出力と、FXAS.TXT の例から
static void testMacroText(void)
{
	// FXAS.TXT の 4.6 の例 
	CHECK_STR(Bytes("mac macro x,y\n\tmov x,at\n\tmov y,x\n\tmov at,y\n\tendm\n\tmac rg0,hsp\n"), Bytes("\tmov rg0,at\n\tmov hsp,rg0\n\tmov at,hsp\n"));
	CHECK_STR(Bytes("mac macro dir\n\tsh&dir& rg0,rg1\n\tendm\n\tmac l\n"), Bytes("\tshl rg0,rg1\n"));
	CHECK_STR(Bytes("mac macro string\n\tstr \"This is &string& string.\"\n\tendm\n\tmac 1st\n"), Bytes("\tstr \"This is 1st string.\"\n"));

	// 置き換え 
	CHECK_STR(Bytes("x1 equ 9\nm .macro x\n\tdb x,x1,x&x&1,x & 3,0x1 ; x\n\t.endm\n\tm 1\n"), "01096F0101000000");
	CHECK_STR(Bytes("m macro x,y\n\tdb x&y,&x&&y&,7%y\n\tendm\n\tm 6,3\n"), "023F0100");
	CHECK_STR(Bytes("m macro x\n\tstr \"A & x &x& &y&\",'x','&x&'\n\tendm\n\tm 1\n"), Bytes("\tstr \"A & x 1 &y&\",'x','1'\n"));
	CHECK_STR(Bytes("m macro x\n\tstr \"\\\"x &x&\"\n\tendm\n\tm 1\n"), "22782031");
	CHECK_STR(Bytes("m macro x\n\tdb X\n\tendm\nX equ 2\n\tm 1\n"), "02000000");
	CHECK_STR(Bytes("m macro x\n\tstr \"&x&\"\n\tendm\n\tm \xE8\xA1\xA8\n"), "955C0000");
	CHECK_STR(Bytes("m macro n\nl&n&:\tdb n\n\tdb l&n&-l3\n\tendm\n\tm 3\n\tm 4\n"), "03000402");

	// 実引数 
	CHECK_STR(Bytes("m macro x,y\n\tstr x\n\tdb y\n\tendm\n\tm \"a,;b\",3 ; c\n"), "612C3B6203000000");
	CHECK_STR(Bytes("m macro x,y\n\tstr \"[&x&][&y&]\"\n\tendm\n\tm a b , \n"), "5B6120625D5B5D00");
	CHECK_STR(Bytes("m macro x,y\n\tdb 1\n\tendm\n\tm 1,2,\n\tm\n"), "01010000");
	CHECK_STR(Bytes("m macro x\n\tdb x\n\tendm\n\tm 1,2\n"), "4:too many arguments");
	CHECK_STR(Bytes("m macro x\n\tdb x\n\tendm\n\tm (1,2)\n"), "4:too many arguments");
	CHECK_STR(Bytes("m macro x\n\tdb x\n\tendm\n\tm \"a\n"), "4:string unterminated");

	// 名前。大文字と小文字を区別する。命令より先に探す 
	CHECK_STR(Bytes("Mac macro\n\tdb 1\n\tendm\n\tmac\n"), "4:bad opecode");
	CHECK_STR(Bytes("mac macro\n\tdb 1\n\tendm\n\t.mac\n"), "4:bad opecode");
	CHECK_STR(Bytes("\tmac\nmac macro\n\tdb 1\n\tendm\n"), "1:bad opecode");
	CHECK_STR(Bytes("\tnop\nnop macro\n\tdb 1\n\tendm\n\tnop\n"), "009A0100");
	CHECK_STR(Bytes("m macro\n\tdb 1\n\tendm\nm:\tm\nk\tm\n\tdb k-m\n"), "01010100");

	// .local、.exitm、入れ子 
	CHECK_STR(Bytes("m macro n\n\tlocal a,b\na:\tds n\nb:\tdb b-a\n\tendm\n\tm 1\n\tm 2\n"), "0001000002000000");
	CHECK_STR(Bytes("m macro n\n\tif n\n\tdb 1\n\texitm\n\telse\n\tdb 3\n\tendif\n\tdb 4\n\tendm\n\tm 0\n\tm 1\n\tdb 9\n"), "03040109");
	CHECK_STR(Bytes("o macro n\ni macro m\n\tdb n,m\n\tendm\n\ti 7\n\tendm\n\to 3\n\ti 8\n"), "03070308");
	CHECK_STR(Bytes("o macro x\ni macro x\n\tdb x\n\tendm\n\ti 9\n\tendm\n\to 3\n"), "09000000");
	CHECK_STR(Bytes("m macro\n\tdb 1\nm macro\n\tdb 2\n\tendm\n\tendm\n\tm\n\tm\n"), "01020000");
	std::string recur = "r macro n\n\tif n\n\tdb 1\n\tr n-1\n\tendif\n\tendm\n";
	CHECK(Bytes(recur + "\tr 31\n").size() == 64);
	CHECK_STR(Bytes(recur + "\tr 32\n"), "7:macro nesting over");
	CHECK_STR(Bytes("r macro\n\tr\n\tr\n\tendm\n\tr\n"), "5:macro nesting over");

	CHECK_STR(Bytes("m macro\n\tdb 1\n"), "1:missing endm");
	CHECK_STR(Bytes("\tendm\n"), "1:misplaced endm directive");
	CHECK_STR(Bytes("\tlocal a\n"), "1:misplaced local directive");
	CHECK_STR(Bytes("\texitm\n"), "1:misplaced exitm directive");
	CHECK_STR(Bytes("\tmacro\n\tendm\n"), "1:no symbol");
	CHECK_STR(Bytes("m macro 1\n\tendm\n"), "1:illegal operand");
	CHECK_STR(Bytes("m macro x\n\tnop\n\tdb x\n\tendm\n\tnop\n\tm zz\n"), "6:undefined symbol (zz)");
}

static void testRepeat(void)
{
	CHECK_STR(Bytes("n = 0\n\trept 4\n\tdb n\nn = n+1\n\tendm\n"), "00010203");
	CHECK_STR(Bytes("\trept 2\n\tdb 1\n\t.rept 3\n\tdb 2\n\tendm\n\tendm\n"), "0102020201020202");
	CHECK_STR(Bytes("\trept 0\n\tdb 1\n\tendm\n\tdb 9\n"), "09000000");
	CHECK_STR(Bytes("\trept 2\n\tendm\n\tdb 9\n"), "09000000");
	CHECK_STR(Bytes("\trept 3\n\tlocal a\na:\tdb a-c\n\tendm\nc equ 0\n"), Bytes("a:\tdb a-c\nb:\tdb b-c\nd:\tdb d-c\nc equ 0\n"));
	CHECK_STR(Bytes("n = 0\n\trept 4\nn = n+1\n\tif n==2\n\texitm\n\tendif\n\tdb n\n\tendm\n"), "01030400");
	CHECK_STR(Bytes("m macro c,v\n\trept c\n\tdb v\n\tendm\n\tendm\n\tm 3,7\n"), "07070700");
	CHECK_STR(Bytes("\trept -1\n\tdb 1\n\tendm\n"), "1:illegal range value");
	CHECK_STR(Bytes("\trept k\n\tdb 1\n\tendm\nk equ 1\n"), "1:expression not decide");
	CHECK_STR(Bytes("\trept 1\n\tdb 1\n"), "1:missing endm");
	CHECK_STR(Bytes("\trept 1000000\n\tnop\n\tendm\n"), "3:not enough memory");
}

static void testCondition(void)
{
	// 成り立つものだけを、並べた値で確かめる 
	static const struct {
		const char	*cond;
		bool		result;
	} Table[] = {
		{ "if 1", true },			{ "if 0", false },			{ "if -1", true },			{ "if 1==1 && 2>1", true },
		{ "if a", true },			{ "if q-p==1", true },		{ "iff 0", true },			{ ".iff 5", false },
		{ "ifdef a", true },		{ "ifdef z", false },		{ "ifndef z", true },		{ "ifdef later", false },
		{ "ifdef p", true },		{ "ifdef x", true },		{ "ifdef rg0", true },		{ "ifdef OPTION", true },
		{ "ifidn a,a", true },		{ "ifidn a , a ; c", true },	{ "ifidn a,A", false },	{ "ifidn \"a\",a", false },
		{ "ifidn \"a,b\",\"a,b\"", true },	{ "ifdif a,b", true },	{ "ifidn ,", true },	{ "ifidn a", false },
		{ "ifb", true },			{ "ifb ; c", true },		{ "ifb \"\"", false },		{ "ifnb a", true },
		{ "ifnb", false },			{ "ifcon 1+2", true },		{ "ifcon q-p", true },		{ "ifcon p", false },
		{ "ifcon x", false },		{ "ifcon zz", false },		{ "IFCON a", true },
	};
	const std::string pre = "\textern x\na equ 1\np:\tdb 5\nq:\n";
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		CHECK_STR(std::string(Table[i].cond) + "=" + Bytes(pre + "\t" + Table[i].cond + "\n\tdb 1\n\telse\n\tdb 2\n\tendif\nlater:\n"),
			std::string(Table[i].cond) + "=" + (Table[i].result ? "05010000" : "05020000"));
	}

	CHECK_STR(Bytes("\tif 0\n\tdb 1\n\telseif 1\n\tdb 2\n\telseif 1\n\tdb 3\n\telse\n\tdb 4\n\tendif\n"), "02000000");
	CHECK_STR(Bytes("\tif 0\n\tfoo\n\tstr \"a\n\tif zz\n\telse\n\tdb 1\n\tendif\n\telse\n\tdb 2\n\tendif\n"), "02000000");
	CHECK_STR(Bytes("\tif 1\n\tdb 1\n\telseif zz\n\tdb 2\n\tendif x\n"), "01000000");
	CHECK_STR(Bytes("a:\tif 1\n\tdb 1\nb:\tendif\n\tdb b-a\n"), "01010000");
	CHECK_STR(Bytes("m macro\n\tif 1\n\tdb 1\n\tendm\n\tm\n\tendif\n"), "01000000");
	CHECK_STR(Bytes("\tif k\n\tdb 1\n\telse\n\tfoo\n\tendif\nk equ 1\n"), "1:expression not decide");
	CHECK_STR(Bytes("\tif\n\tendif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tif 1 2\n\tendif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tnop\n\tif 1\n\tnop\n"), "2:missing endif");
	CHECK_STR(Bytes("\telse\n"), "1:misplaced else directive");
	CHECK_STR(Bytes("\telseif 1\n"), "1:misplaced elseif directive");
	CHECK_STR(Bytes("\tendif\n"), "1:misplaced endif directive");
	CHECK_STR(Bytes("\tnlist\n\tdb 1\n\t.list\n\tlall\n\tsall\n"), "01000000");

	// パス1でまだ定義のないシンボルは、パス2でも、まだないものとして扱う 
	CHECK_STR(Bytes("\tifndef k\n\tdb 1\n\tendif\nk:\tdb k+0-k\n"), "01000000");
}

static void testInclude(void)
{
	HUFILE f;
	CHECK_STR(Bytes("\tinclude one.inc ; c\n\t.include \"sub/two.inc\"\n\tdb 3\n"), "01020300");
	CHECK_STR(Bytes("a:\tinclude mac.inc\n\tim 5\n\tdb a-a\n"), "05000000");
	CHECK_STR(Bytes("\tif 1\n\tinclude endif.inc\n\tdb 1\n"), "07010000");
	CHECK_STR(Bytes("m macro x\n\tinclude x.inc\n\tdb 2\n\tendm\n\tm one\n"), "01020000");
	CHECK_STR(Bytes("m macro\n\tinclude exitm.inc\n\tdb 3\n\tendm\n\tm\n\tdb 4\n"), "01040000");
	CHECK_STR(Bytes("\tinclude zz.inc\n"), "1:include file not found zz.inc");
	CHECK_STR(Bytes("\tinclude \"one.inc\n"), "1:string unterminated");
	CHECK_STR(Bytes("\tinclude\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tinclude chain2\n"), "0901010101010101" "0101010101010101");
	CHECK_STR(Bytes("\tinclude chain1\n"), "1:nesting over");

	CHECK_STR(Bytes("\tbinclude a.bin\n\tinclude a.bin,b\n"), "01001A0405" "01001A0405" "0000");
	CHECK_STR(Bytes("\tbinload \"a.bin\"\n\tbinload 'a.bin',3\n\tbinload \"a.bin\",1,2\n"), "01001A0405" "0405" "001A" "000000");
	CHECK_STR(Bytes("\tbinload \"a.bin\",1,5\n"), "1:file size too short");
	CHECK_STR(Bytes("\tbinload \"a.bin\",6\n"), "1:file size too short");
	CHECK_STR(Bytes("\tbinload a.bin\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tinclude a.bin,c\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tbinclude zz\n"), "1:include file not found zz");
	CHECK_STR(Bytes("\tbss\n\tbinclude a.bin\n"), "2:data in bss segment");

	// エラーの場所は、インクルードしたファイルの中になる 
	Assembler a;
	ASCONFIG c;
	initConfig(&c);
	std::string src = "\tnop\n\tinclude err.inc\n\tbar\n";
	CHECK(!a.assemble(&src, &c, &f));			// readFile がない
	CHECK(a.errors()->size() == 2);
	c.readFile = ReadTestFile;
	CHECK(!a.assemble(&src, &c, &f));
	CHECK(a.errors()->size() == 2);
	if (a.errors()->size() == 2) {
		CHECK((a.errors()->at(0).file == "err.inc") && (a.errors()->at(0).line == 2));
		CHECK((a.errors()->at(1).file == "") && (a.errors()->at(1).line == 3));
	}
	src = "\tdb OPTION\nOPTION equ 2\n";
	c.defines.push_back("OPTION");
	CHECK(!a.assemble(&src, &c, &f));
	src = "\tdb OPTION\n";
	CHECK(a.assemble(&src, &c, &f));
	CHECK_STR(Hex(&f.segments[0].data), "01000000");

	// -z の作り直しでも、マクロを最初から広げ直す 
	c.longBranch = true;
	src = "far macro x\n\tlocal a\n\tbz a\n\tds x\na:\n\tendm\n\tfar 2\n\tfar 300\n\tfar 2\n";
	CHECK(a.assemble(&src, &c, &f));
	CHECK(f.segments[0].size == (((2 + 2) + (6 + 300) + (2 + 2) + 3) & ~3u));
}

// ここから testFlow まで、期待する値は、実物の fxas の出力（わざと変えたところは、assembler_frame.cpp と assembler_flow.cpp の冒頭）と、
// 同じ意味の、ふつうの命令
static void testStruct(void)
{
	HUFILE f;
	std::string err;
	// FXAS.TXT の 4.4 の例 
	CHECK_STR(Bytes("sval .struct 100\ntag1 .ds 2\ntag2 .ds 2\ntag3 .ds 4\ntag4 .ds 4\n\t.ends\n\tdb sval,tag1,tag2,tag3,tag4\n"), "70646668" "6C000000");
	const std::string sp = "auto struct[sp]\ni: ds 2\nj: ds 2\n\tends\n";
	CHECK_STR(Bytes(sp + "\tadd #-auto,sp\n\tmov i,ra1\n\tmov j,ra1\n\tmov ra1,j\n\tmov #j,ra1\n\tadd #auto,sp\n"),
		Bytes("\tadd #-4,sp\n\tmov 0(sp),ra1\n\tmov 2(sp),ra1\n\tmov ra1,2(sp)\n\tmov #2,ra1\n\tadd #4,sp\n"));
	CHECK_STR(Bytes(sp + "\tmov j+4,rg0\n\tld.h j,rg0\n\tst.b rg0,i\n\tadd j,rg0\n\tadd rg0,j\n\tlea j,rg0\n\tmov j(rg1),rg0\n\tcmp #3,j\n"),
		Bytes("\tmov 6(sp),rg0\n\tld.h 2(sp),rg0\n\tst.b rg0,0(sp)\n\tadd 2(sp),rg0\n\tadd rg0,2(sp)\n\tlea 2(sp),rg0\n\tmov 2(rg1),rg0\n\tcmp #3,2(sp)\n"));
	CHECK_STR(Bytes("a struct\nx ds 3\ny ds 1\n\talign 4\nz ds .\n\talign 8\n\tends\n\tdb a,x,y,z\n"), "08000304");
	CHECK_STR(Bytes("a struct 3\nx align 4\ny db 4,5\nk equ 7\n\tends\n\tdb x,y,a,k\n"), "03040607");
	CHECK_STR(Bytes("a struct -8\nx ds 4\ny ds 4\n\tends\n\tdb a,x,y\n"), "00F8FC00");
	CHECK_STR(Bytes("a struct\nx ds 4\n\tends\na struct\nz ds 8\n\tends\n\tdb a\na set 3\n\tdb a\n"), "08030000");
	CHECK_STR(Bytes("a struct[sp]\nx ds 4\n\tends\nk equ x\n\tifcon x\n\tmov k,rg0\n\tendif\n"), Bytes("\tmov 0(zero),rg0\n"));
	CHECK(Assemble("a:: struct\nx:: ds 4\n\tends\n\tnop\n", &f, &err) && (f.publics.size() == 2) && (f.publics[0].name == "a"));

	CHECK_STR(Bytes("\tstruct 8\n"), "1:no symbol");
	CHECK_STR(Bytes("\tends\n"), "1:misplaced ends");
	CHECK_STR(Bytes("\tnop\na struct\nx ds 4\n"), "2:missing ends");
	CHECK_STR(Bytes("a struct\n\tseg dseg\n\tends\n"), "2:missing ends");
	CHECK_STR(Bytes("a struct\nb struct\n\tends\n"), "2:misplaced struct");
	CHECK_STR(Bytes("a struct k\nx ds 4\n\tends\nk equ 5\n"), "1:expression not decide");
	CHECK_STR(Bytes("a equ 1\na struct\n\tends\n"), "2:multi definition");
	CHECK_STR(Bytes("a struct\nx ds 4\n\tends\nx:\n"), "4:multi definition");
	CHECK_STR(Bytes("\tmov x,rg0\na struct[sp]\nx ds 4\n\tends\n"), "1:expression not decide");
	CHECK_STR(Bytes("a struct[at]\nx ds 4\n\tends\n\tmov #5,x\n"), "4:register at is used by macro expansion");
}

static void testText(void)
{
	CHECK_STR(Bytes("s defs \"abc\"\n\tstr s\n\tdb s\n"), "6162636162630000");
	CHECK_STR(Bytes("s defs rg0\nt defs rg1 ; c\n\tmov s,t\n"), Bytes("\tmov rg0,rg1\n"));
	CHECK_STR(Bytes("s defs 5\nt defs s+1\ns defs 6\n\tdb t,s,'s',s1\ns1 equ 1\n"), "07067301");
	CHECK_STR(Bytes("s defs 5\nx equ s\n\trept s\n\tdb x\n\tendm\n"), "0505050505000000");
	CHECK_STR(Bytes("s defs 5\nm macro a\n\tdb a\n\tstr \"&a&\"\n\tendm\n\tm s\n"), "05730000");
	CHECK_STR(Bytes("s defs 5\n\tifdef s\n\tdb 1\n\tendif\n\tifidn s,5\n\tdb 2\n\tendif\n\tif 0\n\telseif s==5\n\tdb 3\n\tendif\n"), "01020300");
	CHECK_STR(Bytes("s defs s+1\n\tdb s\n"), "2:undefined symbol (s)");
	CHECK_STR(Bytes("s defs 1\ns set 5\n"), "2:symbol type not match");
	CHECK_STR(Bytes("s = 5\ns defs 1\n"), "2:symbol type not match");
	CHECK_STR(Bytes("s defs 1\ns:\n"), "2:multi definition");
	CHECK_STR(Bytes("s defs nop\n\ts\n"), "2:bad opecode");
	CHECK_STR(Bytes("\tdefs 5\n"), "1:no symbol");
	std::string deep = "a0 defs 1111111111\n";
	for (int i = 1; i < 12; i++) {
		std::string p = "a" + std::to_string(i - 1);
		deep += "a" + std::to_string(i) + " defs " + p + "+" + p + "+" + p + "+" + p + "\n";
	}
	CHECK_STR(Bytes(deep + "\tdw a11\n"), "13:not enough memory");
}

static void testPush(void)
{
	// FXAS.TXT の 6.5 の例 
	CHECK_STR(Bytes("\tpush rg0,rg5-rg7\n\tpop rg0,rg5-rg7\n"),
		Bytes("\tadd #-16,sp\n\tst.w rg0,0(sp)\n\tst.w rg5,4(sp)\n\tst.w rg6,8(sp)\n\tst.w rg7,12(sp)\n"
			"\tld.w 12(sp),rg7\n\tld.w 8(sp),rg6\n\tld.w 4(sp),rg5\n\tld.w 0(sp),rg0\n\taddi #16,sp,sp\n"));
	CHECK_STR(Bytes("\tpush (arg5:4,arg6:4),arg1:ra0,arg2:ra1,arg3:ra2,arg4:ra3,link,rg7-rg9,tmp:4\n"
			"\tmov arg1,ra1\n\tmov arg4,ra1\n\tmov arg5,ra1\n\tmov arg6,ra1\n\tmov tmp,ra1\n\tpop 16,link,rg7-rg9,tmp:4\n"),
		Bytes("\taddi #-36,sp,sp\n\tst.w ra0,0(sp)\n\tst.w ra1,4(sp)\n\tst.w ra2,8(sp)\n\tst.w ra3,12(sp)\n\tst.w link,16(sp)\n"
			"\tst.w rg7,20(sp)\n\tst.w rg8,24(sp)\n\tst.w rg9,28(sp)\n"
			"\tld.w 0(sp),ra1\n\tld.w 12(sp),ra1\n\tld.w 36(sp),ra1\n\tld.w 40(sp),ra1\n\tld.w 32(sp),ra1\n"
			"\tld.w 28(sp),rg9\n\tld.w 24(sp),rg8\n\tld.w 20(sp),rg7\n\tld.w 16(sp),link\n\taddi #36,sp,sp\n"));
	CHECK_STR(Bytes("\tpush buf:256,link\n\tmov #buf,ra1\n\tmov #buf+4,ra1\n"),
		Bytes("\taddi #-260,sp,sp\n\tst.w link,256(sp)\n\tmovea #0,sp,ra1\n\tmovea #4,sp,ra1\n"));

	CHECK_STR(Bytes("\tpush x:3,y:1,rg0\n\tmov y,rg1\n"), Bytes("\tadd #-8,sp\n\tst.w rg0,4(sp)\n\tmov 3(sp),rg1\n"));
	CHECK_STR(Bytes("\tpush rg7-rg6\n"), Bytes("\tadd #-8,sp\n\tst.w rg7,0(sp)\n\tst.w rg6,4(sp)\n"));
	CHECK_STR(Bytes("\tpush psw,rg0\n\tpop psw,rg0\n"),
		Bytes("\tadd #-8,sp\n\tstsr psw,at\n\tst.w at,0(sp)\n\tst.w rg0,4(sp)\n\tld.w 4(sp),rg0\n\tld.w 0(sp),at\n\tldsr at,psw\n\tadd #8,sp\n"));
	CHECK_STR(Bytes("\tpush 40000\n\tpop 40000\n"),
		Bytes("\tmov #40000,at\n\tsub at,sp\n\tmov #40000,at\n\tadd at,sp\n"));
	CHECK_STR(Bytes("\tpush z:4\n\tpush link,z:4\n\tmov z,rg0\n"), Bytes("\tadd #-4,sp\n\tadd #-8,sp\n\tst.w link,0(sp)\n\tmov 4(sp),rg0\n"));

	CHECK_STR(Bytes("\tpush psw,at\n"), "1:register at is used by macro expansion");
	CHECK_STR(Bytes("\tpush\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tpush #4\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tpush -4\n"), "1:illegal range value");
	CHECK_STR(Bytes("\tpush (rg1)\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tpush x:rg0-rg2\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tpush k\nk equ 8\n"), "1:expression not decide");
	CHECK_STR(Bytes("x equ 5\n\tpush x:rg0\n"), "2:multi definition");
	CHECK_STR(Bytes("\tmov x,rg0\n\tpush x:rg0\n"), "1:expression not decide");
}

static void testFlow(void)
{
	// 条件と、成り立たないときに飛ぶ命令 
	static const struct {
		const char	*cond;
		const char	*code;
	} Table[] = {
		{ "rg0==5",			"cmp #5,rg0\n\tbnz e" },			{ "rg0 > 5",		"cmp #5,rg0\n\tbnh e" },
		{ "rg0>=5",			"cmp #5,rg0\n\tbl e" },			{ "rg0<5",			"cmp #5,rg0\n\tbnl e" },
		{ "rg0<=5",			"cmp #5,rg0\n\tbh e" },			{ "rg0!=5",			"cmp #5,rg0\n\tbz e" },
		{ "rg0 sgt 5",		"cmp #5,rg0\n\tble e" },			{ "rg0 slt -5+0",	"cmp -5(zero),rg0\n\tbge e" },
		{ "5>rg0",			"cmp #5,rg0\n\tbnl e" },			{ "100 sge rg0",	"cmp #100,rg0\n\tbgt e" },
		{ "rg0==rg1",		"cmp rg0,rg1\n\tbnz e" },			{ "rg0>rg1",		"cmp rg0,rg1\n\tbnl e" },
		{ "rg0==#3+4",		"cmp #7,rg0\n\tbnz e" },			{ "rg0==(5)",		"cmp #5,rg0\n\tbnz e" },
		{ "4(rg0)>5",		"cmp #5,4(rg0)\n\tbnh e" },		{ "4(rg0).ub sle 5",	"cmp.ub #5,4(rg0)\n\tbgt e" },
		{ "4(rg0)>rg1",		"cmp rg1,4(rg0)\n\tbnh e" },		{ "rg1>4(rg0) .h",	"cmp.h rg1,4(rg0)\n\tbnl e" },
		{ "u>rg0",			"cmp u,rg0\n\tbnl e" },			{ "rg0>u.b",		"cmp.b u,rg0\n\tbnh e" },
		{ "[u]==rg0",		"cmp [u],rg0\n\tbnz e" },			{ "4[u].uh>5",		"cmp.uh #5,4[u]\n\tbnh e" },
		{ "(rg0+)==rg1",	"cmp rg1,(rg0+)\n\tbnz e" },		{ "rg0==1.5",		"cmp #1.5,rg0\n\tbnz e" },
		{ "==",				"bnz e" },							{ "sgt",			"ble e" },
		{ "!=",				"bz e" },							{ "(==)",			"bnz e" },
		{ "!(rg0==1)",		"cmp #1,rg0\n\tbz e" },			{ "((rg0==1))",		"cmp #1,rg0\n\tbnz e" },
		{ "rg0==1&&rg1==2",	"cmp #1,rg0\n\tbnz e\n\tcmp #2,rg1\n\tbnz e" },
		{ "rg0==1||rg1==2",	"cmp #1,rg0\n\tbz t\n\tcmp #2,rg1\n\tbnz e" },
		{ "(rg0==1||rg1==2)&&rg2==3",	"cmp #1,rg0\n\tbz a\n\tcmp #2,rg1\n\tbnz e\na:\tcmp #3,rg2\n\tbnz e" },
		{ "!(rg0==5&&(rg1==6||rg2==7))||rg3==1",	"cmp #5,rg0\n\tbnz t\n\tcmp #6,rg1\n\tbz a\n\tcmp #7,rg2\n\tbnz t\na:\tcmp #1,rg3\n\tbnz e" },
	};
	const std::string pre = "\textern u\n";
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		std::string name = std::string(Table[i].cond) + "=";
		CHECK_STR(name + Bytes(pre + "\t_if " + Table[i].cond + "\n\tnop\n\t_endif\n"), name + Bytes(pre + "\t" + Table[i].code + "\nt:\tnop\ne:\n"));
	}

	CHECK_STR(Bytes("\t_if rg0==5\n\tnop\n\t_elseif rg0==6\n\tinc rg1\n\t_else\n\tinc rg0\n\t_endif\n"),
		Bytes("\tcmp #5,rg0\n\tbnz a\n\tnop\n\tbr e\na:\tcmp #6,rg0\n\tbnz b\n\tinc rg1\n\tbr e\nb:\tinc rg0\ne:\n"));
	CHECK_STR(Bytes("l:\t_if rg0==1&&rg1==2 , l\n\t_if >,l\n"), Bytes("l:\tcmp #1,rg0\n\tbnz a\n\tcmp #2,rg1\n\tbz l\na:\tbh l\n"));
	CHECK_STR(Bytes("\t_while rg0<10\n\tinc rg0\n\t_break\n\t_continue\n\t_endwhile\n"),
		Bytes("\tbr c\nl:\tinc rg0\n\tbr e\n\tbr c\nc:\tcmp #10,rg0\n\tbl l\ne:\n"));
	CHECK_STR(Bytes("\t_do\n\tinc rg0\n\t_continue rg1==2\n\t_break\n\t_until rg0==10||rg1==1\n"),
		Bytes("l:\tinc rg0\n\tcmp #2,rg1\n\tbz l\n\tbr e\n\tcmp #10,rg0\n\tbz e\n\tcmp #1,rg1\n\tbnz l\ne:\n"));
	CHECK_STR(Bytes("\t_loop #100,rg0\n\tnop\n\t_if rg1==1\n\t_break\n\t_endif\n\t_endloop\n"),
		Bytes("\tmov #100,rg0\nl:\tnop\n\tcmp #1,rg1\n\tbnz a\n\tbr e\na:\tadd #-1,rg0\n\tbnz l\ne:\n"));
	CHECK_STR(Bytes("\t_loop.ub 4(rg0),rg1\n\t_endloop\n\t_loop rg0,rg1\n\t_endloop\n\t_loop\n\t_continue ==\n\t_endloop\n"),
		Bytes("\tmov.ub 4(rg0),rg1\na:\tadd #-1,rg1\n\tbnz a\n\tmov rg0,rg1\nb:\tadd #-1,rg0\n\tbnz b\nc:\tbz c\n\tbr c\n"));

	// 遠い分岐。1行に分岐がいくつもあっても、遠いものだけを広げる 
	Assembler a;
	ASCONFIG c;
	initConfig(&c);
	std::string far = "l:\tnop\n\tds 300\n\t_if rg0==1&&rg1==2,l\n";
	CHECK_STR(Bytes(far), "3:immediate bit field over");
	c.longBranch = true;
	HUFILE f;
	CHECK(a.assemble(&far, &c, &f));
	CHECK(f.segments[0].size == ((2 + 300 + 2 + 2 + 2 + 2 + 4 + 3) & ~3u));

	CHECK_STR(Bytes("\t_if rg0\n\t_endif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\t_if ==5\n\t_endif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\t_if !rg0==5\n\t_endif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\t_if 4(rg0)==4(rg1)\n\t_endif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\t_if 5==4(rg1)\n\t_endif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\t_if rg0.b==5\n\t_endif\n"), "1:illegal operand");
	CHECK_STR(Bytes("\t_if 4(rg0)==100\n\t_endif\n"), "1:immediate bit field over");
	CHECK_STR(Bytes("\t_if (rg0+).s==rg1\n\t_endif\n"), "1:illegal addressing mode");
	CHECK_STR(Bytes("\t_if rg0==1\n\tnop\n"), "1:missing _endif");
	CHECK_STR(Bytes("\t_do\n"), "1:missing _until");
	CHECK_STR(Bytes("\t_while ==\n"), "1:missing _endwhile");
	CHECK_STR(Bytes("\t_loop\n"), "1:missing _endloop");
	CHECK_STR(Bytes("\t_while\n\t_endwhile\n"), "1:illegal addressing mode");
	CHECK_STR(Bytes("\t_else\n"), "1:misplaced else directive");
	CHECK_STR(Bytes("\t_if ==\n\t_else\n\t_elseif ==\n\t_endif\n"), "3:misplaced elseif directive");
	CHECK_STR(Bytes("\t_endif\n"), "1:misplaced endif directive");
	CHECK_STR(Bytes("\t_until ==\n"), "1:misplaced until");
	CHECK_STR(Bytes("\t_endwhile\n"), "1:misplaced endwhile");
	CHECK_STR(Bytes("\t_endloop\n"), "1:misplaced endloop");
	CHECK_STR(Bytes("\t_if ==\n\t_break\n\t_endif\n"), "2:misplaced break");
	CHECK_STR(Bytes("\t_continue\n"), "1:misplaced continue");
}

static void testListing(void)
{
	Assembler a;
	ASCONFIG c;
	HUFILE f;
	initConfig(&c);
	c.readFile = ReadTestFile;
	c.list = true;
	std::string src = "\tnop\n\tinclude one.inc\nm macro x\n\tdb x\n\tendm\n\tm 5\n\tif 0\n\tnop\n\tendif\n\tnlist\n\tnop\n\tlist\n\tsall\n\tm 6\n"
		"\tlall\n\tm 7\n\tseg dseg\ns struct\nx ds 4\n\tends\n";
	CHECK(a.assemble(&src, &c, &f));
	std::string text;
	for (size_t i = 0; i < a.listing()->size(); i++) {
		const ASLISTLINE *l = &(*a.listing())[i];
		text += l->file + std::to_string(l->line) + ":" + std::to_string(l->seg) + ":" + std::to_string(l->offset) + (l->expanded ? "+ " : " ");
	}
	CHECK_STR(text, "1:1:0 2:1:2 one.inc1:1:2 3:1:3 4:1:3 5:1:3 6:1:3 6:1:3+ 7:1:4 10:1:4 13:1:6 14:1:6 15:1:7 16:1:7 16:1:7+ 17:1:8 18:2:0 19:0:0 20:0:4 ");

	// -x 
	c.locals = true;
	src = "\tglobl p\np:\nl:\tnop\n.d:\n@c:\nk equ 1\ns struct\nx ds 4\n\tends\n";
	CHECK(a.assemble(&src, &c, &f));
	CHECK(f.publics.size() == 3);
}

// 壊れた入力で、落ちないこと
static void testBroken(void)
{
	static const char Chars[] = "\t .:;#$%'\"\\()[]+-*/&|<>=!~,01xhr1abdwequ\n";
	u32 seed = 1;
	for (int n = 0; n < 20000; n++) {
		std::string src;
		for (int i = 0; i < 24; i++) {
			seed = seed * 1103515245u + 12345u;
			src.push_back(Chars[(seed >> 16) % (sizeof(Chars) - 1)]);
		}
		Bytes(src);
	}

	// 疑似命令の並び 
	static const char *const Words[] = {
		"\tif 1\n", "\tif 0\n", "\tifdef m\n", "\telse\n", "\telseif 1\n", "\tendif\n", "\tendm\n", "\trept 2\n", "\trept 0\n",
		"m macro x\n", "m macro x,y\n", "\tm 1\n", "\tm\n", "\tm x,&x&\n", "\tlocal x\n", "\tlocal a,b\n", "\texitm\n", "x:\n", "&x&:\n",
		"\t_if rg0==1 && (rg1==2 || x==3)\n", "\t_else\n", "\t_elseif !(==)\n", "\t_endif\n", "\t_while rg0>x,x\n", "\t_endwhile\n", "\t_do\n",
		"\t_until b.h==rg0\n", "\t_loop #3,rg0\n", "\t_endloop\n", "\t_break x<rg1\n", "\t_continue\n", "s struct[sp]\n", "\tends\n", "\tds 200\n",
		"\tpush x:rg0,(b:4),psw\n", "\tpop rg1-rg3\n", "t defs x+t\n", "\tdw t,s\n", "\tmov b,s\n",
		"a:\tdb a\n", "\tdb \"&x&\"\n", "\tinclude mac.inc\n", "\tinclude exitm.inc\n", "\tinclude chain9\n", "\tim x\n", "\tend\n", "\tm \"\n",
	};
	for (int n = 0; n < 20000; n++) {
		std::string src;
		for (int i = 0; i < 16; i++) {
			seed = seed * 1103515245u + 12345u;
			src += Words[(seed >> 16) % (sizeof(Words) / sizeof(Words[0]))];
		}
		Bytes(src);
	}
	CHECK(true);
}

int main(void)
{
	testNumber();
	testExpr();
	testInstruction();
	testMacro();
	testLongBranch();
	testLabel();
	testScope();
	testData();
	testSegment();
	testReloc();
	testPublic();
	testOption();
	testMacroText();
	testRepeat();
	testCondition();
	testInclude();
	testStruct();
	testText();
	testPush();
	testFlow();
	testListing();
	testBroken();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail ? 1 : 0);
}
