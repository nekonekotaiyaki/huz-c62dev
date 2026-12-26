//--------------------------------------------------------------------------------------------------
// File		: command.cpp
// Desc		: huzdb のコマンド
//--------------------------------------------------------------------------------------------------
#include "command.h"
#include "console.h"
#include <signal.h>
#include <string.h>
#include <chrono>

#define	DUMP_DEFAULT_SIZE	(0x100)
#define	DUMP_LINE			(16)
#define	DUMP_CHUNK			(0x1000)		// 1回に読む量。CTRL+C で、途中で止められるように分ける
#define	WAIT_STEP			(100)
#define	STOP_TIMEOUT		(3000)			// CTRL+C のあと、止まるのを待つ時間（ミリ秒）
#define	MAIN_SP				(0x7E00)		// main から始めるときの sp（ゼロページの終わり）
#define	END_ADDRESS			(0x7EB0)		// main の戻り先。ROM のモニタの作業領域の、空いている所
#define	TRAP_BREAK			(0x601F)		// trap $1F
#define	TRAP_SIZE			(2)
#define	SYMBOL_START		"__start"
#define	SYMBOL_MAIN			"main"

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
// ReadFile
// Desc		: ファイルを全部読む
// Param	: パス
//			: 格納先
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadFile(const std::string &path, std::vector<u8> *data, std::string *err)
{
	FILE *fp = fopen(path.c_str(), "rb");
	if (fp == nullptr) {
		*err = path + ": No such file or directory";
		return (false);
	}
	data->clear();
	u8 buf[16384];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
		data->insert(data->end(), buf, buf + n);
	}
	bool bad = (ferror(fp) != 0);
	fclose(fp);
	if (bad) {
		*err = path + ": read error";
		return (false);
	}
	return (true);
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

	mMain = 0;
	mDumpAddress = 0;
	mFailed = false;
	mLineOpen = false;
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
		bool isContinue = ExecuteOne(line.substr(pos, (e == std::string::npos) ? std::string::npos : e - pos));
		// 止めるときに届いた文字など 
		PrintText();
		if (!isContinue) {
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
	else if (name == "y") {
		ReadProgram(true, true, &args);
	}
	else if (name == "y@") {
		ReadProgram(false, true, &args);
	}
	else if (name == "r") {
		ReadProgram(true, false, &args);
	}
	else if (name == "p") {
		PrintSymbols(&args);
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
// ParseAddress
// Desc		: アドレスを読む。数値かシンボル。読めなければ、エラーを表示する
// Param	: 文字列
//			: 格納先
// Return	: 読めたら true
//--------------------------------------------------------------------------------------------------
bool Command::ParseAddress(const std::string &text, u32 *address)
{
	bool isSymbol = (text.size() > 1) && (text[0] == '.');
	if (!isSymbol && parseNumber(text, address)) {
		return (true);
	}
	std::string name = isSymbol ? text.substr(1) : text;
	if (mSymbols.find(name, address)) {
		return (true);
	}
	Error("undefined symbol [" + name + "]");
	return (false);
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
		if (!ParseAddress((*args)[0], &start)) {
			return;
		}
	}
	if (ok && (args->size() == 2)) {
		const std::string &a = (*args)[1];
		u32 v = 0;
		if (((a[0] == 'l') || (a[0] == 'L')) && parseNumber(a.substr(1), &v)) {
			size = v;
		}
		else {
			if (!ParseAddress(a, &v)) {
				return;
			}
			ok = (v >= start);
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
// FindEntry
// Desc		: プログラムの先頭を探す。__start、なければ main
// Param	: 始め方の格納先
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool Command::FindEntry(TARGETSTART *start) const
{
	start->isMain = false;
	start->sp = 0;
	start->lp = 0;
	if (mSymbols.find(SYMBOL_START, &start->address)) {
		return (true);
	}
	// スタートアップをリンクしていないプログラム 
	start->isMain = true;
	start->sp = MAIN_SP;
	start->lp = END_ADDRESS;
	return (mSymbols.find(SYMBOL_MAIN, &start->address));
}
//--------------------------------------------------------------------------------------------------
// Prepare
// Desc		: 次の g で、指定した始め方で動くようにする。main からなら、main が終わったときに止まるようにする
// Param	: 始め方
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::Prepare(const TARGETSTART *start)
{
	if (start->isMain) {
		const u8 code[TRAP_SIZE] = { (u8)(TRAP_BREAK & 0xFF), (u8)(TRAP_BREAK >> 8) };
		if (!mTarget->writeMemory(END_ADDRESS, code, sizeof(code))) {
			return (false);
		}
		mMain = start->address;
	}
	return (mTarget->prepare(start));
}
//--------------------------------------------------------------------------------------------------
// ReadProgram
// Desc		: .ex を読み込む。シンボルだけのときは、シンボルファイルでもよい
// Param	: プログラムを、メモリに読み込むか
//			: シンボルを読み込むか
//			: パラメータ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::ReadProgram(bool isProgram, bool isSymbol, const std::vector<std::string> *args)
{
	if (args->size() != 1) {
		Error("Bad parameter");
		return;
	}
	const std::string &path = (*args)[0];
	std::vector<u8> data;
	std::string err;
	if (!ReadFile(path, &data, &err)) {
		Error(err);
		return;
	}
	if (!isProgram && isSymbolFile(&data)) {
		if (!mSymbols.loadSymbolFile(&data)) {
			Error(path + ": broken symbol file");
		}
		return;
	}
	hufile::HUFILE ex;
	if (!hufile::load(data.data(), data.size(), &ex, &err)) {
		Error(path + ": " + err);
		return;
	}
	if (ex.kind != hufile::HUKIND_EXE) {
		Error(path + ": not an .ex file");
		return;
	}
	if (isProgram) {
		// 前のプログラムが開いたままのファイルは、もう使わない 
		mTarget->closeFiles();

		// 途中で失敗しないように、先に全部確かめる 
		for (const auto &s : ex.segments) {
			if ((u64)s.address + s.size > 0x100000000ull) {
				Error(path + ": illegal segment address");
				return;
			}
		}
		for (const auto &s : ex.segments) {
			if (s.size == 0) {
				continue;
			}
			bool isBss = ((s.flags & HUSEG_FLAG_BSS) != 0);
			fprintf(mOut, "%s [%s](start %x,length %x)\n", isBss ? "Clear" : "Loading", s.name.c_str(), s.address, s.size);
			std::vector<u8> zero(isBss ? s.size : 0);
			const std::vector<u8> *src = isBss ? &zero : &s.data;
			if (!mTarget->writeMemory(s.address, src->data(), (u32)src->size())) {
				Error(mTarget->error());
				return;
			}
		}
	}
	if (isSymbol) {
		mSymbols.load(&ex);
	}
	if (isProgram && isSymbol) {
		// 次の g で、先頭から動くようにする。先頭が分からなければ、そのまま 
		TARGETSTART start;
		if (FindEntry(&start) && !Prepare(&start)) {
			Error(mTarget->error());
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
	if (args->empty() || (args->size() > 2)) {
		Error("Bad parameter");
		return;
	}
	if ((args->size() == 2) && !ParseAddress((*args)[1], &address)) {
		return;
	}
	std::vector<u8> data;
	std::string err;
	if (!ReadFile((*args)[0], &data, &err)) {
		Error(err);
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
	TARGETSTART start = { 0, false, 0, 0 };
	if (args->size() > 1) {
		Error("Bad parameter");
		return;
	}
	if (!args->empty()) {
		if (!ParseAddress((*args)[0], &start.address)) {
			return;
		}
	}
	else if (isRun && !FindEntry(&start)) {
		Error("undefined symbol [" SYMBOL_MAIN "]");
		return;
	}
	if ((start.address & 1) != 0) {
		Error("Bad parameter");
		return;
	}
	takeInterrupt();
	mDecoder.flush();
	mLineOpen = false;
	bool isResume = !isRun && args->empty();
	if ((!isResume && !Prepare(&start)) || !mTarget->resume()) {
		Error(mTarget->error());
		return;
	}
	u32 status = 0;
	bool asked = false;
	std::chrono::steady_clock::time_point limit;
	while (status == 0) {
		if (takeInterrupt()) {
			asked = true;
			limit = std::chrono::steady_clock::now() + std::chrono::milliseconds(STOP_TIMEOUT);
			if (!mTarget->requestBreak()) {
				Error(mTarget->error());
				return;
			}
		}
		bool ok = mTarget->waitStop(WAIT_STEP, &status);
		PrintText();
		if (!ok) {
			Error(mTarget->error());
			return;
		}
		if (asked && (status == 0) && (std::chrono::steady_clock::now() >= limit)) {
			Error("cannot stop the program (try rst)");
			return;
		}
	}
	std::string rest = mDecoder.flush();
	if (!rest.empty()) {
		printUtf8(mOut, rest);
		mLineOpen = true;
	}
	if (mLineOpen) {
		fputc('\n', mOut);
		mLineOpen = false;
	}
	if (!PrintStop(status)) {
		Error(mTarget->error());
	}
}
//--------------------------------------------------------------------------------------------------
// PrintStop
// Desc		: 止まった理由と、PC を表示する。main が終わったのなら、PC を main に戻す（FXDB と同じ）
// Param	: 止まった理由
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::PrintStop(u32 status)
{
	TARGETREGS regs;
	if (!mTarget->readRegs(&regs)) {
		return (false);
	}
	// PC は、trap の次を指している 
	if ((status == TARGET_STATUS_SOFTBREAK) && (regs.pc == END_ADDRESS + TRAP_SIZE)) {
		fprintf(mOut, "Program end.\n");
		regs.pc = mMain;
		TARGETSTART start = { mMain, true, MAIN_SP, END_ADDRESS };
		if (!mTarget->prepare(&start)) {
			return (false);
		}
	}
	else if ((status >= TARGET_STATUS_BRK_FIRST) && (status <= TARGET_STATUS_BRK_LAST)) {
		fprintf(mOut, "Break #%u at %08x\n", status - TARGET_STATUS_BRK_FIRST, regs.pc - TRAP_SIZE);
	}
	else {
		fprintf(mOut, "%s\n", statusText(status).c_str());
	}
	fprintf(mOut, "pc  = %08X\n", regs.pc);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PrintSymbols
// Desc		: シンボルの一覧を表示する
// Param	: パラメータ
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::PrintSymbols(const std::vector<std::string> *args)
{
	if (args->size() > 1) {
		Error("Bad parameter");
		return;
	}
	if (mSymbols.isEmpty()) {
		Error("No symbol table");
		return;
	}
	const char *pattern = args->empty() ? "*" : (*args)[0].c_str();
	bool found = false;
	takeInterrupt();
	for (const auto &s : *mSymbols.symbols()) {
		if (matchWildcard(pattern, s.first.c_str())) {
			fprintf(mOut, "%08X : %s\n", s.second, s.first.c_str());
			found = true;
		}
		if (takeInterrupt()) {
			return;
		}
	}
	if (!found) {
		Error("no match");
	}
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
// PrintText
// Desc		: プログラムが表示した文字があれば、表示する
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::PrintText()
{
	std::string text = mDecoder.convert(mTarget->takeText());
	if (text.empty()) {
		return;
	}
	printUtf8(mOut, text);
	mLineOpen = (text.back() != '\n');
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
	if (mLineOpen) {
		fputc('\n', mOut);
		mLineOpen = false;
	}
	fprintf(mOut, "%s\n", message.c_str());
}

}	// db
}	// c62dev
