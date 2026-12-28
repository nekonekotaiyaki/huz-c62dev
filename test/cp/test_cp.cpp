//--------------------------------------------------------------------------------------------------
// File		: test_cp.cpp
// Desc		: huzcp（C のプリプロセッサ）のテスト。期待する値は、C90 の決まりと、実物の fxcp の出力から
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include "cp/preproc.h"

using namespace c62dev::cp;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_STR(a, b)	do { gCount++; std::string _a = (a), _b = (b); if (_a != _b) { gFail++; printf("FAIL %s:%d: %s\n  %s\n  %s\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } } while (0)

//--------------------------------------------------------------------------------------------------
// ReadTestFile
// Desc		: #include で読むファイル
// Param	: 場所
//			: 格納先
//			: （使わない）
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool ReadTestFile(const std::string *path, std::string *data, void *user)
{
	static const struct {
		const char	*path;
		const char	*data;
	} Files[] = {
		{ "a.h",		"int a;\n" },
		{ "nonl.h",		"int n;" },
		{ "sub/b.h",	"#include \"c.h\"\nint b;\n" },
		{ "sub/c.h",	"int c;\n" },
		{ "inc/z.h",	"int z = __LINE__; char *f = __FILE__;\n" },
		{ "inc/a.h",	"int inc_a;\n" },
		{ "self.h",		"#include \"self.h\"\n" },
		{ "if.h",		"#if 1\n" },
		{ "asm.h",		"#asm\n nop\n" },
		{ "guard.h",	"#ifndef G\n#define G\nint g;\n#endif\n" },
	};
	(void)user;
	for (size_t i = 0; i < sizeof(Files) / sizeof(Files[0]); i++) {
		if (*path == Files[i].path) {
			*data = Files[i].data;
			return (true);
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// Run
// Desc		: 処理して、結果を1つの文字にする
// Param	: ソース
//			: 行番号を出すなら true
// Return	: 出力。エラーと警告があれば、後ろに「行:E 内容」「行:W 内容」を並べる（エラーなら、出力は入れない）
//--------------------------------------------------------------------------------------------------
static std::string Run(const std::string &source, bool marker = false)
{
	Preprocessor p;
	CPCONFIG c;
	initConfig(&c);
	c.readFile = ReadTestFile;
	c.noMarker = !marker;
	c.paths.push_back("inc");
	c.date = "Dec 27 2026";
	c.time = "01:02:03";
	c.version = "9.9";
	std::string name = "t.c";
	std::string out;
	bool ok = p.run(&name, &source, &c, &out);
	std::string text = ok ? out : std::string();
	for (size_t i = 0; i < p.errors()->size(); i++) {
		const CPERROR *e = &(*p.errors())[i];
		text += std::to_string(e->line) + (e->warning ? ":W " : ":E ") + e->message + "\n";
	}
	return (text);
}
//--------------------------------------------------------------------------------------------------
// Line
// Desc		: 最後の1行だけを返す（マクロの試験用）
// Param	: ソース
// Return	: 最後の行
//--------------------------------------------------------------------------------------------------
static std::string Line(const std::string &source)
{
	std::string text = Run(source);
	size_t end = text.find_last_not_of('\n');
	if (end == std::string::npos) {
		return ("");
	}
	size_t top = text.find_last_of('\n', end);
	return (text.substr((top == std::string::npos) ? 0 : (top + 1), end - ((top == std::string::npos) ? (size_t)-1 : top)));
}
//--------------------------------------------------------------------------------------------------
// TestText
// Desc		: マクロのない文、コメント、行のつなぎ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestText(void)
{
	CHECK_STR(Run("int a;\n\n\tint  b; // c\nint c; /* x */ int d;\n"), "int a;\n\n\tint  b;\nint c;   int d;\n");
	CHECK_STR(Run("a /* 1\n2 */ b\nc\n"), "a\n   b\nc\n");
	CHECK_STR(Run("in\\\nt x\\\n;\r\ny\r\n"), "int\n x\n;\ny\n");
	CHECK_STR(Run("a\n\x1A" "b\n"), "a\n");
	CHECK_STR(Run("\xEF\xBB\xBF" "a"), "a\n");
	CHECK_STR(Run("\"/*\" '\"' \"\\\"//\" /**/;\n"), "\"/*\" '\"' \"\\\"//\"  ;\n");
	CHECK_STR(Run("char *s = \"\xE8\xA1\xA8\xE7\xA4\xBA\"; /* \xE3\x82\xBD */ x\n"), "char *s = \"\xE8\xA1\xA8\xE7\xA4\xBA\";   x\n");
	CHECK_STR(Run("a /* b\n"), "2:E unterminated comment\n");
	CHECK_STR(Run("x\n\"abc\n"), "2:E unterminated string or character constant\n");
	CHECK_STR(Run(""), "");

	// 行番号 
	CHECK_STR(Run("a\n\n\nb\n", true), "# 1 \"t.c\"\na\n\n\nb\n");
	CHECK_STR(Run("a\n\n\n\n\n\n\n\n\n\nb\n", true), "# 1 \"t.c\"\na\n# 11 \"t.c\"\nb\n");
	CHECK_STR(Run("a\n#include \"a.h\"\nb\n#include \"a.h\"\n#include \"a.h\"\n", true),
		"# 1 \"t.c\"\na\n# 1 \"a.h\"\nint a;\n# 3 \"t.c\"\nb\n# 1 \"a.h\"\nint a;\n# 1 \"a.h\"\nint a;\n");
}
//--------------------------------------------------------------------------------------------------
// TestMacro
// Desc		: マクロの置き換え
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestMacro(void)
{
	CHECK_STR(Line("#define N 3\n1N N x.N N->N \"N\" 'N' .N5 N\n"), "1N 3 x. 3 3->3 \"N\" 'N' .N5 3");
	CHECK_STR(Line("#define F(x) [x]\nF(1) F (2) F F(a,b) F()\n").substr(0, 4), "2:W ");
	CHECK_STR(Line("#define F(x) [x]\nF(1) F (2) F F(  a  b ) F() F((1,2))\n"), "[1] [2] F [a  b] [] [(1,2)]");
	CHECK_STR(Line("#define T(a,b) a-b\nT(1) T(1,2,3)\n"), "2:W argument mismatch (T)");
	CHECK_STR(Run("#define T(a,b) a-b\nT(1) T(1,2,3) T(,)\n").substr(0, 12), "1- 1-2 -\n2:W");
	CHECK_STR(Run("#define E() x\nE() E( ) E\n"), "x x E\n");
	CHECK_STR(Line("#define M(a,b) ((a)>(b)?(a):(b))\nM(1,M(2,3))\n"), "((1)>(((2)>(3)?(2):(3)))?(1):(((2)>(3)?(2):(3))))");
	CHECK_STR(Run("#define F(a,b) a b\nF( /* x\ny */ 1 // z\n , 2\n ) c\nd\n"), "1 2\n\n\n c\nd\n");
	CHECK_STR(Run("#define F(a) <a>\nF\n(1) F\n#define G 5\nG\n"), "<1>\n F\n\n5\n");
	CHECK_STR(Run("#define F(a) a\nF(1\n#define Z 5\nZ\n)\n"), "1 5\n");
	CHECK_STR(Run("#define F(a) a\nF(1\n#include \"a.h\"\n)\n"), "3:E #include in macro arguments\n");
	CHECK_STR(Run("#define F(a) a\nx\nF(1\n"), "3:E unterminated macro call (F)\n");

	// 自分を呼ぶもの 
	CHECK_STR(Line("#define foo foo+1\n#define f(x) f(x)+x\n#define A B\n#define B A\nfoo f(f(2)) A B\n"), "foo+1 f(f(2)+2)+f(2)+2 A B");
	CHECK_STR(Line("#define h(a) a*k\n#define k(a) h(a)\nh(2)(9)\n"), "2*9*k");
	CHECK_STR(Line("#define N(x) x\n#define P(a) N(Q)(a)\n#define Q(a) N(P)(a)\nP(42)\n"), "P(42)");

	// C90 の 6.8.3 の例 
	CHECK_STR(Run("#define x 3\n#define f(a) f(x * (a))\n#undef x\n#define x 2\n#define g f\n#define z z[0]\n#define h g(~\n#define m(a) a(w)\n#define w 0,1\n#define t(a) a\n"
		"f(y+1) + f(f(z)) % t(t(g)(0) + t)(1);\ng(x+(3,4)-w) | h 5) & m\n(f)^m(m);\n"),
		"f(2 * (y+1)) + f(2 * (f(2 * (z[0])))) % f(2 * (0)) + t(1);\nf(2 * (2+(3,4)-0,1)) | f(2 * (~ 5)) & f(2 * (0,1))\n^m(0,1);\n");
	CHECK_STR(Run("#define str(s) # s\n#define xstr(s) str(s)\n#define debug(s, t) printf(\"x\" # s \"= %d, x\" # t \"= %s\", \\\nx ## s, x ## t)\n"
		"#define INCFILE(n) vers ## n\n#define glue(a, b) a ## b\n#define xglue(a, b) glue(a, b)\n#define HIGHLOW \"hello\"\n#define LOW LOW \", world\"\n"
		"debug(1, 2);\nfputs(str(strncmp(\"abc\\0d\", \"abc\", '\\4') /* this goes away */\n== 0) str(: @\\n), s);\nxstr(INCFILE(2).h)\nglue(HIGH, LOW);\nxglue(HIGH, LOW)\n"),
		"printf(\"x\" \"1\" \"= %d, x\" \"2\" \"= %s\", x1, x2);\nfputs(\"strncmp(\\\"abc\\\\0d\\\", \\\"abc\\\", '\\\\4') == 0\"\n \": @\\n\", s);\n\"vers2.h\"\n\"hello\";\n\"hello\" \", world\"\n");

	// ## の相手が空 
	CHECK_STR(Line("#define C(a,b) a##b\n#define N 3\nC(x,1) C(N,N) C(,a) C(a,) C(,) C(+,+) C( a , b )\n"), "x1 NN a a  ++ ab");
	CHECK_STR(Line("#define C(a,b) a##b\n#define AB 9\nC(A,B)\n"), "9");
	CHECK_STR(Line("#define Q(a) a##1 a N##a\n#define N 3\nQ(N)\n"), "N1 3 NN");

	// つながって、別の意味にならないようにする 
	CHECK_STR(Line("#define N -1\n#define P +\n#define I(x) x\n-N +P I(a)I(b) a+++b .I(5) 1.I(e)\n"), "- -1 + + a b a++ +b . 5 1.I(e)");

	CHECK_STR(Run("__LINE__ __FILE__\n__DATE__ __TIME__ __STDC__ __FXCC__ __HUZCC__ __VERSION__\n"),
		"1 \"t.c\"\n\"Dec 27 2026\" \"01:02:03\" 1 1 1 \"9.9\"\n");

	// 定義 
	CHECK_STR(Run("#define A 1 + 2\n#define A 1  +  2 // c\n#define A 1+2\nA\n#undef A\nA\n#undef A\n"), "1+2\n\nA\n3:W macro redefined (A)\n");
	CHECK_STR(Run("#define A(x) #y\n"), "1:E # operator should be followed by a macro argument name (A)\n");
	CHECK_STR(Run("#define H # x\nH\n"), "# x\n");
	CHECK_STR(Run("#define A(x) x##\n#define B ## x\n"), "1:E ## operator needs two operands (A)\n2:E ## operator needs two operands (B)\n");
	CHECK_STR(Run("#define\n#define 3\n#define defined 1\n#define A(\n#define B(x\n#define C(x,x)\n#define D(1)\n#define E(x,)\n#undef\n"),
		"1:E illegal macro name\n2:E illegal macro name\n3:E illegal macro name\n4:E illegal macro parameter (A)\n5:E illegal macro parameter (B)\n"
		"6:E illegal macro parameter (C)\n7:E illegal macro parameter (D)\n8:E illegal macro parameter (E)\n9:E illegal macro name\n");
	std::string deep = "#define a0 x x x x x x x x x x\n";
	for (int i = 1; i < 9; i++) {
		std::string b = " a" + std::to_string(i - 1);
		deep += "#define a" + std::to_string(i) + b + b + b + b + b + b + b + b + b + b + "\n";
	}
	CHECK_STR(Run(deep + "a8\n").substr(0, 34), "10:E macro expansion too long (a0)");
}
//--------------------------------------------------------------------------------------------------
// TestCondition
// Desc		: #if など
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestCondition(void)
{
	static const struct {
		const char	*cond;
		bool		result;
	} Table[] = {
		{ "1", true },				{ "0", false },				{ "1+2*3==7", true },		{ "(1<<4)==16 && 7/2==3 && 7%4==3", true },
		{ "-1<0 && ~0==-1 && !0", true },						{ "-7/2==-3 && -7%3==-1 && -8>>1==-4", true },
		{ "'a'==97 && '\\n'==10 && '\\x41'==65 && '\\101'==65 && 'ab'==0x6162", true },
		{ "'\\xFF'==-1", true },	{ "'\xE8\xA1\xA8'==0x955C", true },
		{ "0x10==16 && 010==8 && 10L==10 && 10u==10 && 0x10UL==16", true },
		{ "(1?2:3)==2 && (0?2:3)==3", true },					{ "UNDEF", false },			{ "UNDEF==0", true },
		{ "-1 > 0u", true },		{ "0x80000000 > 0", true },	{ "-1 > 0", false },		{ "0xFFFFFFFF == -1", true },
		{ "1 || 1/0", true },		{ "0 && 1/0", false },		{ "1 ? 1 : 1/0", true },	{ "0x80000000/-1 == 0", true },
		{ "defined X && defined(X) && !defined(Y)", true },		{ "F(V)==6", true },		{ "V == 3 /* c */ // d", true },
		{ "1 | 2 == 2", true },		{ "(6&3)==2 && (6|1)==7 && (6^3)==5", true },			{ "5 > 4 > 0", true },
	};
	const std::string pre = "#define X\n#define V 3\n#define F(x) ((x)*2)\n";
	for (size_t i = 0; i < sizeof(Table) / sizeof(Table[0]); i++) {
		std::string name = std::string(Table[i].cond) + "=";
		CHECK_STR(name + Line(pre + "#if " + Table[i].cond + "\nyes\n#else\nno\n#endif\n"), name + (Table[i].result ? "yes" : "no"));
	}
	static const char *const Bad[] = {
		"", "1 2", "(1", "1 +", "\"a\"", "1 ? 2", "''", "1x", "08", "1.5", "0x", "X", ")", "= 1", "1,2",
	};
	for (size_t i = 0; i < sizeof(Bad) / sizeof(Bad[0]); i++) {
		std::string text = Run(pre + "#if " + Bad[i] + "\n#foo\n#elif 1/0\n#endif\n");
		CHECK_STR(std::string(Bad[i]) + "=" + text.substr(0, 4), std::string(Bad[i]) + "=" + "4:E ");
	}
	CHECK_STR(Run("#if 1/0\n#endif\n"), "1:E division by zero in #if\n");
	CHECK_STR(Run("#if 99999999999\n#endif\n"), "1:E integer constant too large\n");
	CHECK_STR(Run("#if defined\n#endif\n#if defined(1)\n#endif\n#if defined(X\n#endif\n"),
		"1:E illegal defined in #if\n3:E illegal defined in #if\n5:E illegal defined in #if\n");
	CHECK_STR(Run("#if " + std::string(300, '(') + "1" + std::string(300, ')') + "\n#endif\n"), "1:E expression too long\n");

	CHECK_STR(Run("#if 0\na\n#elif 0\nb\n#elif 2\nc\n#elif 1/0\nd\n#else x\ne\n#endif x\n"), "c\n");
	CHECK_STR(Run("#if 0\n#error x\n#foo\n#include \"nofile.h\"\n#if 1\nit's\n#else\n\"abc\n#endif\n#elif 1\nok\n#endif\n"), "ok\n");
	CHECK_STR(Run("#ifdef A\n#ifndef B\n1\n#else\n2\n#endif\n#else\n3\n#endif\n#ifndef A\n4\n#endif\n"), "3\n\n\n4\n");
	CHECK_STR(Run("#endif\n#else\n#elif 1\n"), "1:E misplaced #endif\n2:E misplaced #else\n3:E misplaced #elif\n");
	CHECK_STR(Run("#if 1\n#else\n#else\n#elif 1\n#endif\n"), "3:E misplaced #else\n4:E misplaced #elif\n");
	CHECK_STR(Run("a\n#if 1\n#ifdef X\n"), "2:E missing #endif\n3:E missing #endif\n");
	CHECK_STR(Run("#ifdef\n#endif\n"), "1:E illegal macro name\n");
}
//--------------------------------------------------------------------------------------------------
// TestDirective
// Desc		: #include、#line、#pragma、#asm など
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestDirective(void)
{
	CHECK_STR(Run("#include \"a.h\"\n#include <a.h>\n#include \"z.h\"\n"), "int a;\nint inc_a;\nint z = 1; char *f = \"inc/z.h\";\n");
	CHECK_STR(Run("#include \"sub/b.h\"\nx\n", true), "# 1 \"t.c\"\n# 1 \"sub/c.h\"\nint c;\n# 2 \"sub/b.h\"\nint b;\n# 2 \"t.c\"\nx\n");
	CHECK_STR(Run("#include \"nonl.h\"\nx\n"), "int n;\nx\n");
	CHECK_STR(Run("#define H \"a.h\"\n#define G <z.h>\n#include H\n#include G // c\n").substr(0, 13), "int a;\nint z ");
	CHECK_STR(Run("#include \"guard.h\"\n#include \"guard.h\"\n"), "int g;\n");
	CHECK_STR(Run("#include \"none.h\"\n#include foo\n#include\n#include <a.h\n"),
		"1:E can't find include file (none.h)\n2:E bad include syntax\n3:E bad include syntax\n4:E bad include syntax\n");
	CHECK_STR(Run("#include \"self.h\"\n"), "1:E include nesting too deep (self.h)\n");
	CHECK_STR(Run("#include \"if.h\"\n"), "1:E missing #endif\n");

	CHECK_STR(Run("#line 100\n__LINE__\n#line 200 \"z.c\"\n__LINE__ __FILE__\n# 5 \"k.c\"\n__LINE__ __FILE__\n", true),
		"# 100 \"t.c\"\n100\n# 200 \"z.c\"\n200 \"z.c\"\n# 5 \"k.c\"\n5 \"k.c\"\n");
	CHECK_STR(Run("#line\n"), "1:E illegal #line\n");
	CHECK_STR(Run("#line 5 abc\n"), "1:E illegal #line\n");
	CHECK_STR(Run("#error a \"b\" c\n#foo\n"), "1:E #error a \"b\" c\n");
	CHECK_STR(Run("#warning x\na\n"), "a\n1:W #warning x\n");
	CHECK_STR(Run("#foo\n"), "1:E unknown directive (foo)\n");
	CHECK_STR(Run("  #  define A 1\n#\n# /* x */\n/* c */ #define B 2\nA B\n"), "1 2\n");
	CHECK_STR(Run("#define P 3\n#pragma foo P  bar /* c */ x\n#pragma\ny\n"), "#pragma foo 3 bar x\n#pragma\ny\n");

	// #asm 
	CHECK_STR(Run("#define A 3\nint a;\n#asm\nl:\tmov\t#A,rg0 ; it's A\n# comment A\n#ifdef A\n\tdb\t\"A\",'x' // c\n#else\n\tnop\n#endif\n\tadd \\\n  #1,rg0\n#endasm\nA;\n"),
		"int a;\n#asm\nl:\tmov\t#3,rg0 ; it's A\n\n\n\tdb\t\"A\",'x'\n\n\n\n\tadd   #1,rg0\n\n#endasm\n3;\n");
	CHECK_STR(Run("#define F(x) x\n#asm\n F\n (1)\n#endasm\n"), "#asm\n F\n (1)\n#endasm\n");
	CHECK_STR(Run("a\n#asm\n nop\n"), "2:E missing #endasm\n");
	CHECK_STR(Run("#include \"asm.h\"\nx\n"), "1:E missing #endasm\n");
	CHECK_STR(Run("#endasm\n#asm\n#asm\n#endasm\n"), "1:E misplaced #endasm\n3:E misplaced #asm\n");
}
//--------------------------------------------------------------------------------------------------
// TestOption
// Desc		: -D と -U
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestOption(void)
{
	static const CPDEFINE Defines[] = {
		{ false, "A" }, { false, "B=5" }, { false, "C=" }, { false, "D=1+2" }, { false, "F(x)=[x]" }, { true, "A" }, { false, "S=\"a b\"" }, { true, "__FXCC__" },
	};
	Preprocessor p;
	CPCONFIG c;
	std::string name = "t.c";
	std::string out;
	initConfig(&c);
	c.noMarker = true;
	c.defines.assign(Defines, Defines + sizeof(Defines) / sizeof(Defines[0]));
	std::string source = "A B C D F(3) S __FXCC__\n";
	CHECK(p.run(&name, &source, &c, &out));
	CHECK_STR(out, "A 5  1+2 [3] \"a b\" __FXCC__\n");
	CPDEFINE bad = { false, "1=2" };
	c.defines.push_back(bad);
	CHECK(!p.run(&name, &source, &c, &out));
	CHECK((p.errors()->size() == 1) && (p.errors()->at(0).file == "command line"));
}
//--------------------------------------------------------------------------------------------------
// TestBroken
// Desc		: 壊れた入力で、落ちないこと
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestBroken(void)
{
	static const char *const Words[] = {
		"#if 1\n", "#if 0\n", "#ifdef A\n", "#else\n", "#elif 1\n", "#endif\n", "#define A B(\n", "#define B(x) x A\n", "#define C(x,y) x##y #x\n", "#undef A\n",
		"A", "B", "C", "(", ")", ",", "\n", "\"", "'", "/*", "*/", "//", "\\\n", "#", "##", "#asm\n", "#endasm\n", "#include \"self.h\"\n", "#include \"a.h\"\n",
		"#line 5\n", "x", "1", "\xE8\xA1", "\\", "#pragma A B(\n", "__LINE__", "defined", "#if defined(\n", "#error\n", "#if 1?\n", ";", "\x80", "\x1A",
	};
	u32 seed = 1;
	for (int n = 0; n < 30000; n++) {
		std::string src;
		for (int i = 0; i < 24; i++) {
			seed = seed * 1103515245u + 12345u;
			src += std::string(Words[(seed >> 16) % (sizeof(Words) / sizeof(Words[0]))]) + (((seed >> 8) & 1) ? " " : "");
		}
		Run(src, (n & 1) != 0);
	}
	CHECK(true);
}

int main()
{
	TestText();
	TestMacro();
	TestCondition();
	TestDirective();
	TestOption();
	TestBroken();
	printf("%d checks, %d failed\n", gCount, gFail);
	return ((gFail == 0) ? 0 : 1);
}
