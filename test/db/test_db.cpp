//--------------------------------------------------------------------------------------------------
// File		: test_db.cpp
// Desc		: huzdb の、ボードへの命令とコマンドのテスト。通信路と ROM のモニタは、にせもの
//--------------------------------------------------------------------------------------------------
#include "db/command.h"
#include "db/target.h"
#include <stdio.h>
#include <string.h>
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
		resets = 0;
		stopAfter = -1;
		stopStatus = 0;
		memset(ctx, 0, sizeof(ctx));
	}
	bool send(const u8 *data, u32 size) override
	{
		if (closed) {
			return (false);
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

int main(void)
{
	testNumber();
	testTarget();
	testDump();
	testRun();
	Run(nullptr, nullptr, "");
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
