//--------------------------------------------------------------------------------------------------
// File		: test_db.cpp
// Desc		: huzdb の、ボードへの命令とコマンドのテスト。通信路と ROM のモニタは、にせもの
//--------------------------------------------------------------------------------------------------
#include "db/command.h"
#include "db/disasm.h"
#include "db/sjis.h"
#include "db/symbol.h"
#include "db/target.h"
#include <stdio.h>
#include <string.h>
#include <cstddef>
#include <deque>
#include <map>
#include <string>
#include <vector>

using namespace c62dev::db;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define	CHECK_EQ(a, b)	do { gCount++; if ((u64)(a) != (u64)(b)) { gFail++; printf("FAIL %s:%d: %s == %s (0x%llX vs 0x%llX)\n", __FILE__, __LINE__, #a, #b, (unsigned long long)(a), (unsigned long long)(b)); } } while (0)

// ROM のモニタのまね。止まっている間だけ、命令を処理する。動いている間に命令が来たら、数える（あってはならない）
class FakeBoard : public ILink {
public:
	FakeBoard()
	{
		stopped = false;
		silent = false;
		closed = false;
		early = 0;
		breaks = 0;
		starts = 0;
		resets = 0;
		stopAfter = -1;
		stopStatus = 0;
		isReply = false;
		memset(ctx, 0, sizeof(ctx));
	}
	bool send(const u8 *data, u32 size) override
	{
		if (closed) {
			return (false);
		}
		if (!stopped && isReply) {
			reply.insert(reply.end(), data, data + size);
			return (true);
		}
		if (!stopped) {
			early++;
		}
		in.insert(in.end(), data, data + size);
		Process();
		return (true);
	}
	s32 recv(u8 *data, u32 size, u32) override
	{
		if (closed) {
			return (-1);
		}
		if (!stopped && (stopAfter >= 0) && (stopAfter-- == 0)) {
			Stop(stopStatus);
		}
		u32 n = 0;
		// 細切れに届くことがあるので、わざと3バイトまで 
		while ((n < size) && (n < 3) && !out.empty()) {
			data[n++] = out.front();
			out.pop_front();
		}
		return ((s32)n);
	}
	bool startProgram() override
	{
		// 実行の命令より先に知らせること
		if (stopped) {
			starts++;
		}
		return (!closed);
	}
	bool breakProgram() override
	{
		breaks++;
		if (!silent && !stopped) {
			Stop(0x01);
		}
		return (!closed);
	}
	bool resetBoard() override
	{
		resets++;
		stopped = false;
		in.clear();
		out.clear();
		return (!closed);
	}
	bool isConnected() const override
	{
		return (!closed);
	}
	// 動かしたときに通る番地。trap $1F が置いてあれば、そこで止まる
	std::deque<u32> path;
	u8 trapStatus = 0x07;

	bool isReply;				// 動いているプログラムが、リクエストの返事を待っている
	std::vector<u8> reply;

	// 動いているプログラムが、ホストへ送ってくるデータ
	void request(const std::vector<u8> &data)
	{
		out.insert(out.end(), data.begin(), data.end());
	}
	u32 word(u32 pos) const
	{
		return ((u32)ctx[pos] | ((u32)ctx[pos + 1] << 8) | ((u32)ctx[pos + 2] << 16) | ((u32)ctx[pos + 3] << 24));
	}

	std::map<u32, u8>	mem;
	std::vector<u32>	log;		// 受けた命令の番号
	u8		ctx[TARGET_CTX_SIZE];
	bool	stopped;
	bool	silent;			// ブレークに答えない
	bool	closed;
	int		early;
	int		breaks;
	int		starts;
	int		resets;
	int		stopAfter;		// recv をこの回数だけ呼んだら、自分で止まる
	u8		stopStatus;

private:
	void Stop(u8 status)
	{
		stopped = true;
		out.push_back(status);
	}
	u32 In(size_t pos) const
	{
		return ((u32)in[pos] | ((u32)in[pos + 1] << 8) | ((u32)in[pos + 2] << 16) | ((u32)in[pos + 3] << 24));
	}
	void Process()
	{
		while (stopped && (in.size() >= 3)) {
			CHECK((in[0] == 0x48) && (in[1] == 0x75));
			u32 cmd = in[2];
			size_t need = 3;
			if ((cmd == 7) || (cmd == 8)) {
				need = 11;
			}
			if (cmd == 6) {
				need = 3 + TARGET_CTX_SIZE;
			}
			if (in.size() < need) {
				return;
			}
			if (cmd == 8) {
				need += In(7);
				if (in.size() < need) {
					return;
				}
			}
			log.push_back(cmd);
			switch (cmd) {
			case 4:
				stopped = false;
				while (!stopped && !path.empty()) {
					u32 pc = path.front();
					path.pop_front();
					if ((mem[pc] == 0x1F) && (mem[pc + 1] == 0x60)) {
						u32 next = pc + 2;
						for (u32 i = 0; i < 4; i++) {
							ctx[0xA4 + i] = (u8)(next >> (i * 8));
						}
						Stop(trapStatus);
					}
				}
				break;
			case 5:
				out.insert(out.end(), ctx, ctx + sizeof(ctx));
				break;
			case 6:
				memcpy(ctx, in.data() + 3, sizeof(ctx));
				break;
			case 7:
				for (u32 i = 0; i < In(7); i++) {
					out.push_back(mem[In(3) + i]);
				}
				break;
			case 8:
				for (u32 i = 0; i < In(7); i++) {
					mem[In(3) + i] = in[11 + i];
				}
				break;
			case 0x41:
				break;
			default:
				CHECK(!"unknown command");
				break;
			}
			in.erase(in.begin(), in.begin() + (std::ptrdiff_t)need);
		}
	}

	std::vector<u8>	in;
	std::deque<u8>	out;
};

// コマンドを実行して、表示を返す
static std::string Run(FakeBoard *b, Target *t, const std::string &line, bool *failed = nullptr)
{
	(void)b;
	static Command *command = nullptr;
	static Target *last = nullptr;
	static FILE *fp = nullptr;
	if (t == nullptr) {
		// 後片付け
		delete command;
		if (fp != nullptr) {
			fclose(fp);
		}
		remove("test_db.out");
		return ("");
	}
	if (last != t) {
		delete command;
		if (fp != nullptr) {
			fclose(fp);
		}
		fp = fopen("test_db.out", "wb+");		// 表示を受けるファイル（main の最後に消す）
		command = new Command(t, fp);
		last = t;
	}
	long start = ftell(fp);
	command->execute(line);
	if (failed != nullptr) {
		*failed = command->failed();
	}
	long end = ftell(fp);
	std::string s((size_t)(end - start), '\0');
	fseek(fp, start, SEEK_SET);
	size_t n = fread(&s[0], 1, s.size(), fp);
	s.resize(n);
	fseek(fp, end, SEEK_SET);
	return (s);
}

static void testNumber(void)
{
	u32 v = 0;
	CHECK(parseNumber("6a", &v) && (v == 0x6A));
	CHECK(parseNumber("FFFFFFFF", &v) && (v == 0xFFFFFFFFu));
	CHECK(parseNumber("%1010", &v) && (v == 10));
	CHECK(parseNumber("\\72", &v) && (v == 072));
	CHECK(parseNumber("@5270", &v) && (v == 5270));
	const char *bad[] = { "", "%", "@", "\\", "g", "100000000", "%2", "\\8", "@1a", "-1", "0x10", "1 " };
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		CHECK(!parseNumber(bad[i], &v));
	}
}

static void testTarget(void)
{
	FakeBoard b;
	Target t(&b);

	// 動いているときは、先に止めてから命令を送る。止まっていれば、そのまま
	std::vector<u8> data;
	for (u32 i = 0; i < 100; i++) {
		b.mem[0x1000 + i] = (u8)(i + 1);
	}
	CHECK(t.readMemory(0x1000, 100, &data));
	CHECK_EQ(b.breaks, 1);
	CHECK_EQ(b.early, 0);
	CHECK((data.size() == 100) && (data[0] == 1) && (data[99] == 100));
	CHECK(t.readMemory(0x1000, 1, &data));
	CHECK_EQ(b.breaks, 1);

	// 大きな書き込みは分ける。端まで正しい
	std::vector<u8> big(0x10000 * 2 + 5);
	for (size_t i = 0; i < big.size(); i++) {
		big[i] = (u8)(i * 7 + (i >> 8));
	}
	b.log.clear();
	CHECK(t.writeMemory(0x20000, big.data(), (u32)big.size()));
	CHECK((b.log == std::vector<u32>{ 8, 5, 8, 5, 8, 5 }));
	bool same = true;
	for (size_t i = 0; i < big.size(); i++) {
		same = same && (b.mem[0x20000 + (u32)i] == big[i]);
	}
	CHECK(same);
	CHECK_EQ(b.mem.count(0x20000 + (u32)big.size()), 0);

	// 実行。PC と PSW だけを変えて、ドライバと同じ順に送る
	for (u32 i = 0; i < sizeof(b.ctx); i++) {
		b.ctx[i] = (u8)i;
	}
	b.log.clear();
	CHECK(t.run(0x8000));
	CHECK((b.log == std::vector<u32>{ 5, 0x41, 6, 4 }));
	CHECK_EQ(b.word(0xA4), 0x8000);
	CHECK_EQ(b.word(0x90), 0x1000);
	CHECK_EQ(b.word(0x8C), 0x8F8E8D8Cu);
	CHECK_EQ(b.word(0x94), 0x97969594u);
	CHECK(!t.isStopped());

	// 自分で止まる
	u32 status = 0;
	CHECK(t.waitStop(1, &status) && (status == 0));
	b.stopAfter = 0;
	b.stopStatus = 0x09;
	CHECK(t.waitStop(1, &status));
	CHECK_EQ(status, 0x09);
	CHECK(t.isStopped());
	TARGETREGS regs;
	CHECK(t.readRegs(&regs));
	CHECK_EQ(regs.r[1], 0x07060504);
	CHECK_EQ(regs.pc, 0x8000);

	// リセットのあとは、動いている
	CHECK(t.reset());
	CHECK(!t.isStopped());

	// 答えがない、切れた
	b.silent = true;
	CHECK(!t.stop());
	CHECK(!t.error().empty());
	b.closed = true;
	CHECK(!t.readMemory(0, 1, &data));
	CHECK(t.error() == "connection closed");
	CHECK(!t.reset());
	CHECK(t.error() == "connection closed");

	// 切れたら、q と同じように終わる。同じ行の、後ろのコマンドは実行しない
	FILE *fp = fopen("test_db2.out", "wb+");
	{
		FakeBoard b2;
		Target t2(&b2);
		Command command(&t2, fp);
		CHECK(command.execute("rst"));
		b2.closed = true;
		CHECK(!command.execute("rst;rst"));
		CHECK(command.failed());
		CHECK_EQ(b2.resets, 2);
	}
	fclose(fp);
	remove("test_db2.out");
}

static void testDump(void)
{
	FakeBoard b;
	Target t(&b);
	for (u32 i = 0; i < 0x40; i++) {
		b.mem[0x1000 + i] = (u8)(0x30 + i);
	}
	// 実機の FXDB の画面と同じ形
	CHECK(Run(&b, &t, "d 1000 l10") == "00001000 : 30 31 32 33 34 35 36 37-38 39 3A 3B 3C 3D 3E 3F : 0123456789:;<=>?\n");
	// 続き。end は、その番地を含む
	CHECK(Run(&b, &t, "db 1010 1011") == "00001010 : 40 41                                           : @A\n");
	CHECK(Run(&b, &t, "dh 1000 l4") == "00001000 : 3130 3332                               : 0123\n");
	CHECK(Run(&b, &t, "dw 1000 l10") == "00001000 : 33323130 37363534-3B3A3938 3F3E3D3C : 0123456789:;<=>?\n");
	std::string s = Run(&b, &t, "d 1000 l20;d 0 l1");
	CHECK(s.find("\n00001010 : ") != std::string::npos);
	CHECK(s.find("\n00000000 : ") != std::string::npos);
	// 範囲を省略すると、続きから 0x100 バイト
	s = Run(&b, &t, "d 2000 l10;d");
	CHECK(s.find("\n00002010 : ") != std::string::npos);
	CHECK(s.find("\n00002100 : ") != std::string::npos);
	CHECK(s.find("\n00002110 : ") == std::string::npos);
	// アドレス空間の終わり
	bool failed = true;
	s = Run(&b, &t, "d fffffff0", &failed);
	CHECK(!failed);
	CHECK(s.find("FFFFFFF0 : ") == 0);
	const char *bad[] = { "d g", "d 0 1 2", "d 10 f", "d fffffff0 l11", "dw 1", "dh 1", "d 0 l", "rg", "rg 8001", "r@", "xyz" };
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		failed = false;
		Run(&b, &t, bad[i], &failed);
		CHECK(failed);
	}
}

static void testRun(void)
{
	FakeBoard b;
	Target t(&b);

	// プログラムが自分で止まる
	bool failed = true;
	b.stopAfter = 5;
	b.stopStatus = 0x09;
	CHECK(Run(&b, &t, "rg 8000", &failed) == "zero divide\npc  = 00008000\n");
	CHECK(!failed);
	b.stopAfter = 0;
	b.stopStatus = 0x33;
	CHECK(Run(&b, &t, "g") == "stopped (status 33)\npc  = 00008000\n");

	// ファイル
	const char *path = "test_db.tmp";
	FILE *fp = fopen(path, "wb");
	CHECK(fp != nullptr);
	fwrite("ABC", 1, 3, fp);
	fclose(fp);
	CHECK(Run(&b, &t, std::string("r@ ") + path + " 9000") == "00009000 - 00009002 (3 bytes)\n");
	CHECK((b.mem[0x9000] == 'A') && (b.mem[0x9002] == 'C'));
	Run(&b, &t, std::string("r@ ") + path);
	CHECK_EQ(b.mem[0], 'A');
	Run(&b, &t, std::string("r@ ") + path + " fffffffe", &failed);
	CHECK(failed);
	remove(path);
	CHECK(Run(&b, &t, "r@ no_such_file 0") == "no_such_file: No such file or directory\n");

	CHECK(Run(&b, &t, "xa").find("pc  = 00008000  psw = 00001000") == 0);
	Run(&b, &t, "rst");
	CHECK_EQ(b.resets, 1);

	// 終了。止まっていたら、再開してから終わる
	Command c(&t, stdout);
	CHECK(t.stop());
	CHECK(!c.execute("q"));
	CHECK(!b.stopped);
	CHECK(c.execute(""));
	CHECK(c.execute("  ;  ; "));
	CHECK_EQ(b.early, 0);
}

// テスト用のファイルを作る
static void WriteFile(const char *path, const std::vector<u8> *data)
{
	FILE *fp = fopen(path, "wb");
	CHECK(fp != nullptr);
	if (fp != nullptr) {
		fwrite(data->data(), 1, data->size(), fp);
		fclose(fp);
	}
}

static void AddSegment(c62dev::hufile::HUFILE *ex, const char *name, u32 flags, u32 address, u32 size)
{
	c62dev::hufile::HUSEGMENT s;
	s.name = name;
	s.flags = flags | HUSEG_FLAG_EXE;
	s.address = address;
	s.kind = HUSEG_KIND_MAKE(ex->segments.size() + 1);
	s.extra = 0;
	s.size = size;
	if ((flags & HUSEG_FLAG_BSS) == 0) {
		for (u32 i = 0; i < size; i++) {
			s.data.push_back((u8)(address + i + 1));
		}
	}
	ex->segments.push_back(s);
}

static void AddSymbol(c62dev::hufile::HUFILE *ex, const char *name, u8 attr, u32 value, u32 address)
{
	c62dev::hufile::HUSYMBOL s;
	s.name = name;
	s.attr = attr;
	s.value = value;
	s.address = address;
	ex->publics.push_back(s);
}

static void SetWord(FakeBoard *b, u32 pos, u32 v)
{
	for (u32 i = 0; i < 4; i++) {
		b->ctx[pos + i] = (u8)(v >> (i * 8));
	}
}

static void testSjis(void)
{
	SjisDecoder d;
	CHECK(d.convert("Hello\n\\~") == "Hello\n\\~");
	CHECK(d.convert("\x93\xFA\x96\x7B\x8C\xEA") == u8"日本語");
	CHECK(d.convert("\x83\x5C\x95\x5C") == u8"ソ表");		// 2バイト目が 0x5C 
	CHECK(d.convert("\xB1\xB2\xDF") == u8"ｱｲﾟ");			// 半角カナ 
	CHECK(d.convert("\x87\x40\xFB\xFC") == u8"①髙");		// CP932 の拡張 

	// 文字の途中で分かれて届く 
	CHECK(d.convert("a\x93") == "a");
	CHECK(d.convert("\xFA") == u8"日");
	CHECK(d.flush().empty());

	// おかしなバイト。続く文字は失わない 
	const std::string bad = "\xEF\xBF\xBD";
	CHECK(d.convert("\x93\nX") == bad + "\nX");
	CHECK(d.convert("\x81\xADz") == bad + "z");				// 割り当てのない文字 
	CHECK(d.convert("\x93").empty());
	CHECK(d.flush() == bad);
	CHECK(d.flush().empty());
}

static void testWildcard(void)
{
	CHECK(matchWildcard("*", ""));
	CHECK(matchWildcard("main", "main"));
	CHECK(!matchWildcard("main", "main2"));
	CHECK(!matchWildcard("main2", "main"));
	CHECK(matchWildcard("pio_*", "pio_putstr"));
	CHECK(matchWildcard("*str", "pio_putstr"));
	CHECK(matchWildcard("*s*r*", "pio_putstr"));
	CHECK(!matchWildcard("*x", "main"));
	CHECK(matchWildcard("ma?n", "main"));
	CHECK(!matchWildcard("main?", "main"));
	CHECK(matchWildcard("v[0..9]", "v5"));
	CHECK(!matchWildcard("v[0..9]", "va"));
	CHECK(matchWildcard("v[0..9a..f]x", "vcx"));
	CHECK(!matchWildcard("v[0..9]", "v"));
}

static void testLoad(void)
{
	FakeBoard b;
	Target t(&b);
	const char *path = "test_db.tmp";
	const std::string file(path);
	bool failed = false;

	CHECK(Run(&b, &t, "p", &failed) == "No symbol table\n");
	CHECK(failed);
	CHECK(Run(&b, &t, "rg", &failed) == "undefined symbol [main]\n");
	CHECK(failed);

	// スタートアップなし
	c62dev::hufile::HUFILE ex;
	std::vector<u8> bin;
	std::string err;
	c62dev::hufile::init(&ex, c62dev::hufile::HUKIND_EXE);
	AddSegment(&ex, "cseg", HUSEG_FLAG_TEXT, 0x8000, 0x20);
	AddSegment(&ex, "bseg", HUSEG_FLAG_BSS, 0x8020, 0x10);
	AddSymbol(&ex, "main", HUSYM_ATTR, HUSYM_EXE_MAKE(0x8004), 0);
	AddSymbol(&ex, "add", HUSYM_ATTR, HUSYM_EXE_MAKE(0x8010), 0);
	AddSymbol(&ex, "far_a", HUSYM_ATTR_WIDE, 0x01234568, 0);
	AddSymbol(&ex, "near_a", HUSYM_ATTR_GP, 0xFFFF8000u, 0x8020);
	CHECK(c62dev::hufile::save(&ex, &bin, &err));
	WriteFile(path, &bin);
	b.mem[0x801F] = 0xEE;
	b.mem[0x8020] = 0xEE;
	b.mem[0x802F] = 0xEE;
	b.mem[0x8030] = 0xEE;
	CHECK(Run(&b, &t, "y " + file, &failed) == "Loading [cseg](start 8000,length 20)\nClear [bseg](start 8020,length 10)\n");
	CHECK(!failed);
	CHECK((b.mem[0x8000] == 0x01) && (b.mem[0x801F] == 0x20));
	CHECK((b.mem[0x8020] == 0) && (b.mem[0x802F] == 0) && (b.mem[0x8030] == 0xEE));

	// 一覧とアドレス。16進数として読める名前は、「.」を付ける
	CHECK(Run(&b, &t, "p") == "00008010 : add\n01234568 : far_a\n00008004 : main\n00008020 : near_a\n");
	CHECK(Run(&b, &t, "p *_a") == "01234568 : far_a\n00008020 : near_a\n");
	CHECK(Run(&b, &t, "p zzz", &failed) == "no match\n");
	CHECK(failed);
	CHECK(Run(&b, &t, "d main l1").find("00008004 : 05") == 0);
	CHECK(Run(&b, &t, "d .main main").find("00008004 : 05") == 0);
	CHECK(Run(&b, &t, "d .add l1").find("00008010 : ") == 0);
	CHECK(Run(&b, &t, "d add l1").find("00000ADD : ") == 0);
	CHECK(Run(&b, &t, "d nothing", &failed) == "undefined symbol [nothing]\n");
	CHECK(failed);

	// y のあとの g は、main から動く。sp も決まる
	CHECK_EQ(b.word(0xA4), 0x8004);
	CHECK_EQ(b.word(3 * 4), 0x7E00);
	b.stopAfter = 3;
	b.stopStatus = 0x01;
	CHECK(Run(&b, &t, "g", &failed) == "key break\npc  = 00008004\n");
	CHECK(!failed);
	memset(b.ctx, 0, sizeof(b.ctx));

	// main から実行。sp も決まる。アドレスを指定したときは、sp は変えない
	b.stopAfter = 3;
	b.stopStatus = 0x01;
	CHECK(Run(&b, &t, "rg", &failed) == "key break\npc  = 00008004\n");
	CHECK(!failed);
	CHECK_EQ(b.word(3 * 4), 0x7E00);
	CHECK_EQ(b.word(31 * 4), 0x7EB0);
	CHECK((b.mem[0x7EB0] == 0x1F) && (b.mem[0x7EB1] == 0x60));

	// main が終わった（戻り先の trap $1F で止まる）。PC と sp は、始める前に戻る。続けて g で、もう一度動く
	b.ctx[3 * 4] = 0x44;
	SetWord(&b, 0xA4, 0x7EB2);
	b.stopAfter = 3;
	b.stopStatus = 0x07;
	CHECK(Run(&b, &t, "g", &failed) == "Program end.\npc  = 00008004\n");
	CHECK(!failed);
	CHECK_EQ(b.word(0xA4), 0x8004);
	CHECK_EQ(b.word(3 * 4), 0x7E00);
	CHECK_EQ(b.word(31 * 4), 0x7EB0);

	// ほかの所の trap。$1F は PC をそのまま、$10〜$17 は番号と場所を表示する
	b.stopAfter = 3;
	CHECK(Run(&b, &t, "g") == "soft break\npc  = 00008004\n");
	b.stopAfter = 3;
	b.stopStatus = 0x15;
	CHECK(Run(&b, &t, "g") == "Break #3 at 00008002\npc  = 00008004\n");
	b.stopStatus = 0x01;

	SetWord(&b, 31 * 4, 0x1234);
	b.ctx[3 * 4] = 0x44;
	b.stopAfter = 3;
	CHECK(Run(&b, &t, "rg .add") == "key break\npc  = 00008010\n");
	CHECK_EQ(b.word(3 * 4), 0x7E44);
	CHECK_EQ(b.word(31 * 4), 0x1234);

	// スタートアップあり。y@ は、メモリを変えない。r は、シンボルを変えない
	AddSymbol(&ex, "__start", HUSYM_ATTR, HUSYM_EXE_MAKE(0x8000), 0);
	CHECK(c62dev::hufile::save(&ex, &bin, &err));
	WriteFile(path, &bin);
	b.mem[0x8000] = 0x77;
	Run(&b, &t, "r " + file);
	CHECK_EQ(b.mem[0x8000], 0x01);
	CHECK_EQ(b.word(0xA4), 0x8010);
	CHECK(Run(&b, &t, "p __start") == "no match\n");
	b.mem[0x8000] = 0x77;
	CHECK(Run(&b, &t, "y@ " + file).empty());
	CHECK_EQ(b.mem[0x8000], 0x77);
	b.stopAfter = 3;
	CHECK(Run(&b, &t, "rg") == "key break\npc  = 00008000\n");
	CHECK_EQ(b.word(3 * 4), 0x7E44);

	// シンボルファイル
	std::vector<u8> sym = { 'H', 'U', '0', '1', 'S', 'Y', 'M', 0x1A, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0x34, 0x12, 0, 0, 1, 'a', 'b', 0 };
	WriteFile(path, &sym);
	Run(&b, &t, "y@ " + file, &failed);
	CHECK(!failed);
	CHECK(Run(&b, &t, "p") == "00001234 : ab\n");
	Run(&b, &t, "y " + file, &failed);			// プログラムではない
	CHECK(failed);
	for (size_t n = 0; n < sym.size(); n++) {	// 途中で切れている
		std::vector<u8> cut(sym.begin(), sym.begin() + (std::ptrdiff_t)n);
		WriteFile(path, &cut);
		Run(&b, &t, "y@ " + file, &failed);
		CHECK(failed);
	}
	CHECK(Run(&b, &t, "p") == "00001234 : ab\n");

	// おかしなファイルは、何も書かない
	ex.segments[1].address = 0xFFFFFFF8u;
	CHECK(c62dev::hufile::save(&ex, &bin, &err));
	WriteFile(path, &bin);
	b.log.clear();
	Run(&b, &t, "y " + file, &failed);
	CHECK(failed);
	c62dev::hufile::init(&ex, c62dev::hufile::HUKIND_OBJ);
	CHECK(c62dev::hufile::save(&ex, &bin, &err));
	WriteFile(path, &bin);
	Run(&b, &t, "y " + file, &failed);
	CHECK(failed);
	CHECK(b.log.empty());
	remove(path);
	CHECK(Run(&b, &t, "y no_such_file") == "no_such_file: No such file or directory\n");
	Run(&b, &t, "y", &failed);
	CHECK(failed);
	CHECK_EQ(b.early, 0);
}

static void testRequest(void)
{
	FakeBoard b;
	Target t(&b);
	bool failed = true;

	// 表示。止まらずに、待ち続ける。行の途中なら、止まった理由の前で改行する
	CHECK(t.run(0x8000));
	b.request({ 0x80, 5, 0, 0, 0, 'H', 'e', 'l', 'l', 'o', 0x81, '!', 0x88, 0x80, 0, 0, 0, 0 });
	u32 status = 1;
	CHECK(t.waitStop(1, &status) && (status == 0));
	CHECK(!t.isStopped());
	CHECK(t.takeText() == "Hello");
	CHECK(t.takeText().empty());
	b.stopAfter = 20;
	b.stopStatus = 0x01;
	CHECK(Run(&b, &t, "g", &failed) == "!\nkey break\npc  = 00008000\n");
	CHECK(!failed);

	// 改行で終わっていれば、そのまま。長い文字列。漢字は UTF-8 で表示する
	std::vector<u8> data = { 0x80, 0x01, 0x03, 0, 0 };
	std::string text(0x300, '\x82');
	text += '\n';
	data.insert(data.end(), text.begin(), text.end());
	CHECK(t.resume());
	b.request(data);
	b.stopAfter = 0x400;
	std::string wide;
	for (u32 i = 0; i < 0x180; i++) {
		wide += u8"ｂ";
	}
	CHECK(Run(&b, &t, "g") == wide + "\nkey break\npc  = 00008000\n");

	// 1文字が、2回に分かれて来る。途中で終わったら、改行してから止まった理由
	CHECK(t.resume());
	b.request({ 0x81, 0x93, 0x81, 0xFA, 0x81, 0x96 });
	b.stopAfter = 20;
	CHECK(Run(&b, &t, "g") == u8"日\xEF\xBF\xBD\nkey break\npc  = 00008000\n");

	// 止めるときに、先に来ていたリクエスト
	int starts = b.starts;
	CHECK(t.resume());
	CHECK_EQ(b.starts, starts + 1);
	b.request({ 0x81, 'A' });
	CHECK(Run(&b, &t, "d 0 l1").find("00000000 : ") == 0);
	CHECK(t.isStopped());

	// 知らないリクエスト、途中で切れたリクエスト
	CHECK(t.resume());
	b.stopAfter = -1;
	b.request({ 0x82 });
	CHECK(!t.waitStop(1, &status));
	CHECK(t.error() == "unsupported request (82) from the program");
	b.request({ 0x80, 9, 0, 0, 0, 'x' });
	CHECK(!t.waitStop(1, &status));
	CHECK_EQ(b.early, 0);
}

// リクエストを1つ処理させて、ホストからの返事を返す
static std::vector<u8> Ask(FakeBoard *b, Target *t, std::vector<u8> data, const std::string &tail = "")
{
	data.insert(data.end(), tail.begin(), tail.end());
	b->reply.clear();
	b->request(data);
	u32 status = 1;
	CHECK(t->waitStop(1, &status) && (status == 0));
	return (b->reply);
}

static std::vector<u8> OpenData(const std::string &name, const std::string &mode)
{
	std::vector<u8> data = { 0x83, (u8)name.size(), 0, 0, 0 };
	data.insert(data.end(), name.begin(), name.end());
	data.insert(data.end(), { (u8)mode.size(), 0, 0, 0 });
	data.insert(data.end(), mode.begin(), mode.end());
	return (data);
}

static void testFile(void)
{
	typedef std::vector<u8> BYTES;
	const BYTES failed4 = { 0xFF, 0xFF, 0xFF, 0xFF };
	const std::string name("test_db2.tmp");
	remove(name.c_str());

	FakeBoard b;
	Target t(&b);
	CHECK(t.run(0x8000));
	b.isReply = true;

	// 書いて閉じる
	CHECK(Ask(&b, &t, OpenData(name, "rb")) == BYTES({ 0xFF }));
	CHECK(Ask(&b, &t, { 0x89 }) == BYTES({ 0x02, 0, 0, 0 }));
	CHECK(Ask(&b, &t, OpenData(name, "x")) == BYTES({ 0xFF }));
	CHECK(Ask(&b, &t, { 0x89 }) == BYTES({ 0x0C, 0, 0, 0 }));
	CHECK(Ask(&b, &t, OpenData(".\\" + name, "w")) == BYTES({ 2 }));
	CHECK(Ask(&b, &t, { 0x89 }) == BYTES({ 0, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x86, 2, 6, 0, 0, 0 }, "ab\ncd\n") == BYTES({ 6, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x84, 2 }).empty());
	CHECK(Ask(&b, &t, { 0x86, 2, 1, 0, 0, 0 }, "z") == failed4);		// 閉じたあと
	CHECK(Ask(&b, &t, { 0x89 }) == BYTES({ 0x06, 0, 0, 0 }));

	// 読む。足りない分は 0。終わりでは、読んだ長さが 0
	CHECK(Ask(&b, &t, OpenData(name, "r")) == BYTES({ 2 }));
	CHECK(Ask(&b, &t, OpenData(name, "rb")) == BYTES({ 3 }));
	CHECK(Ask(&b, &t, { 0x85, 2, 4, 0, 0, 0 }) == BYTES({ 'a', 'b', '\n', 'c', 4, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x85, 2, 4, 0, 0, 0 }) == BYTES({ 'd', '\n', 0, 0, 2, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x85, 2, 2, 0, 0, 0 }) == BYTES({ 0, 0, 0, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x85, 3, 1, 0, 0, 0 }) == BYTES({ 'a', 1, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x85, 9, 1, 0, 0, 0 }) == BYTES({ 0, 0xFF, 0xFF, 0xFF, 0xFF }));
	CHECK(Ask(&b, &t, { 0x85, 0xFF, 1, 0, 0, 0 }) == BYTES({ 0, 0xFF, 0xFF, 0xFF, 0xFF }));

	// 位置を動かす。範囲の外には動かせず、位置も変わらない
	CHECK(Ask(&b, &t, { 0x87, 2, 1, 0, 0, 0, 0 }) == BYTES({ 1, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x87, 2, 2, 0, 0, 0, 1 }) == BYTES({ 3, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x87, 2, 1, 0, 0, 0, 2 }) == failed4);
	CHECK(Ask(&b, &t, { 0x87, 2, 0xFF, 0xFF, 0xFF, 0xFF, 0 }) == failed4);
	CHECK(Ask(&b, &t, { 0x89 }) == BYTES({ 0x19, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x85, 2, 1, 0, 0, 0 }) == BYTES({ 'c', 1, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x87, 2, 0xFE, 0xFF, 0xFF, 0xFF, 2 }) == BYTES({ 4, 0, 0, 0 }));

	// 番号は 2〜9。足りなくなったら失敗
	for (u8 i = 4; i < 10; i++) {
		CHECK(Ask(&b, &t, OpenData(name, "rb")) == BYTES({ i }));
	}
	CHECK(Ask(&b, &t, OpenData(name, "rb")) == BYTES({ 0xFF }));
	CHECK(Ask(&b, &t, { 0x89 }) == BYTES({ 0x04, 0, 0, 0 }));
	t.closeFiles();

	// 更新と追加。読みと書きを続けてもよい
	CHECK(Ask(&b, &t, OpenData(name, "r+")) == BYTES({ 2 }));
	CHECK(Ask(&b, &t, { 0x85, 2, 1, 0, 0, 0 }) == BYTES({ 'a', 1, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x86, 2, 1, 0, 0, 0 }, "X") == BYTES({ 1, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x85, 2, 2, 0, 0, 0 }) == BYTES({ '\n', 'c', 2, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x84, 2 }).empty());
	CHECK(Ask(&b, &t, OpenData(name, "a")) == BYTES({ 2 }));
	CHECK(Ask(&b, &t, { 0x86, 2, 1, 0, 0, 0 }, "E") == BYTES({ 1, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x85, 2, 1, 0, 0, 0 }) == BYTES({ 0, 0xFF, 0xFF, 0xFF, 0xFF }));	// 読めないモード
	CHECK(Ask(&b, &t, { 0x89 }) == BYTES({ 0x05, 0, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x84, 2 }).empty());

	// 区切り（4096）をまたぐ、長いデータ
	std::string text;
	for (u32 i = 0; i < 10000; i++) {
		text += (char)(i * 7 + (i >> 8));
	}
	CHECK(Ask(&b, &t, OpenData(name, "w+b")) == BYTES({ 2 }));
	CHECK(Ask(&b, &t, { 0x86, 2, 0x10, 0x27, 0, 0 }, text) == BYTES({ 0x10, 0x27, 0, 0 }));
	CHECK(Ask(&b, &t, { 0x87, 2, 0, 0, 0, 0, 0 }) == BYTES({ 0, 0, 0, 0 }));
	BYTES all = Ask(&b, &t, { 0x85, 2, 0x11, 0x27, 0, 0 });
	CHECK_EQ(all.size(), 10005);
	CHECK((all.size() == 10005) && (std::string(all.begin(), all.begin() + 10000) == text) && (all[10000] == 0) &&
		(all[10001] == 0x10) && (all[10002] == 0x27));

	t.closeFiles();
	CHECK_EQ(b.early, 0);
	CHECK(remove(name.c_str()) == 0);
}

static std::string Dis(u32 address, u16 a, u16 b)
{
	SymbolTable symbols;
	const u8 data[4] = { (u8)a, (u8)(a >> 8), (u8)b, (u8)(b >> 8) };
	INST inst = fetchInst(address, data);
	return (disassemble(&inst, &symbols));
}

static u32 Next(u32 address, u16 a, u16 b, u32 psw)
{
	TARGETREGS regs = {};
	regs.psw = psw;
	regs.r[10] = 0x9001;
	regs.eipc = 0x9100;
	regs.fepc = 0x9200;
	const u8 data[4] = { (u8)a, (u8)(a >> 8), (u8)b, (u8)(b >> 8) };
	INST inst = fetchInst(address, data);
	return (nextAddress(&inst, &regs));
}

static void testDisasm(void)
{
	CHECK(Dis(0, 0x014A, 0) == "mov       rg0,rg0");
	CHECK(Dis(0, 0x4478, 0) == "add       #-$8,sp");
	CHECK(Dis(0, 0x501F, 0) == "shl       #$1F,zero");
	CHECK(Dis(0, 0x601F, 0) == "trap      $1F");
	CHECK(Dis(0, 0x181F, 0) == "rts");
	CHECK(Dis(0, 0x180A, 0) == "jmp       rg0");
	CHECK(Dis(0, 0xA060, 0xFFFF) == "movea     #$FFFF,zero,sp");
	CHECK(Dis(0, 0xA463, 0xFFF8) == "addi      #-$8,sp,sp");
	CHECK(Dis(0, 0xCD43, 0xFFFC) == "ld.w      -4(sp),rg0");
	CHECK(Dis(0, 0xDFE3, 0x0004) == "st.w      link,4(sp)");
	CHECK(Dis(0, 0x70A5, 0) == "ldsr      tp,psw");
	CHECK(Dis(0, 0x4942, 0) == "setfeq    rg0");
	CHECK(Dis(0, 0x9A00, 0) == "nop");
	CHECK(Dis(0, 0xF94B, 0x1800) == "mulf.s    rg1,rg0");
	CHECK(Dis(0, 0x5800, 0) == ".dh       $5800");
	// 飛び先。後ろ向きと、アドレス空間の一周
	CHECK(Dis(0x8000, 0x8BFE, 0) == "bra       $00007FFE");
	CHECK(Dis(0x8000, 0x8AFE, 0) == "bra       $000080FE");
	CHECK(Dis(0x8000, 0xAFFF, 0xFFFE) == "jal       $00007FFE");
	CHECK(Dis(0xFFFFFFF0, 0xA800, 0x0020) == "jr        $00000010");

	// 次の番地
	CHECK_EQ(Next(0x8000, 0x014A, 0, 0), 0x8002);
	CHECK_EQ(Next(0x8000, 0xA060, 0, 0), 0x8004);
	CHECK_EQ(Next(0x8000, 0x180A, 0, 0), 0x9000);
	CHECK_EQ(Next(0x8000, 0xAC00, 0x100, 0), 0x8100);
	CHECK_EQ(Next(0x8000, 0x6400, 0, 0x5000), 0x9100);
	CHECK_EQ(Next(0x8000, 0x6400, 0, 0x9000), 0x9200);
	// 条件分岐。条件の番号ごとに、成り立つフラグ（Z = 1、S = 2、OV = 4、CY = 8）
	for (u32 cond = 0; cond < 16; cond++) {
		for (u32 psw = 0; psw < 16; psw++) {
			bool z = (psw & 1) != 0;
			bool s = (psw & 2) != 0;
			bool ov = (psw & 4) != 0;
			bool cy = (psw & 8) != 0;
			const bool taken[16] = { ov, cy, z, cy || z, s, true, s != ov, (s != ov) || z,
				!ov, !cy, !z, !(cy || z), !s, false, s == ov, (s == ov) && !z };
			CHECK_EQ(Next(0x8000, (u16)(0x8000 | (cond << 9) | 0x10), 0, psw), taken[cond] ? 0x8010 : 0x8002);
		}
	}
}

static void SetPc(FakeBoard *b, u32 pc)
{
	for (u32 i = 0; i < 4; i++) {
		b->ctx[0xA4 + i] = (u8)(pc >> (i * 8));
	}
}

static void testBreak(void)
{
	FakeBoard b;
	Target t(&b);
	bool failed;
	// 8000 から、2バイトの mov が並んでいるプログラム
	auto isClean = [&b]() {
		for (u32 i = 0x8000; i < 0x8100; i++) {
			if (b.mem[i] != 0) {
				return (false);
			}
		}
		return (true);
	};
	CHECK(t.stop());
	SetPc(&b, 0x8000);

	CHECK(Run(&b, &t, "b 8010") == "");
	CHECK(Run(&b, &t, "b 8020 @2;b") == "e  0 00008010 [0;1]\ne  1 00008020 [0;2]\n");
	b.path = { 0x8000, 0x8010, 0x8020 };
	CHECK(Run(&b, &t, "g") == "Break #0 at 00008010\n00008010 : mov       zero,zero\n");
	CHECK_EQ(b.word(0xA4), 0x8010);
	CHECK(isClean());

	// 止まった所から続けるときは、先に1命令だけ動かす。2回目で止まる
	b.path = { 0x8010, 0x8012, 0x8012, 0x8014, 0x8020, 0x8020, 0x8022, 0x8022, 0x8024, 0x8020 };
	CHECK(Run(&b, &t, "g") == "Break #1 at 00008020\n00008020 : mov       zero,zero\n");
	CHECK(isClean());
	CHECK(Run(&b, &t, "b") == "e  0 00008010 [1;1]\ne  1 00008020 [2;2]\n");
	CHECK(Run(&b, &t, "bd 0;br 1;b") == "d  0 00008010 [1;1]\ne  1 00008020 [0;2]\n");
	CHECK(Run(&b, &t, "be *;bc 1;b") == "e  0 00008010 [1;1]\n");

	// 終わりの番地。割り込みの処理中（key break と知らされる）でも、置いた所なら止まったとみなす
	b.trapStatus = 0x01;
	b.path = { 0x8030, 0x8040 };
	CHECK(Run(&b, &t, "bc *;g 8030 ,8040") == "00008040 : mov       zero,zero\n");
	b.trapStatus = 0x07;
	b.path = { 0x8050, 0x8052, 0x8052, 0x8054 };
	CHECK(Run(&b, &t, "t=8050 2") == "00008052 : mov       zero,zero\n00008054 : mov       zero,zero\n");
	CHECK(isClean());

	// 自分で置いていない trap は、これまでどおり
	b.mem[0x8061] = 0x60;
	b.mem[0x8060] = 0x1F;
	b.path = { 0x8060 };
	CHECK(Run(&b, &t, "g") == "soft break\npc  = 00008062\n");
	CHECK(Run(&b, &t, "l 8060 l4") == "00008060 : trap      $1F\n00008062 : mov       zero,zero\n");

	const char *bad[] = { "b 8001", "b 200000", "b nosuch", "b a.c:5", "b 8000 3", "bc", "bc 0", "bc x", "t=", "g=8000", "t x", "t 1 2",
		"l 8001", "g 8000 8010", "g ,8001" };
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		Run(&b, &t, bad[i], &failed);
		CHECK(failed);
	}
	for (u32 i = 0; i < 32; i++) {
		char line[16];
		snprintf(line, sizeof(line), "b %x", 0x9000 + i * 2);
		CHECK(Run(&b, &t, line) == "");
	}
	CHECK(Run(&b, &t, "b 9100") == "Break point over\n");
	CHECK(Run(&b, &t, "bc 5;b 9100;bd 5") == "");
	CHECK(Run(&b, &t, "b").find("d  5 00009100 [0;1]\n") != std::string::npos);
	CHECK_EQ(b.early, 0);
}

int main(void)
{
	testDisasm();
	testBreak();
	testNumber();
	testTarget();
	testDump();
	testRun();
	testSjis();
	testWildcard();
	testLoad();
	testRequest();
	testFile();
	Run(nullptr, nullptr, "");
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
