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

static bool Assemble(const std::string &src, HUFILE *out, std::string *err)
{
	Assembler a;
	ASCONFIG c = { false, false, 0 };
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
		// 命令の展開は、まだない
		{ "mov #16,r1",				"1:not supported yet (macro expansion)" },
		{ "mov #e,r1",				"1:not supported yet (macro expansion)" },
	};
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		std::string src = std::string("\t") + Table[i].src + "\n\textern e\n";
		CHECK_STR(Bytes(src), Table[i].bytes);
	}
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

static void testData(void)
{
	CHECK_STR(Bytes("\tdb 1,-1,\"a;\\n\",'b'\n"), "01FF613B0A620000");
	CHECK_STR(Bytes("\tdh -2,'ab'\n\tdw $12345678\n"), "FEFF626178563412");
	CHECK_STR(Bytes("\tds 2,$FF\n\talign 4\n\t.strz \"a\"\n\tstr \"b\"\n"), "FFFF000061006200");
	CHECK_STR(Bytes("\tdb 256\n"), "1:byte out of range");
	CHECK_STR(Bytes("\tdh 65536\n"), "1:word out of range");
	CHECK_STR(Bytes("\tdb \"ab\"+1\n"), "1:byte out of range");
	CHECK_STR(Bytes("\tds 0\n"), "1:illegal range value");
	CHECK_STR(Bytes("\talign 1025\n"), "1:illegal range value");
	CHECK_STR(Bytes("\tds x\nx equ 1\n"), "1:expression not decide");
	CHECK_STR(Bytes("\tdb 1,\n"), "1:illegal operand");
	CHECK_STR(Bytes("\tfail \"stop\"\n"), "1:stop");
	CHECK_STR(Bytes("\tmacro\n"), "1:not supported yet");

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
	ASCONFIG c = { true, true, 0x12345678 };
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
	CHECK(true);
}

int main(void)
{
	testNumber();
	testExpr();
	testInstruction();
	testLabel();
	testData();
	testSegment();
	testReloc();
	testPublic();
	testOption();
	testBroken();
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail ? 1 : 0);
}
