//--------------------------------------------------------------------------------------------------
// File		: test_lbrun.cpp
// Desc		: huzlib の実行のテスト。一時フォルダーに .o を作って、run() で .A を作らせる
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string.h>
#include <chrono>
#include <filesystem>
#include "lb/lbrun.h"
#include "lib/hufile/hulib.h"

using namespace c62dev::hufile;
using namespace c62dev::lb;
namespace fs = std::filesystem;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_STR(a, b)	do { gCount++; std::string _a = (a), _b = (b); if (_a != _b) { gFail++; printf("FAIL %s:%d: %s\n  %s\n  %s\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } } while (0)

//--------------------------------------------------------------------------------------------------
// WriteObj
// Desc		: 公開シンボルが1つの .o を書く
// Param	: パス
//			: 公開シンボルの名前
//			: cseg の大きさ
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void WriteObj(const char *path, const char *symbol, u32 size)
{
	HUFILE f;
	init(&f, HUKIND_OBJ);
	HUSEGMENT s;
	s.name = "cseg";
	s.flags = HUSEG_FLAG_TEXT;
	s.address = 0;
	s.kind = HUSEG_KIND_MAKE(1);
	s.extra = 0;
	s.size = size;
	s.data.assign(size, 0);
	f.segments.push_back(s);
	HUSYMBOL p = { symbol, HUSYM_OBJ_MAKE(1, 0) };
	f.publics.push_back(p);
	std::vector<u8> bin;
	std::string err;
	CHECK(save(&f, &bin, &err));
	FILE *fp = fopen(path, "wb");
	CHECK(fp != nullptr);
	if (fp != nullptr) {
		fwrite(bin.data(), 1, bin.size(), fp);
		fclose(fp);
	}
}
//--------------------------------------------------------------------------------------------------
// WriteText
// Desc		: 文字列をファイルに書く
// Param	: パス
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
// Desc		: ファイルの中身を、改行を / に変えて読む
// Param	: パス
// Return	: 中身
//--------------------------------------------------------------------------------------------------
static std::string ReadText(const char *path)
{
	std::string s;
	FILE *fp = fopen(path, "rb");
	if (fp != nullptr) {
		int c;
		while ((c = fgetc(fp)) != EOF) {
			if (c != '\r') {
				s.push_back((c == '\n') ? '/' : (char)c);
			}
		}
		fclose(fp);
	}
	return (s);
}
//--------------------------------------------------------------------------------------------------
// Run
// Desc		: 実行する
// Param	: コマンドライン（空白で区切る）
// Return	: 「戻り値:通常の出力|エラーの出力」。改行は / にする
//--------------------------------------------------------------------------------------------------
static std::string Run(const char *line)
{
	std::vector<std::string> args;
	std::string cur;
	for (const char *p = line; ; p++) {
		if ((*p != ' ') && (*p != 0)) {
			cur.push_back(*p);
			continue;
		}
		if (!cur.empty()) {
			args.push_back(cur);
			cur.clear();
		}
		if (*p == 0) {
			break;
		}
	}
	FILE *out = fopen("out.txt", "wb");
	FILE *err = fopen("err.txt", "wb");
	int r = -1;
	if ((out != nullptr) && (err != nullptr)) {
		r = run(&args, out, err);
	}
	if (out != nullptr) { fclose(out); }
	if (err != nullptr) { fclose(err); }
	return (std::to_string(r) + ":" + ReadText("out.txt") + "|" + ReadText("err.txt"));
}
//--------------------------------------------------------------------------------------------------
// testUpdate
// Desc		: 登録、更新、一覧
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testUpdate(void)
{
	WriteObj("a.o", "fa", 4);
	WriteObj("b.o", "fb", 8);
	WriteObj("c.o", "fc", 12);
	CHECK_STR(Run("-v l.a a.o b.o"), "0:update a.o/update b.o/|");
	CHECK_STR(Run("-t l.a"), "0:a.o/b.o/|");
	// 書いたものが先頭に来る。拡張子は補う 
	CHECK_STR(Run("l c b"), "0:|");
	CHECK_STR(Run("l"), "0:c.o/b.o/a.o/|");
	CHECK_STR(Run("-p l.a"), "0:fc/fb/fa/|");
	// 同じ名前を2つ書いたら、1つにする 
	fs::create_directory("s");
	WriteObj("s/a.o", "fa2", 4);
	CHECK_STR(Run("l.a a.o s/a.o"), "0:|");
	CHECK_STR(Run("-tp l.a"), "0:fa2/fc/fb/|");
	CHECK_STR(Run("-t l.a l.a"), "0:==> l.a <==/a.o/c.o/b.o/==> l.a <==/a.o/c.o/b.o/|");
	// 読めないものがあれば、変えない 
	WriteText("bad.o", "hello");
	CHECK_STR(Run("l.a b.o none.o"), "1:|huzlib: cannot open none.o/");
	CHECK_STR(Run("l.a b.o bad.o"), "1:|huzlib: bad.o is not object file./");
	CHECK_STR(Run("l.a"), "0:a.o/c.o/b.o/|");
	CHECK_STR(Run("new.a bad.o"), "1:|huzlib: bad.o is not object file./");
	CHECK(!fs::exists("new.a"));
	// 名前の長さは31文字まで 
	fs::copy_file("a.o", "a23456789012345678901234567_9.o");
	fs::copy_file("a.o", "a234567890123456789012345678_0.o");
	CHECK_STR(Run("n.a a23456789012345678901234567_9.o"), "0:|");
	CHECK_STR(Run("n.a a234567890123456789012345678_0.o"), "1:|huzlib: a234567890123456789012345678_0.o: name is too long./");
}
//--------------------------------------------------------------------------------------------------
// testNewer
// Desc		: -u。ファイルの日時で比べる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testNewer(void)
{
	CHECK_STR(Run("u.a b.o a.o"), "0:|");
	CHECK_STR(Run("-vu u.a a.o c.o"), "0:a.o is same or older./update c.o/|");
	CHECK_STR(Run("u.a"), "0:c.o/b.o/a.o/|");
	fs::last_write_time("a.o", fs::last_write_time("a.o") + std::chrono::seconds(10));
	CHECK_STR(Run("-vu u.a a.o"), "0:update a.o/|");
	CHECK_STR(Run("u.a"), "0:a.o/c.o/b.o/|");
	fs::last_write_time("a.o", fs::last_write_time("a.o") - std::chrono::seconds(20));
	CHECK_STR(Run("-vu u.a a.o"), "0:a.o is same or older./|");
	CHECK_STR(Run("-v u.a a.o"), "0:update a.o/|");
}
//--------------------------------------------------------------------------------------------------
// testDelete
// Desc		: 削除、移動
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testDelete(void)
{
	CHECK_STR(Run("d.a a.o b.o c.o"), "0:|");
	CHECK_STR(Run("-vd d.a b"), "0:delete b.o/|");
	CHECK_STR(Run("d.a"), "0:a.o/c.o/|");
	CHECK_STR(Run("-d d.a a.o b.o"), "1:|huzlib: cannot open b.o/");
	CHECK_STR(Run("-d d.a a.o c.o"), "1:|huzlib: d.a: cannot delete all contents./");
	CHECK_STR(Run("d.a"), "0:a.o/c.o/|");
	CHECK_STR(Run("-d d.a a.o"), "0:|");
	CHECK_STR(Run("-d d.a c.o"), "1:|huzlib: d.a has only 1 object file./");
	fs::copy_file("a.o", "m.o");
	CHECK_STR(Run("-vm d.a m.o"), "0:update m.o/delete m.o/|");
	CHECK(!fs::exists("m.o"));
	CHECK_STR(Run("-m d.a none.o"), "1:|huzlib: cannot open none.o/");
}
//--------------------------------------------------------------------------------------------------
// testExtract
// Desc		: 取り出し
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testExtract(void)
{
	CHECK_STR(Run("x.a a.o b.o c.o"), "0:|");
	std::string a = ReadText("a.o");
	fs::remove("a.o");
	fs::remove("b.o");
	fs::remove("c.o");
	CHECK_STR(Run("-vx x.a z.o c.o a.o"), "1:extract a.o/extract c.o/|huzlib: cannot open z.o/");
	CHECK_STR(ReadText("a.o"), a);
	CHECK(!fs::exists("b.o"));
	CHECK_STR(Run("-ve x.a"), "0:extract a.o/extract b.o/extract c.o/|");
	CHECK(fs::exists("b.o"));

	// 名前にフォルダーが入っているものは、取り出さない 
	std::vector<u8> bin;
	std::string err;
	HULIB lib;
	initLib(&lib);
	HULIBMEMBER m;
	memset(m.info, 0, sizeof(m.info));
	m.name = "../evil.o";
	FILE *fp = fopen("a.o", "rb");
	int c;
	while ((fp != nullptr) && ((c = fgetc(fp)) != EOF)) {
		m.data.push_back((u8)c);
	}
	if (fp != nullptr) { fclose(fp); }
	lib.members.push_back(m);
	CHECK(saveLib(&lib, &bin, &err));
	fp = fopen("e.a", "wb");
	if (fp != nullptr) {
		fwrite(bin.data(), 1, bin.size(), fp);
		fclose(fp);
	}
	CHECK_STR(Run("-e e.a"), "1:|huzlib: cannot open ../evil.o/");
	CHECK(!fs::exists("../evil.o"));
}
//--------------------------------------------------------------------------------------------------
// testCommand
// Desc		: コマンドライン
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void testCommand(void)
{
	WriteText("i.ind", "-v i.a\r\na.o\tb.o\r\nc.o");
	CHECK_STR(Run("@i.ind"), "0:update a.o/update b.o/update c.o/|");
	CHECK_STR(Run("@none.ind"), "1:|huzlib: cannot open none.ind/");
	CHECK_STR(Run("-z i.a"), "1:|huzlib: illegal switch -z/");
	CHECK_STR(Run("-x i.a"), "1:|huzlib: too few arguments./");
	CHECK_STR(Run("-d i.a"), "1:|huzlib: too few arguments./");
	CHECK_STR(Run("-t none.a"), "1:|huzlib: cannot open none.a/");
	WriteText("bad.a", "hello, world");
	CHECK_STR(Run("-t bad.a"), "1:|huzlib: bad.a is not library file./");
	CHECK_STR(Run("bad.a a.o"), "1:|huzlib: bad.a is not library file./");
	CHECK_STR(ReadText("bad.a"), "hello, world");
	CHECK_STR(Run("-Vt i.a").substr(0, 16), "0:HUZLIB Version");
	CHECK_STR(Run("").substr(0, 17), "1:|HUZLIB Version");
	CHECK_STR(Run("-v").substr(0, 17), "1:|HUZLIB Version");
	// 最後に書いたものが有効 
	CHECK_STR(Run("-vxd i.a a.o"), "0:delete a.o/|");
}

int main(void)
{
	std::error_code ec;
	fs::path base = fs::temp_directory_path() / ("c62dev_lb_" + std::to_string((unsigned long long)std::chrono::steady_clock::now().time_since_epoch().count()));
	fs::path start = fs::current_path();
	fs::create_directories(base / "w");
	fs::current_path(base / "w");
	testUpdate();
	testNewer();
	testDelete();
	testExtract();
	testCommand();
	fs::current_path(start);
	fs::remove_all(base, ec);
	printf("%d checks, %d failed\n", gCount, gFail);
	return ((gFail != 0) ? 1 : 0);
}
