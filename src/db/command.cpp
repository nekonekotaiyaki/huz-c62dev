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
#define	BREAK_MAX			(32)
#define	RAM_END				(0x200000)		// 主メモリの終わり。trap を置けるのは、ここより前だけ
#define	LIST_COUNT			(16)			// 範囲を省略した l の、命令の数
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
	mListAddress = 0;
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
// Return	: 終了のコマンドか、通信が切れたなら false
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
		// 通信が切れたら、できることはもうないので、q と同じように終わる 
		if (!isContinue || !mTarget->isConnected()) {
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

	// t=8000 の形。= から後ろは、始めるアドレス
	std::string start;
	size_t equal = name.find('=');
	if (equal != std::string::npos) {
		start = name.substr(equal + 1);
		name.resize(equal);
		if (start.empty() || ((name != "t") && (name != "s") && (name != "u"))) {
			Error("Bad parameter");
			return (true);
		}
	}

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
	else if (name == "b") {
		SetBreak(&args);
	}
	else if ((name == "bc") || (name == "bd") || (name == "be") || (name == "br")) {
		ChangeBreak(name[1], &args);
	}
	else if (name == "t") {
		Step(false, start, &args);
	}
	else if ((name == "s") || (name == "u")) {
		Step(true, start, &args);
	}
	else if (name == "l") {
		List(&args);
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
// Desc		: アドレスを読む。数値か、シンボルか、今の PC（.）。読めなければ、エラーを表示する
// Param	: 文字列
//			: 格納先
// Return	: 読めたら true
//--------------------------------------------------------------------------------------------------
bool Command::ParseAddress(const std::string &text, u32 *address)
{
	if (text == ".") {
		TARGETREGS regs;
		if (!mTarget->readRegs(&regs)) {
			Error(mTarget->error());
			return (false);
		}
		*address = regs.pc;
		return (true);
	}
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
// ParseRange
// Desc		: 範囲を読む。「start」「start l長さ」「start end」（end を含む）。読めなければ、エラーを表示する
// Param	: パラメータ
//			: 先頭。省略したら、変えない
//			: 長さ。省略したら、変えない
// Return	: 読めたら true
//--------------------------------------------------------------------------------------------------
bool Command::ParseRange(const std::vector<std::string> *args, u32 *start, u64 *size)
{
	if ((args->size() >= 1) && !ParseAddress((*args)[0], start)) {
		return (false);
	}
	if (args->size() == 2) {
		const std::string &a = (*args)[1];
		u32 v = 0;
		if (((a[0] == 'l') || (a[0] == 'L')) && parseNumber(a.substr(1), &v)) {
			*size = v;
			return (true);
		}
		if (!ParseAddress(a, &v)) {
			return (false);
		}
		if (v >= *start) {
			*size = (u64)v - *start + 1;
			return (true);
		}
	}
	if (args->size() >= 2) {
		Error("Bad parameter");
		return (false);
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
	if (!ParseRange(args, &start, &size)) {
		return;
	}
	if (((u64)start + size > 0x100000000ull) || ((start % unit) != 0)) {
		// 範囲を省略したときは、アドレス空間の終わりで切る 
		if ((args->size() < 2) && ((start % unit) == 0)) {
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
	mListAddress = start->address;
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
		UpdateBreaks();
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
		UpdateBreaks();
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
//			: パラメータ。「[start][,stop]」
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::Go(bool isRun, const std::vector<std::string> *args)
{
	// 「8000 ,8100」のように、空白が入っていてもよい
	std::string text;
	for (const auto &a : *args) {
		text += a;
	}
	size_t comma = text.find(',');
	std::string from = text.substr(0, comma);
	std::string to = (comma == std::string::npos) ? "" : text.substr(comma + 1);
	if ((args->size() > 1) && (comma == std::string::npos)) {
		Error("Bad parameter");
		return;
	}

	TARGETSTART start = { 0, false, 0, 0 };
	if (!from.empty()) {
		if (!ParseAddress(from, &start.address)) {
			return;
		}
	}
	else if (isRun && !FindEntry(&start)) {
		Error("undefined symbol [" SYMBOL_MAIN "]");
		return;
	}
	u32 target = 0;
	if ((comma != std::string::npos) && !ParseAddress(to, &target)) {
		return;
	}
	if (((start.address & 1) != 0) || ((target & 1) != 0) || (target >= RAM_END)) {
		Error("Bad parameter");
		return;
	}
	takeInterrupt();
	mDecoder.flush();
	mLineOpen = false;
	bool isResume = !isRun && from.empty();
	STOPSTATE stop;
	bool isBreak = false;
	if ((!isResume && !Prepare(&start)) || !RunTo((comma == std::string::npos) ? nullptr : &target, 0, &stop, &isBreak) ||
		!ReportStop(&stop, isBreak)) {
		Error(mTarget->error());
	}
}
//--------------------------------------------------------------------------------------------------
// Execute
// Desc		: trap を置いてから動かして、止まるまで待つ。止まったら、置いた trap を元の命令に戻す
// Param	: trap を置く番地
//			: 止まった様子の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::Execute(const std::set<u32> *traps, STOPSTATE *stop)
{
	const u8 trap[TRAP_SIZE] = { (u8)(TRAP_BREAK & 0xFF), (u8)(TRAP_BREAK >> 8) };
	std::map<u32, std::vector<u8>> saved;
	bool ok = true;
	for (u32 address : *traps) {
		std::vector<u8> code;
		ok = mTarget->readMemory(address, TRAP_SIZE, &code) && mTarget->writeMemory(address, trap, TRAP_SIZE);
		if (!ok) {
			break;
		}
		saved[address] = code;
	}
	stop->status = 0;
	takeInterrupt();
	bool isAsked = false;
	if (ok) {
		ok = mTarget->resume() && WaitStop(&stop->status, &isAsked);
	}

	// 通信できるうちは、失敗しても元に戻す。失敗の理由は、最初のものを残す
	for (const auto &t : saved) {
		if (!mTarget->isStopped() || !mTarget->writeMemory(t.first, t.second.data(), TRAP_SIZE)) {
			ok = false;
			break;
		}
	}
	if (!ok || !mTarget->readRegs(&stop->regs)) {
		return (false);
	}

	// PC は、trap の次を指している。割り込みの処理中の trap は、二重例外になる。ROM は、それを key break と知らせてくる
	u32 address = stop->regs.pc - TRAP_SIZE;
	stop->isTrap = (traps->count(address) != 0) && ((stop->status == TARGET_STATUS_SOFTBREAK) ||
		(stop->status == TARGET_STATUS_DOUBLE) || ((stop->status == TARGET_STATUS_KEYBREAK) && !isAsked));
	if (stop->isTrap) {
		stop->regs.pc = address;
		return (mTarget->writePc(address));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// WaitStop
// Desc		: 動いているプログラムが止まるのを待つ。その間、プログラムが表示した文字を出す。CTRL+C が押されたら止める
// Param	: 止まった理由の格納先
//			: CTRL+C で止めようとしたかの格納先
// Return	: 止まったら true
//--------------------------------------------------------------------------------------------------
bool Command::WaitStop(u32 *status, bool *isAsked)
{
	std::chrono::steady_clock::time_point limit;
	*status = 0;
	*isAsked = false;
	while (*status == 0) {
		if (takeInterrupt()) {
			*isAsked = true;
			limit = std::chrono::steady_clock::now() + std::chrono::milliseconds(STOP_TIMEOUT);
			if (!mTarget->requestBreak()) {
				return (false);
			}
		}
		bool ok = mTarget->waitStop(WAIT_STEP, status);
		PrintText();
		if (!ok) {
			return (false);
		}
		if (*isAsked && (*status == 0) && (std::chrono::steady_clock::now() >= limit)) {
			return (mTarget->fail("cannot stop the program (try rst)"));
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// StepOne
// Desc		: 1命令だけ動かす。次の番地に trap を置く。次が ROM の中なら、戻ってくる所に置く
// Param	: 止まった様子。regs に、今のレジスタを入れて渡す
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::StepOne(STOPSTATE *stop)
{
	INST inst;
	if (!ReadInst(stop->regs.pc, &inst)) {
		return (false);
	}
	u32 next = nextAddress(&inst, &stop->regs);
	if (next >= RAM_END) {
		// jal なら次の命令、jmp なら（引数を並べて ROM へ飛ぶだけの関数なので）呼び出し元に戻ってくる
		next = isCall(&inst) ? (inst.address + inst.size) : (stop->regs.r[TARGET_REG_LP] & ~1u);
	}
	if (next >= RAM_END) {
		char buf[48];
		snprintf(buf, sizeof(buf), "$%08x is locked segment", next);
		return (mTarget->fail(buf));
	}
	std::set<u32> traps;
	traps.insert(next);
	return (Execute(&traps, stop));
}
//--------------------------------------------------------------------------------------------------
// RunTo
// Desc		: ブレークポイントか、指定した番地か、ほかの理由で止まるまで動かす。今の番地のブレークポイントでは、止まらない
// Param	: 止まる番地。なければ nullptr
//			: 番地で止まるときの、sp の下限。これより小さければ、同じ関数がもう一度呼ばれた中なので、止まらない
//			: 止まった様子の格納先
//			: ブレークポイントで止まったかの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::RunTo(const u32 *target, u32 sp, STOPSTATE *stop, bool *isBreak)
{
	*isBreak = false;
	if (!mTarget->readRegs(&stop->regs)) {
		return (false);
	}
	for (;;) {
		std::set<u32> traps;
		for (const auto &b : mBreaks) {
			if (b.second.isEnabled) {
				traps.insert(b.second.address);
			}
		}
		if (target != nullptr) {
			traps.insert(*target);
		}
		// 今の番地にも置くので、先に、その命令だけを動かす
		bool ok = (traps.count(stop->regs.pc) != 0) ? StepOne(stop) : Execute(&traps, stop);
		if (!ok) {
			return (false);
		}
		if (!stop->isTrap) {
			return (true);
		}
		*isBreak = PassBreak(stop->regs.pc);
		if (*isBreak || ((target != nullptr) && (stop->regs.pc == *target) && (stop->regs.r[TARGET_REG_SP] >= sp))) {
			return (true);
		}
	}
}
//--------------------------------------------------------------------------------------------------
// Step
// Desc		: 1命令ずつ実行する。1つ進むごとに、次の命令を表示する
// Param	: サブルーチンを、終わるまで1命令とみなすか
//			: 始めるアドレス。空なら、今の PC から
//			: パラメータ。回数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::Step(bool isOver, const std::string &start, const std::vector<std::string> *args)
{
	u32 count = 1;
	if ((args->size() > 1) || (!args->empty() && !parseNumber((*args)[0], &count))) {
		Error("Bad parameter");
		return;
	}
	u32 address = 0;
	if (!start.empty()) {
		if (!ParseAddress(start, &address)) {
			return;
		}
		if ((address & 1) != 0) {
			Error("Bad parameter");
			return;
		}
	}
	mDecoder.flush();
	mLineOpen = false;
	STOPSTATE stop;
	if ((!start.empty() && !mTarget->writePc(address)) || !mTarget->readRegs(&stop.regs)) {
		Error(mTarget->error());
		return;
	}
	for (; count != 0; count--) {
		INST inst;
		u32 sp = stop.regs.r[TARGET_REG_SP];
		if (!ReadInst(stop.regs.pc, &inst) || !StepOne(&stop)) {
			Error(mTarget->error());
			return;
		}
		bool isBreak = stop.isTrap && PassBreak(stop.regs.pc);
		u32 back = inst.address + inst.size;
		if (isOver && isCall(&inst) && stop.isTrap && !isBreak && (stop.regs.pc != back)) {
			if (!RunTo(&back, sp, &stop, &isBreak)) {
				Error(mTarget->error());
				return;
			}
		}
		if (!ReportStop(&stop, isBreak)) {
			Error(mTarget->error());
			return;
		}
		if (!stop.isTrap || isBreak || takeInterrupt()) {
			return;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// ReportStop
// Desc		: 止まった所を表示する。プログラムの表示が行の途中なら、改行してから
// Param	: 止まった様子
//			: ブレークポイントで止まったか
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::ReportStop(const STOPSTATE *stop, bool isBreak)
{
	std::string rest = mDecoder.flush();
	if (!rest.empty()) {
		printUtf8(mOut, rest);
		mLineOpen = true;
	}
	if (mLineOpen) {
		fputc('\n', mOut);
		mLineOpen = false;
	}
	mListAddress = stop->regs.pc;
	if (!stop->isTrap) {
		return (PrintStop(stop));
	}
	u32 no;
	if (isBreak && FindBreak(stop->regs.pc, &no)) {
		fprintf(mOut, "Break #%u at %08x\n", no, stop->regs.pc);
	}
	INST inst;
	if (!ReadInst(stop->regs.pc, &inst)) {
		return (false);
	}
	PrintInst(&inst);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PrintStop
// Desc		: 自分で置いた trap ではない理由で止まったときに、理由と PC を表示する。main が終わったのなら、PC を main に戻す（FXDB と同じ）
// Param	: 止まった様子
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::PrintStop(const STOPSTATE *stop)
{
	u32 status = stop->status;
	u32 pc = stop->regs.pc;
	// PC は、trap の次を指している 
	if ((status == TARGET_STATUS_SOFTBREAK) && (pc == END_ADDRESS + TRAP_SIZE)) {
		fprintf(mOut, "Program end.\n");
		pc = mMain;
		TARGETSTART start = { mMain, true, MAIN_SP, END_ADDRESS };
		if (!mTarget->prepare(&start)) {
			return (false);
		}
	}
	else if ((status >= TARGET_STATUS_BRK_FIRST) && (status <= TARGET_STATUS_BRK_LAST)) {
		fprintf(mOut, "Break #%u at %08x\n", status - TARGET_STATUS_BRK_FIRST, pc - TRAP_SIZE);
	}
	else {
		fprintf(mOut, "%s\n", statusText(status).c_str());
	}
	fprintf(mOut, "pc  = %08X\n", pc);
	mListAddress = pc;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// FindBreak
// Desc		: その番地の、有効なブレークポイントを探す
// Param	: アドレス
//			: 番号の格納先
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool Command::FindBreak(u32 address, u32 *no) const
{
	for (const auto &b : mBreaks) {
		if (b.second.isEnabled && (b.second.address == address)) {
			*no = b.first;
			return (true);
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// PassBreak
// Desc		: ブレークポイントを通ったことを数えて、止まるかを調べる
// Param	: アドレス
// Return	: 止まるなら true
//--------------------------------------------------------------------------------------------------
bool Command::PassBreak(u32 address)
{
	u32 no;
	if (!FindBreak(address, &no)) {
		return (false);
	}
	BREAKPOINT *b = &mBreaks[no];
	b->count++;
	return (b->count >= b->limit);
}
//--------------------------------------------------------------------------------------------------
// SetBreak
// Desc		: ブレークポイントを設定する。パラメータがなければ、一覧を表示する
//			: 同じ番地にもうあれば、それを設定し直す
// Param	: パラメータ。アドレスと、@回数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::SetBreak(const std::vector<std::string> *args)
{
	if (args->empty()) {
		PrintBreaks();
		return;
	}
	BREAKPOINT b = { true, 0, 0, 1, "" };
	if ((args->size() > 2) || ((args->size() == 2) && (((*args)[1][0] != '@') || !parseNumber((*args)[1], &b.limit)))) {
		Error("Bad parameter");
		return;
	}
	const std::string &text = (*args)[0];
	if (text.find(':') != std::string::npos) {
		Error("No source file");		// 行番号の情報は、まだ読めない
		return;
	}
	if (!ParseAddress(text, &b.address)) {
		return;
	}
	if ((b.address & 1) != 0) {
		Error("Bad parameter");
		return;
	}
	if (b.address >= RAM_END) {
		char buf[48];
		snprintf(buf, sizeof(buf), "$%08x is locked segment", b.address);
		Error(buf);
		return;
	}
	std::string name = ((text.size() > 1) && (text[0] == '.')) ? text.substr(1) : text;
	u32 v;
	if (((name != text) || !parseNumber(text, &v)) && mSymbols.find(name, &v)) {
		b.name = name;
	}
	u32 no = 0;
	for (const auto &old : mBreaks) {
		if (old.second.address == b.address) {
			mBreaks[old.first] = b;
			return;
		}
		if (old.first == no) {
			no++;			// 空いている、一番小さい番号
		}
	}
	if (no >= BREAK_MAX) {
		Error("Break point over");
		return;
	}
	mBreaks[no] = b;
}
//--------------------------------------------------------------------------------------------------
// ChangeBreak
// Desc		: ブレークポイントを、削除、無効、有効にするか、回数を 0 に戻す
// Param	: c、d、e、r（コマンドの2文字目）
//			: パラメータ。番号（10進）か、*
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::ChangeBreak(char kind, const std::vector<std::string> *args)
{
	std::vector<u32> list;
	for (const auto &a : *args) {
		u32 no;
		if (a == "*") {
			for (const auto &b : mBreaks) {
				list.push_back(b.first);
			}
		}
		else if (parseNumber("@" + a, &no) && (mBreaks.count(no) != 0)) {
			list.push_back(no);
		}
		else {
			list.clear();
			Error("Breakpoint list or '*' expected");
			return;
		}
	}
	if (args->empty()) {
		Error("Breakpoint list or '*' expected");
		return;
	}
	for (u32 no : list) {
		switch (kind) {
		case 'c':	mBreaks.erase(no);					break;
		case 'd':	mBreaks[no].isEnabled = false;		break;
		case 'e':	mBreaks[no].isEnabled = true;		break;
		default:	mBreaks[no].count = 0;				break;
		}
	}
}
//--------------------------------------------------------------------------------------------------
// PrintBreaks
// Desc		: ブレークポイントの一覧を表示する。形は FXDB.TXT の例に合わせた
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::PrintBreaks()
{
	for (const auto &b : mBreaks) {
		std::string name;
		fprintf(mOut, "%c %2u %08x [%u;%u]", b.second.isEnabled ? 'e' : 'd', b.first, b.second.address, b.second.count, b.second.limit);
		if (mSymbols.findName(b.second.address, &name)) {
			fprintf(mOut, " <%s>", name.c_str());
		}
		fputc('\n', mOut);
	}
}
//--------------------------------------------------------------------------------------------------
// UpdateBreaks
// Desc		: シンボルを読み直したあとに、名前で設定したブレークポイントを、新しいアドレスに付け替える
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::UpdateBreaks()
{
	for (auto &b : mBreaks) {
		if (!b.second.name.empty() && !mSymbols.find(b.second.name, &b.second.address)) {
			b.second.isEnabled = false;
			b.second.name.clear();
		}
	}
}
//--------------------------------------------------------------------------------------------------
// ReadInst
// Desc		: 命令を1つ読む
// Param	: アドレス
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Command::ReadInst(u32 address, INST *inst)
{
	std::vector<u8> data;
	if (!mTarget->readMemory(address, INST_SIZE_MAX, &data)) {
		return (false);
	}
	*inst = fetchInst(address, data.data());
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PrintInst
// Desc		: 命令を1つ、逆アセンブルして表示する。シンボルのある番地なら、その前に名前の行を入れる
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::PrintInst(const INST *inst)
{
	std::string name;
	if (mSymbols.findName(inst->address, &name)) {
		fprintf(mOut, "%s:\n", name.c_str());
	}
	fprintf(mOut, "%08X : %s\n", inst->address, disassemble(inst, &mSymbols).c_str());
}
//--------------------------------------------------------------------------------------------------
// List
// Desc		: 逆アセンブルする
// Param	: パラメータ。範囲
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Command::List(const std::vector<std::string> *args)
{
	u32 address = mListAddress;
	u64 size = 0;
	if (!ParseRange(args, &address, &size)) {
		return;
	}
	if ((address & 1) != 0) {
		Error("Bad parameter");
		return;
	}
	u64 end = (args->size() == 2) ? ((u64)address + size) : 0x100000000ull;
	takeInterrupt();
	for (u32 i = 0; ((args->size() == 2) || (i < LIST_COUNT)) && (address < end) && !takeInterrupt(); i++) {
		INST inst;
		if (!ReadInst(address, &inst)) {
			Error(mTarget->error());
			return;
		}
		PrintInst(&inst);
		address += inst.size;
		mListAddress = address;
		if (address == 0) {
			break;				// アドレス空間の終わり
		}
	}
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
