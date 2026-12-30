//--------------------------------------------------------------------------------------------------
// File		: test_ccrun.cpp
// Desc		: huzcc（コンパイラドライバ）のテスト。今のフォルダーに、t_cc_ で始まるファイルを作る
//
// ほかのツールに渡すものの期待する値は、実物の fxcc 1.05 が渡していたもの
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include "cc/ccrun.h"
#include "lib/toolhome/toolhome.h"
#ifdef _WIN32
#include <direct.h>
#define	MAKE_DIR(path)		_mkdir(path)
#define	REMOVE_DIR(path)	_rmdir(path)
#else
#include <sys/stat.h>
#include <unistd.h>
#define	MAKE_DIR(path)		mkdir(path, 0755)
#define	REMOVE_DIR(path)	rmdir(path)
#endif

using namespace c62dev;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_STR(a, b)	do { gCount++; std::string _a = (a), _b = (b); if (_a != _b) { gFail++; printf("FAIL %s:%d: %s\n  %s\n  %s\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } } while (0)

//--------------------------------------------------------------------------------------------------
// WriteText
// Desc		: 文字列をファイルに書く
// Param	: 場所
//			: 文字列
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void WriteText(const char *path, const char *text)
{
	FILE *fp = fopen(path, "wb");
	CHECK(fp != nullptr);
	if (fp != nullptr) {
		fputs(text, fp);
		fclose(fp);
	}
}
//--------------------------------------------------------------------------------------------------
// ReadText
// Desc		: ファイルを読む
// Param	: 場所
// Return	: 中身。なければ (none)
//--------------------------------------------------------------------------------------------------
static std::string ReadText(const char *path)
{
	FILE *fp = fopen(path, "rb");
	if (fp == nullptr) {
		return ("(none)");
	}
	std::string text;
	char buf[1024];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		text.append(buf, n);
	}
	fclose(fp);
	return (text);
}
//--------------------------------------------------------------------------------------------------
// Exists
// Desc		: ファイルがあるか。あれば消す
// Param	: 場所
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool Exists(const char *path)
{
	return (remove(path) == 0);
}
//--------------------------------------------------------------------------------------------------
// SetEnv
// Desc		: 環境変数を決める
// Param	: 名前
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void SetEnv(const char *name, const char *value)
{
#ifdef _WIN32
	_putenv_s(name, value);
#else
	setenv(name, value, 1);
#endif
}
//--------------------------------------------------------------------------------------------------
// Run
// Desc		: 実行する
// Param	: 引数。縦棒で区切る
// Return	: 終了コードと、標準出力と、標準エラー出力。途中のファイルの番号は、消してある
//--------------------------------------------------------------------------------------------------
static std::string Run(const std::string &line)
{
	std::vector<std::string> args;
	size_t top = 0;
	while (top < line.size()) {
		size_t end = line.find('|', top);
		end = (end == std::string::npos) ? line.size() : end;
		args.push_back(line.substr(top, end - top));
		top = end + 1;
	}
	FILE *out = fopen("t_cc_out.txt", "wb");
	FILE *err = fopen("t_cc_err.txt", "wb");
	int code = cc::run(&args, out, err);
	fclose(out);
	fclose(err);
	std::string text = std::to_string(code) + "\n" + ReadText("t_cc_out.txt") + ReadText("t_cc_err.txt");
	for (size_t i = text.find("./huzcc"); i != std::string::npos; i = text.find("./huzcc", i + 1)) {
		size_t end = text.find('_', i);
		text.erase(i, end - i + 1);
		text.insert(i, "$");
	}
	return (text);
}
//--------------------------------------------------------------------------------------------------
// TestSteps
// Desc		: ほかのツールに渡すもの
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestSteps(void)
{
	CHECK_STR(Run("-v|-w|t_cc_a.c"), "0\nhuzcp t_cc_a.c $t_cc_a.p\nhuzc -w $t_cc_a.p $t_cc_a.s\nhuzas -u -z -o t_cc_a.o $t_cc_a.s\nhuzlk -o a.ex t_cc_a.o\n");
	CHECK(Exists("a.ex"));
	CHECK(Exists("t_cc_a.o"));
	CHECK_STR(Run("-v|-c|-O2|-q|-W3|-DA=1|-UB|-Iinc|-I|inc2|t_cc_a.c"),
		"0\nhuzcp -DA=1 -UB -Iinc -Iinc2 t_cc_a.c $t_cc_a.p\nhuzc -O -q -W3 $t_cc_a.p $t_cc_a.s\nhuzas -u -z -o t_cc_a.o $t_cc_a.s\n");
	CHECK_STR(Run("-v|t_cc_b.s|t_cc_a.o|-lt_cc_lib|-ASx|-X|9000|-ot_cc_x"), "1\nhuzas x -u -z -o t_cc_b.o t_cc_b.s\nhuzas: too many files (t_cc_b.s)\n");
	CHECK_STR(Run("-v|t_cc_b.s|t_cc_a.o|-AS-x  -e|-LK-I -v|-X|9000|-ot_cc_x"),
		"0\nsegment          start    end      length  \ncseg             00009000 00009007 00000008\nhuzas -x -e -u -z -o t_cc_b.o t_cc_b.s\nhuzlk -I -v -p cseg,9000 -o t_cc_x.ex t_cc_b.o t_cc_a.o\n");
	CHECK(Exists("t_cc_x.ex"));
	CHECK(Exists("t_cc_b.o"));
	CHECK(Exists("t_cc_a.o"));
}
//--------------------------------------------------------------------------------------------------
// TestGoals
// Desc		: どこまで作るか
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestGoals(void)
{
	const std::string code = "#\n	file	\"t_cc_a.c\"\n#\n	globl	main\n	seg	cseg\nmain:\n# line 1\n	mov	#$1,rg0\n	rts	\n";
	CHECK_STR(Run("-e|t_cc_a.c"), "0\n" + code);
	CHECK_STR(Run("-E|t_cc_a.c"), "0\n# 1 \"t_cc_a.c\"\nint main(void) { return 1; }\n");
	CHECK_STR(Run("-S|t_cc_a.c"), "0\n");
	CHECK_STR(ReadText("t_cc_a.s"), code);
	CHECK(Exists("t_cc_a.s"));
	CHECK_STR(Run("-St_cc_y.s|t_cc_a.c") + Run("-P|t_cc_a.c") + Run("-ct_cc_y.o|t_cc_a.c") + Run("-c|-o|t_cc_z.o|t_cc_a.c"), "0\n0\n0\n0\n");
	CHECK(Exists("t_cc_y.s"));
	CHECK(Exists("t_cc_a.p"));
	CHECK(Exists("t_cc_y.o"));
	CHECK(Exists("t_cc_z.o"));
	WriteText("t_cc_opt.txt", "-c \"t_cc_a.c\"\r\n-DA=\"1 2\" @t_cc_opt2.txt\r\n\x1A");
	WriteText("t_cc_opt2.txt", "-o t_cc_z.o");
	CHECK_STR(Run("@t_cc_opt.txt"), "0\n");
	CHECK(Exists("t_cc_z.o"));
}
//--------------------------------------------------------------------------------------------------
// TestLibrary
// Desc		: -l で、VLIB のフォルダーから探す
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestLibrary(void)
{
	SetEnv("VLIB", "nofolder;.");
	CHECK_STR(Run("-w|t_cc_a.c|-lt_cc_none"), "1\nhuzcc: library not found (t_cc_none.a)\n");
	WriteText("t_cc_lib.a", "x");
	// 見つかって、huzlk まで渡る（中身は、正しくない） 
	CHECK(Run("-v|t_cc_a.c|-lt_cc_lib").find("huzlk -o a.ex t_cc_a.o ./t_cc_lib.a\n") != std::string::npos);
	remove("t_cc_lib.a");
	remove("t_cc_a.o");
}
//--------------------------------------------------------------------------------------------------
// TestStartup
// Desc		: 起動コードを忘れたときの警告。リンクするときだけ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestStartup(void)
{
	const std::string warning = "huzcc: warning: no startup code before t_cc_a.c (write _startup.o and _stack.o first)\n";
	CHECK_STR(Run("t_cc_a.c"), "0\n" + warning);
	CHECK_STR(Run("t_cc_a.c|t_cc_b.s"), "0\n" + warning);
	CHECK_STR(Run("-w|t_cc_a.c"), "0\n");
	CHECK_STR(Run("-c|t_cc_a.c"), "0\n");
	CHECK_STR(Run("t_cc_b.s|t_cc_a.c"), "0\n");
	CHECK_STR(Run("t_cc_b.o|t_cc_a.c"), "0\n");
	WriteText("t_cc_opt.txt", "t_cc_b.o");
	CHECK_STR(Run("-LK@t_cc_opt.txt|t_cc_a.c") + Run("-LKt_cc_b.o|t_cc_a.c"), "0\n0\n");
	CHECK(Exists("a.ex"));
	CHECK(Exists("t_cc_a.o"));
	CHECK(Exists("t_cc_b.o"));
}
//--------------------------------------------------------------------------------------------------
// TestHome
// Desc		: 配ったフォルダーの include と lib を使う
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestHome(void)
{
	MAKE_DIR("t_cc_home");
	MAKE_DIR("t_cc_home/include");
	MAKE_DIR("t_cc_home/lib");
	toolhome::set("t_cc_home");
	WriteText("t_cc_home/include/t_cc_h.h", "#define VALUE 5\n");
	WriteText("t_cc_e.c", "#include <t_cc_h.h>\nint main(void) { return VALUE; }\n");
	CHECK(Run("-E|t_cc_e.c").find("return 5;") != std::string::npos);

	// 起動コードが lib にないか、そろっていないとき 
	const std::string warning = "huzcc: warning: no startup code before t_cc_a.c (write _startup.o and _stack.o first)\n";
	CHECK_STR(Run("t_cc_a.c"), "0\n" + warning);
	CHECK_STR(Run("-c|-ot_cc_home/lib/_startup.o|t_cc_b.s"), "0\n");
	CHECK_STR(Run("t_cc_a.c"), "0\n" + warning);
	WriteText("t_cc_f.c", "int stack;\n");
	CHECK_STR(Run("-c|-ot_cc_home/lib/_stack.o|t_cc_f.c"), "0\n");

	// 付ける 
	const std::string start = "huzlk -o a.ex t_cc_home/lib/_startup.o ";
	const std::string both = start + "t_cc_home/lib/_stack.o ";
	CHECK(Run("-v|t_cc_a.c").find(both + "t_cc_a.o\n") != std::string::npos);
	CHECK(Run("-v|-w|t_cc_a.c").find(both + "t_cc_a.o\n") != std::string::npos);
	CHECK(Run("-v|-c|t_cc_a.c").find("_startup.o") == std::string::npos);

	// 自分で書いたときは、付けない。スタックだけなら、起動コードだけを付ける 
	CHECK_STR(Run("-c|t_cc_b.s"), "0\n");
	CHECK(Run("-v|t_cc_b.o|t_cc_a.c").find("huzlk -o a.ex t_cc_b.o t_cc_a.o\n") != std::string::npos);
	CHECK(Run("-v|-LKt_cc_b.o|t_cc_a.c").find("_startup.o") == std::string::npos);
	CHECK(Run("-v|t_cc_a.c|t_cc_home/lib/_stack.o").find(start + "t_cc_a.o t_cc_home/lib/_stack.o\n") != std::string::npos);
	CHECK(Run("-v|t_cc_a.c|t_cc_home/lib/_startup.o").find(warning) != std::string::npos);

	// ライブラリは、VLIB が先 
	WriteText("t_cc_home/lib/t_cc_lib.a", "x");
	CHECK(Run("-v|t_cc_b.o|t_cc_a.c|-lt_cc_lib").find("t_cc_a.o t_cc_home/lib/t_cc_lib.a\n") != std::string::npos);
	WriteText("t_cc_lib.a", "x");
	CHECK(Run("-v|t_cc_b.o|t_cc_a.c|-lt_cc_lib").find("t_cc_a.o ./t_cc_lib.a\n") != std::string::npos);

	toolhome::set(nullptr);
	static const char *const Files[] = { "t_cc_lib.a", "a.ex", "t_cc_a.o", "t_cc_b.o", "t_cc_home/lib/t_cc_lib.a", "t_cc_home/lib/_startup.o",
		"t_cc_home/lib/_stack.o", "t_cc_home/include/t_cc_h.h" };
	for (size_t i = 0; i < sizeof(Files) / sizeof(Files[0]); i++) {
		CHECK(Exists(Files[i]));
	}
	REMOVE_DIR("t_cc_home/lib");
	REMOVE_DIR("t_cc_home/include");
	REMOVE_DIR("t_cc_home");
}
//--------------------------------------------------------------------------------------------------
// TestErrors
// Desc		: 間違った使い方と、ソースの間違い
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestErrors(void)
{
	CHECK_STR(Run("t_cc_a.x"), "1\nhuzcc: illegal file name (t_cc_a.x)\n");
	CHECK_STR(Run("t_cc_a.c|-C"), "1\nhuzcc: option not supported (-C)\n");
	CHECK_STR(Run("t_cc_a.c|-o"), "1\nhuzcc: option needs a value (-o)\n");
	CHECK_STR(Run("-O"), "1\nhuzcc: no source file\n");
	CHECK_STR(Run("@t_cc_none.txt"), "1\nhuzcc: file not found (t_cc_none.txt)\n");
	WriteText("t_cc_opt.txt", "@t_cc_opt.txt");
	CHECK_STR(Run("@t_cc_opt.txt"), "1\nhuzcc: too many nested files (t_cc_opt.txt)\n");
	CHECK_STR(Run("-c|-o|x.o|t_cc_a.c|t_cc_b.s"), "1\nhuzcc: one output file for two or more sources (x.o)\n");
	CHECK_STR(Run("-c|-g|t_cc_a.c"), "0\nhuzcc: warning: -g is not supported yet\n");
	CHECK(Exists("t_cc_a.o"));

	// エラーがあっても、残りのソースは調べる。.ex は作らない 
	WriteText("t_cc_e.c", "int f(void) { return x; }\n");
	WriteText("t_cc_f.c", "int g(void) { return y; }\n");
	CHECK_STR(Run("t_cc_e.c|t_cc_f.c"), "1\n\"t_cc_e.c\", line 1: error 4: undefined identifier (x)\n\"t_cc_f.c\", line 1: error 4: undefined identifier (y)\n");
	CHECK(!Exists("a.ex"));
	CHECK(!Exists("t_cc_e.o"));
	WriteText("t_cc_e.c", "void f(void) {\n#asm\n bogus\n#endasm\n}\n");
	CHECK_STR(Run("-c|t_cc_e.c"), "1\n\"$t_cc_e.s\", line 8: bad opecode error\n bogus\n1 fatal error(s)\nhuzcc: assembler error in the code made from t_cc_e.c (use -S to see it)\n");
	CHECK(!Exists("t_cc_e.o"));
}

int main()
{
	SetEnv("TEMP", ".");
	SetEnv("VINCLUDE", "");
	WriteText("t_cc_a.c", "int main(void) { return 1; }\n");
	WriteText("t_cc_b.s", "\tseg\tcseg\n\tglobl\tb\nb:\n\tjal\tmain\n");
	TestSteps();
	TestGoals();
	TestLibrary();
	TestStartup();
	TestHome();
	TestErrors();
	static const char *const Files[] = { "t_cc_a.c", "t_cc_b.s", "t_cc_e.c", "t_cc_f.c", "t_cc_opt.txt", "t_cc_opt2.txt", "t_cc_out.txt", "t_cc_err.txt" };
	for (size_t i = 0; i < sizeof(Files) / sizeof(Files[0]); i++) {
		remove(Files[i]);
	}
	printf("%d checks, %d failed\n", gCount, gFail);
	return ((gFail == 0) ? 0 : 1);
}
