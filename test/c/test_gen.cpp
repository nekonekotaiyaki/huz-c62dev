//--------------------------------------------------------------------------------------------------
// File		: test_gen.cpp
// Desc		: huzc のコード生成のテスト。C のソースを、huzcp、huzc、huzas、huzlk に通して、できたものを実行する
//
// 実行するのは、このテストの中の、小さな V810（Cpu）。エミュレータ（c62emu）とは別のもので、huzc が使う命令だけがある
// 期待する値は、gcc の結果か、手で計算したもの
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "as/assembler.h"
#include "c/emit.h"
#include "c/parser.h"
#include "cp/preproc.h"
#include "lk/linker.h"

using namespace c62dev;

static int gFail = 0;
static int gCount = 0;

#define	CHECK_STR(a, b)	do { gCount++; std::string _a = (a), _b = (b); if (_a != _b) { gFail++; printf("FAIL %s:%d: %s\n  %s\n  %s\n", __FILE__, __LINE__, #a, _a.c_str(), _b.c_str()); } } while (0)

#define	MEMORY_SIZE		(0x200000)
#define	STACK_TOP		(0x1F0000)
#define	STEP_MAX		(2000000)

// 小さな V810
class Cpu {
public:
	std::vector<u8>	memory;
	std::string		output;		// 0x100 に書いた文字と、0x300 に書いた数（10進）
	u32				reg[32];
	u32				system[32];
	u32				pc;

	Cpu();
	std::string run(u32 start);

private:
	u32 Read(u32 address, u32 size);
	void Write(u32 address, u32 size, u32 value);
	u32 Flags(u32 result, bool carry, bool overflow);
	u32 Add(u32 a, u32 b);
	u32 Sub(u32 a, u32 b);
	bool Condition(u32 code) const;
	bool Float(u32 code, u32 r1, u32 r2);
	bool Short(u32 op, u32 r1, u32 r2);
	bool Long(u32 op, u32 r1, u32 r2, u32 imm);

	u32				mFlags;		// bit0 Z、bit1 S、bit2 OV、bit3 CY
	bool			mBad;		// 範囲の外や、境界に合わない読み書き
};

//--------------------------------------------------------------------------------------------------
// Cpu
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
Cpu::Cpu()
	: memory(MEMORY_SIZE, 0)
	, pc(0)
	, mFlags(0)
	, mBad(false)
{
	memset(reg, 0, sizeof(reg));
	memset(system, 0, sizeof(system));
}
//--------------------------------------------------------------------------------------------------
// Read
// Desc		: 読む
// Param	: 番地
//			: バイト数
// Return	: 値（符号は付けない）
//--------------------------------------------------------------------------------------------------
u32 Cpu::Read(u32 address, u32 size)
{
	if ((address > (MEMORY_SIZE - 4)) || ((address & (size - 1)) != 0)) {
		mBad = true;
		return (0);
	}
	u32 value = 0;
	for (u32 i = 0; i < size; i++) {
		value |= (u32)memory[address + i] << (i * 8);
	}
	return (value);
}
//--------------------------------------------------------------------------------------------------
// Write
// Desc		: 書く
// Param	: 番地
//			: バイト数
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Cpu::Write(u32 address, u32 size, u32 value)
{
	if ((address > (MEMORY_SIZE - 4)) || ((address & (size - 1)) != 0)) {
		mBad = true;
		return;
	}
	for (u32 i = 0; i < size; i++) {
		memory[address + i] = (u8)(value >> (i * 8));
	}
}
//--------------------------------------------------------------------------------------------------
// Flags
// Desc		: フラグを決める
// Param	: 結果
//			: 桁上がり
//			: オーバーフロー
// Return	: 結果
//--------------------------------------------------------------------------------------------------
u32 Cpu::Flags(u32 result, bool carry, bool overflow)
{
	mFlags = (result == 0) | ((result >> 31) << 1) | ((u32)overflow << 2) | ((u32)carry << 3);
	return (result);
}
//--------------------------------------------------------------------------------------------------
// Add
// Desc		: 足し算
// Param	: 左
//			: 右
// Return	: 結果
//--------------------------------------------------------------------------------------------------
u32 Cpu::Add(u32 a, u32 b)
{
	u32 r = a + b;
	return (Flags(r, r < a, (((a ^ r) & (b ^ r)) >> 31) != 0));
}
//--------------------------------------------------------------------------------------------------
// Sub
// Desc		: 引き算
// Param	: 左
//			: 右
// Return	: 結果
//--------------------------------------------------------------------------------------------------
u32 Cpu::Sub(u32 a, u32 b)
{
	u32 r = a - b;
	return (Flags(r, a < b, (((a ^ b) & (a ^ r)) >> 31) != 0));
}
//--------------------------------------------------------------------------------------------------
// Condition
// Desc		: 条件が成り立つか
// Param	: 条件の番号
// Return	: 成り立てば true
//--------------------------------------------------------------------------------------------------
bool Cpu::Condition(u32 code) const
{
	bool z = (mFlags & 1) != 0;
	bool s = (mFlags & 2) != 0;
	bool ov = (mFlags & 4) != 0;
	bool cy = (mFlags & 8) != 0;
	const bool table[] = { ov, cy, z, cy || z, s, true, s != ov, (s != ov) || z };
	return (table[code & 7] != ((code & 8) != 0));
}
//--------------------------------------------------------------------------------------------------
// Float
// Desc		: 実数の命令
// Param	: 命令の番号
//			: レジスタ1
//			: レジスタ2
// Return	: 知っている命令なら true
//--------------------------------------------------------------------------------------------------
bool Cpu::Float(u32 code, u32 r1, u32 r2)
{
	float a;
	float b;
	float r = 0;
	memcpy(&a, &reg[r2], 4);
	memcpy(&b, &reg[r1], 4);
	switch (code) {
	case 0x00:
		mFlags = (a == b) ? 1 : ((a < b) ? (2 | 8) : 0);
		return (true);
	case 0x02:
		r = (float)(s32)reg[r1];
		break;
	case 0x04:
		r = a + b;
		break;
	case 0x05:
		r = a - b;
		break;
	case 0x06:
		r = a * b;
		break;
	case 0x07:
		r = a / b;
		break;
	case 0x0B:
		// 範囲の外は、例外になる 
		mBad = mBad || !((b > -2147483904.0f) && (b < 2147483648.0f));
		reg[r2] = mBad ? 0 : (u32)(s32)b;
		return (true);
	default:
		return (false);
	}
	memcpy(&reg[r2], &r, 4);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Short
// Desc		: 16ビットの命令
// Param	: 命令の番号
//			: レジスタ1
//			: レジスタ2
// Return	: 知っている命令なら true
//--------------------------------------------------------------------------------------------------
bool Cpu::Short(u32 op, u32 r1, u32 r2)
{
	u32 imm = (r1 & 16) ? (r1 | 0xFFFFFFE0) : r1;
	u32 a = reg[r1];
	u32 *d = &reg[r2];
	switch (op) {
	case 0x00:	*d = a;					break;
	case 0x01:	*d = Add(*d, a);		break;
	case 0x02:	*d = Sub(*d, a);		break;
	case 0x03:	Sub(*d, a);				break;
	case 0x04:	*d = Flags(*d << (a & 31), false, false);				break;
	case 0x05:	*d = Flags(*d >> (a & 31), false, false);				break;
	case 0x07:	*d = Flags((u32)((s32)*d >> (a & 31)), false, false);	break;
	case 0x06:	pc = a;					break;
	case 0x08:
	case 0x0A: {
		u64 r = (op == 0x08) ? (u64)((s64)(s32)*d * (s32)a) : ((u64)*d * a);
		reg[30] = (u32)(r >> 32);
		*d = Flags((u32)r, false, false);
		break;
	}
	case 0x09:
	case 0x0B: {
		if (a == 0) {
			mBad = true;
			break;
		}
		s64 n = (op == 0x09) ? (s64)(s32)*d : (s64)*d;
		s64 m = (op == 0x09) ? (s64)(s32)a : (s64)a;
		reg[30] = (u32)(n % m);
		reg[r2] = Flags((u32)(n / m), false, false);
		break;
	}
	case 0x0C:	*d = Flags(*d | a, false, false);	break;
	case 0x0D:	*d = Flags(*d & a, false, false);	break;
	case 0x0E:	*d = Flags(*d ^ a, false, false);	break;
	case 0x0F:	*d = Flags(~a, false, false);		break;
	case 0x10:	*d = imm;				break;
	case 0x11:	*d = Add(*d, imm);		break;
	case 0x12:	*d = Condition(r1 & 15) ? 1 : 0;	break;
	case 0x13:	Sub(*d, imm);			break;
	case 0x14:	*d = Flags(*d << r1, false, false);					break;
	case 0x15:	*d = Flags(*d >> r1, false, false);					break;
	case 0x17:	*d = Flags((u32)((s32)*d >> r1), false, false);		break;
	case 0x1C:	system[r1] = *d;		break;
	case 0x1D:	*d = system[r1];		break;
	default:
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Long
// Desc		: 32ビットの命令
// Param	: 命令の番号
//			: レジスタ1
//			: レジスタ2
//			: 後ろの16ビット
// Return	: 知っている命令なら true
//--------------------------------------------------------------------------------------------------
bool Cpu::Long(u32 op, u32 r1, u32 r2, u32 imm)
{
	u32 wide = (u32)(s32)(s16)imm;
	u32 address = reg[r1] + wide;
	u32 *d = &reg[r2];
	switch (op) {
	case 0x28:	*d = address;						break;
	case 0x29:	*d = Add(reg[r1], wide);			break;
	case 0x2C:	*d = Flags(reg[r1] | imm, false, false);	break;
	case 0x2D:	*d = Flags(reg[r1] & imm, false, false);	break;
	case 0x2E:	*d = Flags(reg[r1] ^ imm, false, false);	break;
	case 0x2F:	*d = reg[r1] + (imm << 16);			break;
	case 0x30:	*d = (u32)(s32)(signed char)Read(address, 1);	break;
	case 0x31:	*d = (u32)(s32)(s16)Read(address, 2);			break;
	case 0x33:	*d = Read(address, 4);				break;
	case 0x34:	Write(address, 1, *d);				break;
	case 0x35:	Write(address, 2, *d);				break;
	case 0x37:	Write(address, 4, *d);				break;
	case 0x38:	*d = system[31] & 0xFF;				break;
	case 0x39:	*d = system[31] & 0xFFFF;			break;
	case 0x3B:	*d = system[31];					break;
	case 0x3C:
	case 0x3D:
	case 0x3F:
		if (address == 0x100) {
			output.push_back((char)*d);
		}
		else if (address == 0x300) {
			output += std::to_string((s32)*d) + " ";
		}
		else {
			// ほかの番地に書いた値は、IN で読める 
			system[31] = (op == 0x3C) ? (*d & 0xFF) : ((op == 0x3D) ? (*d & 0xFFFF) : *d);
		}
		break;
	case 0x3E:
		return (Float(imm >> 10, r1, r2));
	default:
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: halt まで実行する
// Param	: 最初の番地
// Return	: 出力。おかしなことがあれば、その説明
//--------------------------------------------------------------------------------------------------
std::string Cpu::run(u32 start)
{
	pc = start;
	for (int n = 0; n < STEP_MAX; n++) {
		u32 at = pc;
		u32 h = Read(at, 2);
		u32 op = h >> 10;
		u32 r1 = h & 31;
		u32 r2 = (h >> 5) & 31;
		reg[0] = 0;
		if (op == 0x1A) {
			return (output);
		}
		bool ok = true;
		if ((op >> 3) == 4) {
			u32 disp = ((h & 0x100) != 0) ? ((h & 0x1FF) | 0xFFFFFE00) : (h & 0x1FF);
			pc += Condition((h >> 9) & 15) ? disp : 2;
		}
		else if ((op == 0x2A) || (op == 0x2B)) {
			u32 disp = ((h & 0x3FF) << 16) | Read(at + 2, 2);
			disp |= ((disp & 0x2000000) != 0) ? 0xFC000000 : 0;
			reg[31] = (op == 0x2B) ? (at + 4) : reg[31];
			pc += disp;
		}
		else if (op < 0x28) {
			pc += 2;
			ok = Short(op, r1, r2);
		}
		else {
			pc += 4;
			ok = Long(op, r1, r2, Read(at + 2, 2));
		}
		if (!ok || mBad) {
			char buf[64];
			snprintf(buf, sizeof(buf), "stopped at %x", at);
			return (output + buf);
		}
	}
	return (output + "too long");
}

//--------------------------------------------------------------------------------------------------
// ReadInclude
// Desc		: #include で読むファイル。include/stdarg.h だけ
// Param	: 場所
//			: 格納先
//			: （使わない）
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool ReadInclude(const std::string *path, std::string *data, void *user)
{
	(void)user;
	if (*path != "include/stdarg.h") {
		return (false);
	}
	FILE *fp = fopen(C62DEV_INCLUDE_DIR "/stdarg.h", "rb");
	if (fp == nullptr) {
		return (false);
	}
	char buf[4096];
	data->assign(buf, fread(buf, 1, sizeof(buf), fp));
	fclose(fp);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Compile
// Desc		: C のソースを、アセンブラにする
// Param	: ソース
//			: -O なら true
//			: 格納先
// Return	: エラーの文。なければ空
//--------------------------------------------------------------------------------------------------
static std::string Compile(const std::string *source, bool optimize, std::string *out)
{
	cp::Preprocessor preprocessor;
	cp::CPCONFIG cpConfig;
	cp::initConfig(&cpConfig);
	cpConfig.readFile = ReadInclude;
	cpConfig.paths.push_back("include");
	std::string name = "t.c";
	std::string text;
	std::string full = "#define OUT(x) __OUTPORTW(0x300, (x))\n" + *source;
	if (!preprocessor.run(&name, &full, &cpConfig, &text)) {
		return ("huzcp: " + preprocessor.errors()->at(0).message);
	}
	c::UNIT unit;
	c::MessageList messages;
	c::CCONFIG config;
	c::initConfig(&config);
	config.optimize |= optimize ? COPT_ALL : 0;
	c::Parser parser(&unit, &messages);
	unit.files.push_back(name);
	bool ok = parser.run(&text, &config);
	if (ok) {
		c::Emitter emitter(&unit, &messages);
		ok = emitter.run(out);
	}
	for (size_t i = 0; !ok && (i < messages.messages()->size()); i++) {
		if (!messages.messages()->at(i).warning) {
			return ("huzc: " + messages.messages()->at(i).text);
		}
	}
	return ("");
}
//--------------------------------------------------------------------------------------------------
// Execute
// Desc		: C のソースを、アセンブルして、リンクして、実行する
// Param	: ソース
//			: -O なら true
// Return	: 出力。失敗したら、その理由
//--------------------------------------------------------------------------------------------------
static std::string Execute(const std::string *source, bool optimize)
{
	// rs0-rs9 と sp が、元に戻っているかも調べる 
	static const char *const Start =
		"	seg cseg\n	globl _start\n_start:\n"
		"	movhi #$1F,zero,sp\n	movhi #hi1(_Sgdseg),zero,gp\n	movea #lo(_Sgdseg),gp,gp\n"
		"	mov #3,rs0\n	mov rs0,rs1\n	mov rs0,rs2\n	mov rs0,rs3\n	mov rs0,rs4\n	mov rs0,rs5\n	mov rs0,rs6\n	mov rs0,rs7\n	mov rs0,rs8\n	mov rs0,rs9\n"
		"	jal main\n	halt\n	seg gdseg\n	ds 4\n	seg gbseg\n	ds 4\n	seg zseg\n	ds 4\n";
	std::string text[2] = { Start, "" };
	std::string err = Compile(source, optimize, &text[1]);
	if (!err.empty()) {
		return (err);
	}
	std::vector<lk::LKOBJECT> objects;
	for (int i = 0; i < 2; i++) {
		as::Assembler assembler;
		as::ASCONFIG config;
		as::initConfig(&config);
		config.undefExtern = true;
		lk::LKOBJECT o;
		o.name = (i == 0) ? "start.o" : "t.o";
		if (!assembler.assemble(&text[i], &config, &o.file)) {
			return ("huzas: " + assembler.errors()->at(0).message);
		}
		objects.push_back(o);
	}
	std::vector<lk::LKLIBRARY> libs;
	lk::LKCONFIG config;
	lk::initConfig(&config);
	lk::LKPLACE nearPlace = { { "gdseg", "gbseg" }, 0x100000, 0 };
	lk::LKPLACE zeroPlace = { { "zseg" }, 0x1000, 0 };
	config.places.push_back(nearPlace);
	config.places.push_back(zeroPlace);
	hufile::HUFILE linked;
	if (!lk::link(&objects, &libs, &config, &linked, &err)) {
		return ("huzlk: " + err);
	}
	Cpu cpu;
	u32 start = 0;
	for (size_t i = 0; i < linked.segments.size(); i++) {
		const hufile::HUSEGMENT *s = &linked.segments[i];
		if (!s->data.empty() && ((s->address + s->data.size()) <= MEMORY_SIZE)) {
			memcpy(&cpu.memory[s->address], s->data.data(), s->data.size());
		}
		start = (s->name == "cseg") ? s->address : start;
	}
	std::string output = cpu.run(start);
	for (int r = 20; r < 30; r++) {
		if (cpu.reg[r] != 3) {
			output += "rs" + std::to_string(r - 20) + " is broken";
		}
	}
	return ((cpu.reg[3] == STACK_TOP) ? output : (output + "sp is broken"));
}
//--------------------------------------------------------------------------------------------------
// Run
// Desc		: -O なしと、-O の両方で実行する
// Param	: ソース
// Return	: 出力。2つが違えば、両方
//--------------------------------------------------------------------------------------------------
static std::string Run(const std::string &source)
{
	std::string plain = Execute(&source, false);
	std::string fast = Execute(&source, true);
	return ((plain == fast) ? plain : ("plain: " + plain + " / -O: " + fast));
}
//--------------------------------------------------------------------------------------------------
// Main
// Desc		: main の中身だけを書いて、実行する
// Param	: 関数の外に書くもの
//			: main の中身
// Return	: 出力
//--------------------------------------------------------------------------------------------------
static std::string Main(const std::string &outside, const std::string &body)
{
	return (Run(outside + "\nint main(void) {\n" + body + "\nreturn 0;\n}\n"));
}
//--------------------------------------------------------------------------------------------------
// TestBasic
// Desc		: 計算と変換
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestBasic(void)
{
	CHECK_STR(Main("", "int a = 7, b = -3; unsigned u = 0xFFFFFFF9; OUT(a + b); OUT(a - b); OUT(a * b); OUT(a / b); OUT(a % b); OUT(b / 2); OUT(b % 2); OUT(u / 7); OUT(u % 1000); OUT(u / 8); OUT(u % 16);"),
		"4 10 -21 -2 1 -1 -1 613566755 289 536870911 9 ");
	CHECK_STR(Main("", "int a = 0x1234, n = 3; unsigned u = 0x80000000; OUT(a & 0xFF); OUT(a | 0x10000); OUT(a ^ -1); OUT(~a); OUT(-a); OUT(!a); OUT(a << n); OUT(-a >> n); OUT(u >> n); OUT(1 << 31 >> 31);"),
		"52 70196 -4661 -4661 -4660 0 37280 -583 268435456 -1 ");
	CHECK_STR(Main("signed char sc = -5; unsigned char uc = 250; short sh = -300; unsigned short us = 65000;", "OUT(sc + uc); OUT(sh + us); uc += 10; OUT(uc); sc *= 40; OUT(sc); us = -1; OUT(us); sh = 40000; OUT(sh); OUT((char)200); OUT((unsigned char)-1);"
		"uc = 255; OUT(uc++); OUT(uc); OUT(--sc);"), "245 64700 4 56 65535 -25536 -56 255 255 0 55 ");
	CHECK_STR(Main("", "int a = -1; unsigned u = 1; unsigned char c = 200; int *p = &a, *q = p + 1; OUT(a < 1); OUT(a < u); OUT(c > 100); OUT(a == -1); OUT(p < q); OUT(q - p); OUT(!p); OUT(a >= 0 || u == 1); OUT(a && 0); OUT((a, 5)); OUT(a < 0 ? 1.5f > 1 : 9);"),
		"1 0 1 1 1 1 0 1 0 5 1 ");
	CHECK_STR(Main("float g = 2.5f;", "float x = 1.5f, y; unsigned u = 3000000000u; y = x * g + 1; OUT((int)(y * 100)); y /= 2; OUT((int)(y * 1000)); OUT(x < g); OUT(x == 1.5f); OUT((int)-x); y = u; OUT((unsigned)y); y = -7; OUT((int)y); x++; OUT((int)(x * 10));"
		"OUT(x ? 1 : 0); OUT((unsigned)(3000000000.0f)); y = (char)300; OUT((int)y); OUT((short)(g * 20000));"), "475 2375 1 1 -1 -1294967296 -7 25 1 -1294967296 44 -15536 ");
	CHECK_STR(Main("int a[5] = { 1, 2, 3, 4, 5 }; int m[3][4]; char *s = \"hello\";", "int i, *p = a; for (i = 0; i < 3; i++) m[i][i] = i + 10; OUT(m[2][2]); OUT(p[2]); OUT(*p++); OUT(*p); *p++ += 5; OUT(a[1]); OUT(*--p); p += 2; OUT(*p); OUT(s[4]); OUT(\"xyz\"[1]); OUT(&a[4] - &a[1]); OUT((*(p - 1))++); OUT(a[2]);"),
		"12 3 1 2 7 7 4 111 121 3 3 4 ");
	CHECK_STR(Main("char *s = \"\xE8\xA1\xA8\xE3\x82\xBD\";", "OUT((unsigned char)s[0]); OUT(s[1]); OUT((unsigned char)s[2]); OUT(s[3]); OUT(s[4]);"), "149 92 131 92 0 ");
}
//--------------------------------------------------------------------------------------------------
// TestStatement
// Desc		: 文
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestStatement(void)
{
	CHECK_STR(Main("", "int i = 0, s = 0; while (i < 5) { i++; if (i == 2) continue; if (i == 4) break; s += i; } OUT(s); do s--; while (s > 1); OUT(s); for (;;) { if (++s > 9) break; } OUT(s); for (int i = 0, j = 9; i < j; i++, j--) s += j - i; OUT(s); OUT(i);"),
		"4 1 10 35 4 ");
	CHECK_STR(Main("int f(int v) { switch (v) { case -100: return 1; case 5: case 6: v = 3; case 7: return v; case 100: break; case 1000: return 6; case 0x7fffffff: return 7; case 32: return 8; case 33: return 9; case 70000: return 10; default: return 0; } return 5; }",
		"OUT(f(-100)); OUT(f(5)); OUT(f(6)); OUT(f(7)); OUT(f(100)); OUT(f(1000)); OUT(f(0x7fffffff)); OUT(f(32)); OUT(f(33)); OUT(f(70000)); OUT(f(8)); OUT(f(-101));"), "1 3 3 7 5 6 7 8 9 10 0 0 ");
	CHECK_STR(Main("static int gt(int n) { int s = 0; again: s += n; if (--n > 0) goto again; { regsave rs5; if (s > 10) goto out; s = 1; } out: return s; }", "OUT(gt(3)); OUT(gt(9));"), "1 45 ");
	// 遠い分岐。#asm の前後も 
	std::string far;
	for (int i = 0; i < 100; i++) {
		far += "x = x * 3 + a;";
	}
	CHECK_STR(Main("int x = 1; void f(int a) { while (a) { " + far + " a--; if (a == 1) continue; " + far + " if (x == 5) break; } }", "f(3); OUT(x);"), Main("int x = 1;", "int a = 3, i; while (a) { for (i = 0; i < 100; i++) x = x * 3 + a; a--; if (a == 1) continue; for (i = 0; i < 100; i++) x = x * 3 + a; } OUT(x);"));
	CHECK_STR(Main("int f(int a, int b) {\n#asm\n\tmov\tra0,rg0\n\tadd\tra1,rg0\n#endasm\n}", "int a = 1; if (a)\n#asm\n\tmov\t#7,rg5\n\tout.w\trg5,$300(zero)\n#endasm\nOUT(f(30, 12)); OUT(a);"), "7 42 1 ");
}
//--------------------------------------------------------------------------------------------------
// TestCall
// Desc		: 関数の呼び出し
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestCall(void)
{
	CHECK_STR(Main("int fact(int n) { return n <= 1 ? 1 : n * fact(n - 1); } int f(int a, char b, unsigned short c, int d, int e, float g, char h) { return a + b * 2 + c * 3 + d * 4 + e * 5 + (int)g * 6 + h * 7; }",
		"OUT(fact(10)); OUT(f(1, 0x102, 0x10003, 4, 5, 6.5f, 0x107)); OUT(f(fact(3), fact(2), 3, fact(4), 5, 6, fact(1)));"), "3628800 140 183 ");
	CHECK_STR(Main("char c(int x) { return x; } unsigned short u(int x) { return x; } int a(int x) { return x + 1; } int b(int x) { return x * 2; } int (*t[2])(int) = { a, &b }; int call(int (*f)(int), int x) { return f(x) + (*f)(1); }",
		"OUT(c(300)); OUT(u(-1)); OUT(t[1](21)); OUT(call(a, 5)); OUT(call(t[1], 5)); OUT((c(1) ? a : b)(9));"), "44 65535 42 8 12 10 ");
	CHECK_STR(Main("int f(a, b, c) char a; float b; short c; { return a + (int)b + c; } int g(); ", "OUT(f(300, 2.5f, 70000)); OUT(g(1, 2, 3, 4, 5, 6)); } int g(int a, int b, int c, int d, int e, int f) { return a + e * 10 + f * 100;"), "4510 651 ");
	CHECK_STR(Main("struct S { int a; char b; short c; int w[3]; } s; struct T { char c[3]; } t; struct S mk(int k) { struct S r = { 0 }; r.a = k; r.b = k + 1; r.w[2] = -k; return r; } struct T mt(int k) { struct T r; r.c[0] = k; r.c[2] = k * 2; return r; }"
		"int f(int k, struct S p, struct T q, int z) { p.a++; return k + p.a + p.b * 10 + p.w[2] * 100 + q.c[2] * 1000 + z; }",
		"s = mk(5); OUT(s.a + s.b + s.w[2]); OUT(f(1, mk(3), mt(4), 7)); OUT(f(1, s, mt(1), mk(2).b)); OUT(s.a); t = mt(9); OUT(t.c[2]); OUT((s.a ? mk(8) : s).b); struct S v = mk(6), w; w = v; OUT(w.b); OUT(mk(1).w[2]);"),
		"6 7752 1570 5 18 9 7 -1 ");
	CHECK_STR(Main("struct B { int w[40]; } b; struct B mk(int k) { struct B t = { { 1, 2, 3 } }; t.w[39] = k; return t; } int sum(struct B p, int k) { return p.w[0] + p.w[2] + p.w[38] + p.w[39] + k; }", "b = mk(9); OUT(b.w[39]); OUT(sum(mk(100), 1000)); OUT(sum(b, 1));"), "9 1104 14 ");
}
//--------------------------------------------------------------------------------------------------
// TestVariadic
// Desc		: ... のある関数。固定の引数の数と、... の数と、戻り値を使うかの、全部の組み合わせ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestVariadic(void)
{
	std::string expected;
	std::string body = "\tint r;\n";
	std::string outside = "#include <stdarg.h>\nint g;\n";
	for (int fixed = 1; fixed <= 6; fixed++) {
		std::string params;
		std::string sum = "0";
		for (int i = 0; i < fixed; i++) {
			std::string p = "p" + std::to_string(i);
			params += std::string((i % 3 == 1) ? "char " : "int ") + p + ", ";
			sum += " + " + p + " * " + std::to_string(i + 1);
		}
		std::string name = "f" + std::to_string(fixed);
		outside += "int " + name + "(" + params + "...) { va_list ap; int s = " + sum + ", i = 100; va_start(ap, p" + std::to_string(fixed - 1) + "); while (p0-- > 0) s += va_arg(ap, int) * i++; va_end(ap); g = s; return s; }\n";
		for (int extra = 0; extra <= 6; extra++) {
			std::string args = std::to_string(extra);
			int value = extra;
			for (int i = 1; i < fixed; i++) {
				args += ", " + std::to_string(i + 20);
				value += (i + 20) * (i + 1);
			}
			for (int i = 0; i < extra; i++) {
				args += ", " + std::to_string(i * 7 - 9);
				value += (i * 7 - 9) * (100 + i);
			}
			body += "\t" + name + "(" + args + "); OUT(g); r = " + name + "(" + args + "); OUT(r); OUT(" + name + "(" + args + ") + r);\n";
			expected += std::to_string(value) + " " + std::to_string(value) + " " + std::to_string(value * 2) + " ";
		}
	}
	CHECK_STR(Main(outside, body), expected);

	// 1文字を出す関数だけから作った、printf に当たるもの 
	CHECK_STR(Main("#include <stdarg.h>\nvoid put(int c) { __OUTPORTB(0x100, c); }\n"
		"void number(unsigned n, unsigned base) { if (n >= base) number(n / base, base); put(\"0123456789abcdef\"[n % base]); }\n"
		"int myprintf(char *f, ...) {\n\tva_list ap;\n\tint count = 0;\n\tva_start(ap, f);\n\tfor (; *f; f++) {\n\t\tif (*f != '%') { put(*f); continue; }\n\t\tcount++;\n\t\tswitch (*++f) {\n"
		"\t\tcase 'd': { int n = va_arg(ap, int); if (n < 0) { put('-'); n = -n; } number(n, 10); break; }\n\t\tcase 'x': number(va_arg(ap, unsigned), 16); break;\n\t\tcase 'c': put(va_arg(ap, int)); break;\n"
		"\t\tcase 's': for (char *s = va_arg(ap, char *); *s; s++) put(*s); break;\n\t\tcase 'f': { float x = va_arg(ap, double); number(x, 10); put('.'); number((x - (int)x) * 100, 10); break; }\n\t\tdefault: put(*f); }\n\t}\n\tva_end(ap);\n\treturn count;\n}",
		"char c = '!'; short h = -5; int n = myprintf(\"%s %d,%d %x%c %f 100%%|\", \"huz\", 1995, h, 0xC62, c, 3.25); OUT(n);"), "huz 1995,-5 c62! 3.25 100%|7 ");
}
//--------------------------------------------------------------------------------------------------
// TestData
// Desc		: 変数の置き場所と、構造体と、ビットフィールド
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestData(void)
{
	CHECK_STR(Main("near int a = 5; near short b; zero int c; zero struct { char x; int y[3]; } z; far int d = 8; static near char e[4] = { 1, 2, 3, 4 }; near int *p = &a; static int s = 9; int *q = &s, *r = &z.y[1];",
		"b = -7; c = 3; z.y[1] = 44; static int k = 6; static near int m; static zero int o; m = 2; o = 4; k++; OUT(a + b + c + d); OUT(e[2]); OUT(*p); OUT(*q); OUT(*r); OUT(k * 100 + m * 10 + o); p = &m; *p = 1; OUT(m); e[z.y[1] & 3] = 70; OUT(e[0]);"),
		"9 3 5 9 44 724 1 70 ");
	CHECK_STR(Main("struct S { int a:3; unsigned b:7; int c:22; unsigned d:32; unsigned e:4; } s = { -1, 100, -5, 7, 9 }, *p = &s;",
		"OUT(s.a); OUT(s.b); OUT(s.c); OUT(s.d); OUT(s.e); OUT(p->a = 5); OUT(p->b = 200); p->c += 1000; OUT(p->c); OUT(p->e++); OUT(p->e); p->e = 15; OUT(++p->e); OUT(s.a + s.b); s.d = -1; OUT(s.d >> 28); OUT(s.e - 1 < 0);"),
		"-1 100 -5 7 9 -3 72 995 9 10 0 69 15 1 ");
	CHECK_STR(Main("", "struct { char c; short h[3]; int i; } a = { 1, { 2, 3 }, 4 }, b = a; char t[8] = \"abc\"; int m[2][3] = { { 1 }, 4, 5 }; int x[12] = { 1, 2, 3 }; int y = 5, z[3] = { y, y + 1 }; b.h[1] = 9; OUT(a.h[1] + b.h[1] + b.h[2] + a.i); OUT(t[2] + t[5]); OUT(m[0][0] + m[0][1] + m[1][1]); OUT(x[2] + x[11]); OUT(z[1] + z[2]);"),
		"16 99 6 3 6 ");
	CHECK_STR(Main("int f(int n) { int a[10000]; char b[40000]; a[9999] = n; b[39999] = 7; a[0] = 1; return a[9999] + b[39999] + a[0]; }", "OUT(f(5));"), "13 ");
	CHECK_STR(Main("volatile int v = 3;", "int i; v; v += v; OUT(v); for (i = 0; i < 3; i++) v++; OUT(v);"), "6 9 ");
}
//--------------------------------------------------------------------------------------------------
// TestExtension
// Desc		: レジスタを決めた変数、regsave、入出力など
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestExtension(void)
{
	CHECK_STR(Main("int f(int k) { regsave rs1, rs2; regmsk rg1-rg7; int a = k * 3, b = k + a, c = a ^ b, d = b * c, e = d - a, f = e + b, g = f * c; if (k > 3) return a + b + c + d + e + f + g; { regsave rs3; for (;;) { regsave rs4; if (a++ > 20) break; if (a & 1) continue; b++; } } return a * 1000 + b; }",
		"OUT(f(2)); OUT(f(9));"), "22015 150363 ");
	CHECK_STR(Main("", "int a:rg8, b:rs3, old; old = b; a = 5; b = 6; { int c = a * b; _RG7 = c; OUT(_RG7 + a + b); } b = old; _EIPC = 77; OUT(_EIPC); OUT(_SP == _R3); OUT(_ZERO);"), "41 77 1 0 ");
	CHECK_STR(Main("volatile int n; void interrupt f(void) { n++; } void interrupt g(void) { regsave at, ra0-ra3, rg0-rg9, ut; int a[3]; a[1] = 5; n += a[1]; }", "OUT(n);"), "0 ");
	CHECK_STR(Main("", "int p = 0x400; __OUTPORTH(0x500, 0x12345); OUT(__INPORTW(p)); OUT(__INPORTB(0x80500000)); __OUTPORTB(p + 1, -1); OUT(__INPORTH(p));"), "9029 69 255 ");
	CHECK_STR(Main("#pragma defseg(-C,mycode)\n#pragma defseg(-B,mybss)\n#pragma seg(mybss)\n#pragma seg(mycode)\n#pragma align(16)\nint x; int f(void) { x = 3; return x; }\n#pragma seg(cseg)\n#pragma seg(bseg)\nint y;", "OUT(f() + y);"), "3 ");
	CHECK_STR(Main("int lo(int a) { return a; }", ""), "huzc: name is reserved by the assembler (lo)");
	CHECK_STR(Main("int g(void); int f(int a, int b) { regmsk rg1-rg9, rs0-rs9; int c = g(); return (a * b) ^ (a - b) ^ c ^ (a / (b + c)); }", ""), "huzc: not enough registers (f)");
}
//--------------------------------------------------------------------------------------------------
// TestPressure
// Desc		: レジスタが足りなくなる、大きな式
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestPressure(void)
{
	std::string deep = "x";
	std::string outside = "int id(int a) { return a; }\n";
	for (int i = 0; i < 40; i++) {
		deep = "(x + " + std::to_string(i) + ") * y - (" + deep + ")";
	}
	std::string sum = "0";
	for (int i = 0; i < 16; i++) {
		sum = "id(x + " + std::to_string(i) + ") ^ (" + sum + ")";
	}
	std::string many = "\tint x = 3, y = 5, t = 0;\n";
	std::string total = "0";
	for (int i = 0; i < 30; i++) {
		many += "\tint v" + std::to_string(i) + " = id(x * " + std::to_string(i) + ");\n";
		total += " + v" + std::to_string(i) + " * " + std::to_string(i % 4 + 1);
	}
	many += "\tfor (int i = 0; i < 3; i++) { t += " + total + "; v7++; v20 += v7; }\n\tOUT(t); OUT(" + deep + "); OUT(" + sum + ");";
	CHECK_STR(Main(outside, many), "9673 103 16 ");
}

//--------------------------------------------------------------------------------------------------
// TestOptimize
// Desc		: 最適化。定数の掛け算と割り算は、割る数を変数にしたものと比べる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void TestOptimize(void)
{
	static const char *const Numbers[] = { "1", "2", "3", "5", "6", "7", "9", "10", "11", "12", "13", "15", "20", "23", "25", "60", "63", "64", "65", "77", "84", "100",
		"125", "127", "255", "256", "257", "360", "625", "641", "1000", "1023", "3600", "16667", "32768", "65535", "65536", "65537", "99999", "1000000", "715827883",
		"0x3FFFFFFF", "0x40000000", "0x40000001", "0x7FFFFFFE", "0x7FFFFFFF" };
	std::string outside = "int v[] = { 0, 1, 2, 3, 6, 7, 9, 10, 11, 63, 64, 99, 100, 101, 255, 256, 32767, 32768, 65535, 65536, 123456, 9999999, 10000000, 0x3FFFFFFF, 0x40000000, 0x7FFFFFF0, 0x7FFFFFFE, 0x7FFFFFFF };\nvolatile int d;\nint bad;\n";
	std::string body = "int i, k;\n";
	for (size_t i = 0; i < sizeof(Numbers) / sizeof(Numbers[0]); i++) {
		std::string n = Numbers[i];
		std::string f = "f" + std::to_string(i);
		outside += "void " + f + "(int x) { int c; unsigned u, w; d = " + n + "; c = d; w = c; u = x;\n"
			"if (x / " + n + " != x / c) bad++; if (x % " + n + " != x % c) bad++; if (x * " + n + " != x * c) bad++; if (x * -" + n + " != x * -c) bad++;\n"
			"if (u / " + n + "u != u / w) bad++; if (u % " + n + "u != u % w) bad++; if ((x + 1) / " + n + " != (x + 1) / c) bad++; if (bad == 1) { bad++; OUT(x); OUT(c); } }\n";
		body += "for (i = 0; i < 28; i++) { " + f + "(v[i]); " + f + "(-v[i]); " + f + "(v[i] + 0x80000001); }\n";
	}
	CHECK_STR(Main(outside, body + "OUT(bad);"), "0 ");
	CHECK_STR(Main("", "unsigned u = 0xFFFFFFFF; OUT(u / 0x80000000); OUT(u / 0xC0000000); OUT(u % 0xFFFFFFFE); OUT((int)u / -7 + (int)(u >> 1) / -7);"), "1 1 1 -306783378 ");

	// 読んだばかりの値を使い回すところに、書き込みが割り込む
	CHECK_STR(Main("int g, h, a[4]; struct S { int x, y; } s; int f(int *p) { int t = g; *p = 9; return t * 10 + g; } int k(struct S *p, int *q) { int t = p->x + p->y; *q = 5; return t * 10 + p->x + p->y; } void z(void) { g++; }",
		"g = 1; OUT(f(&g)); g = 1; OUT(f(&h)); s.x = 1; s.y = 2; OUT(k(&s, &s.y)); OUT(k(&s, &h)); h = g; z(); OUT(g - h); a[1] = 3; a[g & 1] = 4; OUT(a[1]); a[1] = 7; g = 1; a[g] += a[1]; OUT(a[1]);"),
		"19 11 36 66 1 3 14 ");
	CHECK_STR(Main("unsigned char b[4] = { 200, 1, 2, 3 }; char c; short w; int f(int x) { b[1] = b[0]; c = b[0]; w = b[0]; return (b[0] & 0x0F) + (b[0] & 0x1FF) + c + w + x; }", "OUT(f(1)); OUT(b[1]); unsigned short u = 0xFFF0; short i = u; OUT(i); OUT(u - 100000 - 1000);"),
		"353 200 -16 -35480 ");
	// ループの外に出すところ
	CHECK_STR(Main("int m[3][5]; volatile int v; int n = 3; int sum(int k) { int i, j, s = 0; for (i = 0; i < n; i++) { for (j = 0; j < 5; j++) { m[i][j] = i * 1000 + j * 100000 + k; if (m[i][j] == 1234567) return -1; } s += m[i][4]; v++; } while (n < 100000) n += 77777; return s + n; }",
		"OUT(sum(1)); OUT(v); OUT(n); n = 0; OUT(sum(1));"), "1358560 3 155557 155554 ");
}

int main()
{
	TestBasic();
	TestOptimize();
	TestStatement();
	TestCall();
	TestVariadic();
	TestData();
	TestExtension();
	TestPressure();
	printf("%d checks, %d failed\n", gCount, gFail);
	return ((gFail == 0) ? 0 : 1);
}
