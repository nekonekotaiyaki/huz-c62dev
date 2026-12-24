//--------------------------------------------------------------------------------------------------
// File		: command.cpp
// Desc		: huzdb のコマンド
//--------------------------------------------------------------------------------------------------
#include "command.h"
#include <signal.h>
#include <string.h>

#define	DUMP_DEFAULT_SIZE	(0x100)
#define	DUMP_LINE			(16)
#define	DUMP_CHUNK			(0x1000)		// 1回に読む量。CTRL+C で、途中で止められるように分ける
#define	WAIT_STEP			(100)

namespace c62dev {
namespace db {

static volatile sig_atomic_t sInterrupt = 0;

//--------------------------------------------------------------------------------------------------
// Split
// Desc		: 空白で分ける
// Param	: 文字列
// Return	: 単語の並び
//--------------------------------------------------------------------------------------------------
static std::vector<std::string> Split(const std::string &text)
{
	std::vector<std::string> out;
	size_t i = 0;
	while (i < text.size()) {
		size_t s = text.find_first_not_of(" \t\r\n", i);
		if (s == std::string::npos) {
			break;
		}
		size_t e = text.find_first_of(" \t\r\n", s);
		if (e == std::string::npos) {
			e = text.size();
		}
		out.push_back(text.substr(s, e - s));
		i = e;
	}
	return (out);
}
//--------------------------------------------------------------------------------------------------
// parseNumber
// Desc		: 数値を読む
// Param	: 文字列
//			: 格納先
// Return	: 読めたら true。32ビットを超えたら false
//--------------------------------------------------------------------------------------------------
bool parseNumber(const std::string &text, u32 *value)
{
	u32 base = 16;
	size_t i = 0;
	if (!text.empty()) {
		switch (text[0]) {
		case '%':	base = 2;	i = 1;	break;
		case '\\':	base = 8;	i = 1;	break;
		case '@':	base = 10;	i = 1;	break;
		default:	break;
		}
	}
	if (i >= text.size()) {
		return (false);
	}
	u64 v = 0;
	for (; i < text.size(); i++) {
		char c = text[i];
		u32 d;
		if ((c >= '0') && (c <= '9')) {
			d = (u32)(c - '0');
		}
		else if ((c >= 'a') && (c <= 'f')) {
			d = (u32)(c - 'a') + 10;
		}
		else if ((c >= 'A') && (c <= 'F')) {
			d = (u32)(c - 'A') + 10;
		}
		else {
			return (false);
		}
		if (d >= base) {
			return (false);
		}
		v = v * base + d;
		if (v > 0xFFFFFFFFull) {
			return (false);
		}
	}
	*value = (u32)v;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Command
// Desc		: コンストラクタ
// Param	: ボード（破棄しない）
//			: 表示の出力先
// Return	: なし
//--------------------------------------------------------------------------------------------------
Command::Command(Target *target, FILE *out)
{
	// 破棄しちゃダメ
	mTarget = target;
	mOut = out;

	mDumpAddress = 0;
	mFailed = false;
}
//--------------------------------------------------------------------------------------------------
// ~Command
// Desc		: デストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
Command::~Command()
{
}
//--------------------------------------------------------------------------------------------------
// interrupt
// Desc		: CTRL+C が押されたことを覚える
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::interrupt()
{
	sInterrupt = 1;
}
//--------------------------------------------------------------------------------------------------
// takeInterrupt
// Desc		: CTRL+C が押されていたかを返して、忘れる
// Param	: なし
// Return	: 押されていたら true
//--------------------------------------------------------------------------------------------------
bool Command::takeInterrupt()
{
	bool r = (sInterrupt != 0);
	sInterrupt = 0;
	return (r);
}
//--------------------------------------------------------------------------------------------------
// execute
// Desc		: 1行を実行する。; で区切ったコマンドを、順に実行する
// Param	: 行
// Return	: 終了のコマンドなら false
//--------------------------------------------------------------------------------------------------
bool Command::execute(const std::string &line)
{
	mFailed = false;
	size_t pos = 0;
	for (;;) {
		size_t e = line.find(';', pos);
		if (!ExecuteOne(line.substr(pos, (e == std::string::npos) ? std::string::npos : e - pos))) {
			return (false);
		}
		if (e == std::string::npos) {
			return (true);
		}
		pos = e + 1;
	}
}
//--------------------------------------------------------------------------------------------------
// failed
// Desc		: 直前の execute() で、失敗したコマンドがあったか
// Param	: なし
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool Command::failed() const
{
	return (mFailed);
}
//--------------------------------------------------------------------------------------------------
// private
//--------------------------------------------------------------------------------------------------
// ExecuteOne
// Desc		: コマンドを1つ実行する
// Param	: コマンド（空なら、何もしない）
// Return	: 終了のコマンドなら false
//--------------------------------------------------------------------------------------------------
bool Command::ExecuteOne(const std::string &text)
{
	std::vector<std::string> args = Split(text);
	if (args.empty()) {
		return (true);
	}
	std::string name = args[0];
	args.erase(args.begin());

	if ((name == "d") || (name == "db")) {
		Dump(1, &args);
	}
	else if (name == "dh") {
		Dump(2, &args);
	}
	else if (name == "dw") {
		Dump(4, &args);
	}
	else if (name == "r@") {
		ReadBinary(&args);
	}
	else if (name == "rg") {
		Go(true, &args);
	}
	else if (name == "g") {
		Go(false, &args);
	}
	else if (name == "xa") {
		PrintRegs();
	}
	else if (name == "rst") {
		if (!mTarget->reset()) {
			Error(mTarget->error());
		}
	}
	else if (name == "q") {
		if (mTarget->isStopped()) {
			mTarget->resume();
		}
		return (false);
	}
	else {
		Error("unknown command: " + name);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Dump
// Desc		: メモリを表示する
// Param	: 1つの大きさ（1、2、4）
//			: パラメータ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::Dump(u32 unit, const std::vector<std::string> *args)
{
	u32 start = mDumpAddress;
	u64 size = DUMP_DEFAULT_SIZE;
	bool ok = (args->size() <= 2);
	if (ok && (args->size() >= 1)) {
		ok = parseNumber((*args)[0], &start);
	}
	if (ok && (args->size() == 2)) {
		const std::string &a = (*args)[1];
		u32 v = 0;
		if ((a[0] == 'l') || (a[0] == 'L')) {
			ok = parseNumber(a.substr(1), &v);
			size = v;
		}
		else {
			ok = parseNumber(a, &v) && (v >= start);
			size = (u64)v - start + 1;
		}
	}
	if (!ok || ((u64)start + size > 0x100000000ull) || ((start % unit) != 0)) {
		// 範囲を省略したときは、アドレス空間の終わりで切る 
		if (ok && (args->size() < 2) && ((start % unit) == 0)) {
			size = 0x100000000ull - start;
		}
		else {
			Error("Bad parameter");
			return;
		}
	}
	size = (size + unit - 1) / unit * unit;

	takeInterrupt();
	for (u64 done = 0; done < size;) {
		u32 n = (size - done > DUMP_CHUNK) ? DUMP_CHUNK : (u32)(size - done);
		std::vector<u8> data;
		if (!mTarget->readMemory(start + (u32)done, n, &data)) {
			Error(mTarget->error());
			return;
		}
		for (u32 i = 0; i < n; i += DUMP_LINE) {
			u32 count = (n - i > DUMP_LINE) ? DUMP_LINE : (n - i);
			fprintf(mOut, "%08X :", start + (u32)done + i);
			for (u32 k = 0; k < DUMP_LINE; k += unit) {
				fputc((k == DUMP_LINE / 2) ? ((k < count) ? '-' : ' ') : ' ', mOut);
				for (u32 b = unit; b > 0; b--) {
					// 2、4バイトは、値として読める順（上位が左） 
					if (k + b - 1 < count) {
						fprintf(mOut, "%02X", data[i + k + b - 1]);
					}
					else {
						fprintf(mOut, "  ");
					}
				}
			}
			fprintf(mOut, " : ");
			for (u32 k = 0; k < count; k++) {
				u8 c = data[i + k];
				fputc(((c >= 0x20) && (c < 0x7F)) ? c : '.', mOut);
			}
			fputc('\n', mOut);
		}
		done += n;
		mDumpAddress = start + (u32)done;
		if (takeInterrupt()) {
			break;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// ReadBinary
// Desc		: バイナリのファイルを、メモリに読み込む
// Param	: パラメータ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::ReadBinary(const std::vector<std::string> *args)
{
	u32 address = 0;
	if (args->empty() || (args->size() > 2) || ((args->size() == 2) && !parseNumber((*args)[1], &address))) {
		Error("Bad parameter");
		return;
	}
	const std::string &path = (*args)[0];
	FILE *fp = fopen(path.c_str(), "rb");
	if (fp == nullptr) {
		Error(path + ": No such file or directory");
		return;
	}
	std::vector<u8> data;
	u8 buf[16384];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		data.insert(data.end(), buf, buf + n);
	}
	bool bad = (ferror(fp) != 0);
	fclose(fp);
	if (bad) {
		Error(path + ": read error");
		return;
	}
	if ((u64)address + data.size() > 0x100000000ull) {
		Error("Bad parameter");
		return;
	}
	if (!mTarget->writeMemory(address, data.data(), (u32)data.size())) {
		Error(mTarget->error());
		return;
	}
	if (!data.empty()) {
		fprintf(mOut, "%08X - %08X (%X bytes)\n", address, address + (u32)data.size() - 1, (u32)data.size());
	}
}
//--------------------------------------------------------------------------------------------------
// Go
// Desc		: 実行して、止まるまで待つ。CTRL+C が押されたら止める
// Param	: rg なら true、g なら false
//			: パラメータ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::Go(bool isRun, const std::vector<std::string> *args)
{
	u32 address = 0;
	if ((args->size() > 1) || (isRun && args->empty()) || (!args->empty() && !parseNumber((*args)[0], &address)) ||
		((address & 1) != 0)) {
		Error("Bad parameter");
		return;
	}
	takeInterrupt();
	if (!(args->empty() ? mTarget->resume() : mTarget->run(address))) {
		Error(mTarget->error());
		return;
	}
	u32 status = 0;
	u32 waited = 0;
	bool asked = false;
	while (status == 0) {
		if (takeInterrupt()) {
			asked = true;
			waited = 0;
			if (!mTarget->requestBreak()) {
				Error(mTarget->error());
				return;
			}
		}
		if (!mTarget->waitStop(WAIT_STEP, &status)) {
			Error(mTarget->error());
			return;
		}
		waited += WAIT_STEP;
		if (asked && (status == 0) && (waited >= 3000)) {
			Error("cannot stop the program (try rst)");
			return;
		}
	}
	fprintf(mOut, "%s\n", statusText(status).c_str());
	TARGETREGS regs;
	if (!mTarget->readRegs(&regs)) {
		Error(mTarget->error());
		return;
	}
	fprintf(mOut, "pc  = %08X\n", regs.pc);
}
//--------------------------------------------------------------------------------------------------
// PrintRegs
// Desc		: 全レジスタを表示する
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::PrintRegs()
{
	TARGETREGS regs;
	if (!mTarget->readRegs(&regs)) {
		Error(mTarget->error());
		return;
	}
	fprintf(mOut, "pc  = %08X  psw = %08X  pir = %08X\n", regs.pc, regs.psw, regs.pir);
	for (u32 i = 0; i < TARGET_REG_COUNT; i++) {
		char name[8];
		snprintf(name, sizeof(name), "r%u", i);
		fprintf(mOut, "%-3s = %08X%s", name, regs.r[i], ((i % 4) == 3) ? "\n" : "  ");
	}
}
//--------------------------------------------------------------------------------------------------
// Error
// Desc		: エラーを表示する
// Param	: 内容
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::Error(const std::string &message)
{
	mFailed = true;
	fprintf(mOut, "%s\n", message.c_str());
}

}	// db
}	// c62dev
