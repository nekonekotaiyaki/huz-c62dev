//--------------------------------------------------------------------------------------------------
// File		: target.cpp
// Desc		: ボード上のモニタ（ROM）に命令を送る
//--------------------------------------------------------------------------------------------------
#include "target.h"
#include <stdio.h>
#include <string.h>

#define	CMD_GO			(0x04)
#define	CMD_CTX_READ	(0x05)
#define	CMD_CTX_WRITE	(0x06)
#define	CMD_MEM_READ	(0x07)
#define	CMD_MEM_WRITE	(0x08)
#define	CMD_BEFORE_RUN	(0x41)

#define	CTX_EIPC		(0x80)
#define	CTX_FEPC		(0x88)
#define	CTX_PSW			(0x90)
#define	CTX_PIR			(0x94)
#define	CTX_PC			(0xA4)
#define	RUN_PSW			(0x1000)		// 割り込み禁止で始める

// プログラムからのリクエスト
#define	REQ_FIRST		(0x80)
#define	REQ_PUTSTR		(0x80)
#define	REQ_PUTCHAR		(0x81)
#define	REQ_FOPEN		(0x83)
#define	REQ_FCLOSE		(0x84)
#define	REQ_FREAD		(0x85)
#define	REQ_FWRITE		(0x86)
#define	REQ_FSEEK		(0x87)
#define	REQ_NOP			(0x88)
#define	REQ_GETERROR	(0x89)

#define	FILE_BLOCK_SIZE	(4096)

#define	REPLY_TIMEOUT	(3000)			// ROM の答えを待つ時間（ミリ秒）
#define	WRITE_CHUNK		(0x10000)		// 1回の命令で書く量。大きすぎると、書き終わる前に時間切れになる

namespace c62dev {
namespace db {

//--------------------------------------------------------------------------------------------------
// GetWord
// Desc		: 4バイトの値を取り出す（下位が先）
// Param	: 先頭
// Return	: 値
//--------------------------------------------------------------------------------------------------
static u32 GetWord(const u8 *p)
{
	return ((u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24));
}
//--------------------------------------------------------------------------------------------------
// PutWord
// Desc		: 4バイトの値を置く（下位が先）
// Param	: 置く場所
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void PutWord(u8 *p, u32 v)
{
	p[0] = (u8)v;
	p[1] = (u8)(v >> 8);
	p[2] = (u8)(v >> 16);
	p[3] = (u8)(v >> 24);
}
//--------------------------------------------------------------------------------------------------
// statusText
// Desc		: 止まった理由の表示。FXDB.TXT にないものは、FXDB.EXE の中の文字列に合わせた
// Param	: 実行ステータス（PIO.TXT）
// Return	: 文字列
//--------------------------------------------------------------------------------------------------
std::string statusText(u32 status)
{
	switch (status) {
	case 0x01:	return ("key break");
	case 0x02:	return ("trace");
	case 0x04:	return ("double exception");
	case 0x05:	return ("address trap");
	case 0x06:	return ("trap");
	case 0x07:	return ("soft break");
	case 0x08:	return ("opecode error");
	case 0x09:	return ("zero divide");
	case 0x0A:
	case 0x0B:
	case 0x0C:
	case 0x0F:	return ("floating error");
	case 0x11:	return ("address error");
	default:
		break;
	}
	char buf[32];
	snprintf(buf, sizeof(buf), "stopped (status %02X)", status);
	return (buf);
}
//--------------------------------------------------------------------------------------------------
// Target
// Desc		: コンストラクタ。はじめは、動いているとみなす
// Param	: 通信路（破棄しない）
// Return	: なし
//--------------------------------------------------------------------------------------------------
Target::Target(ILink *link)
{
	// 破棄しちゃダメ
	mLink = link;

	mStopped = false;
}
//--------------------------------------------------------------------------------------------------
// ~Target
// Desc		: デストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
Target::~Target()
{
}
//--------------------------------------------------------------------------------------------------
// readMemory
// Desc		: 主メモリを読む
// Param	: アドレス
//			: バイト数
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::readMemory(u32 address, u32 size, std::vector<u8> *out)
{
	out->assign(size, 0);
	if (size == 0) {
		return (true);
	}
	return (stop() && SendCommand(CMD_MEM_READ) && SendWords(address, size) && Recv(out->data(), size));
}
//--------------------------------------------------------------------------------------------------
// writeMemory
// Desc		: 主メモリに書く。ROM は、書き終わっても答えないので、区切りごとにレジスタを読んで、
//			: 全部受け取ったことを確かめる
// Param	: アドレス
//			: データ
//			: バイト数
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::writeMemory(u32 address, const u8 *data, u32 size)
{
	while (size != 0) {
		u32 n = (size > WRITE_CHUNK) ? WRITE_CHUNK : size;
		if (!stop() || !SendCommand(CMD_MEM_WRITE) || !SendWords(address, n)) {
			return (false);
		}
		if (!mLink->send(data, n)) {
			return (fail("connection closed"));
		}
		TARGETREGS regs;
		if (!readRegs(&regs)) {
			return (false);
		}
		address += n;
		data += n;
		size -= n;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// readRegs
// Desc		: 止まっているプログラムのレジスタを読む
// Param	: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::readRegs(TARGETREGS *regs)
{
	u8 ctx[TARGET_CTX_SIZE];
	if (!ReadContext(ctx)) {
		return (false);
	}
	for (u32 i = 0; i < TARGET_REG_COUNT; i++) {
		regs->r[i] = GetWord(ctx + i * 4);
	}
	regs->psw = GetWord(ctx + CTX_PSW);
	regs->pir = GetWord(ctx + CTX_PIR);
	regs->pc = GetWord(ctx + CTX_PC);
	regs->eipc = GetWord(ctx + CTX_EIPC);
	regs->fepc = GetWord(ctx + CTX_FEPC);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// stop
// Desc		: 動いていれば止めて、ROM のモニタが命令を待つ状態にする
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::stop()
{
	if (mStopped) {
		return (true);
	}
	if (!requestBreak()) {
		return (false);
	}
	// 止まる前に送られたリクエストが、先に来ることがある 
	u8 status;
	do {
		if (!Recv(&status, 1) || ((status >= REQ_FIRST) && !Request(status))) {
			return (false);
		}
	} while (status >= REQ_FIRST);
	mStopped = true;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// writePc
// Desc		: 止まっているプログラムの、PC だけを変える
// Param	: アドレス
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::writePc(u32 address)
{
	u8 ctx[TARGET_CTX_SIZE];
	if (!ReadContext(ctx)) {
		return (false);
	}
	PutWord(ctx + CTX_PC, address);
	return (WriteContext(ctx));
}
//--------------------------------------------------------------------------------------------------
// prepare
// Desc		: 次に再開したとき、指定した始め方で動くようにする
// Param	: 始め方
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::prepare(const TARGETSTART *start)
{
	u8 ctx[TARGET_CTX_SIZE];
	if (!ReadContext(ctx) || !SendCommand(CMD_BEFORE_RUN)) {
		return (false);
	}
	PutWord(ctx + CTX_PC, start->address);
	PutWord(ctx + CTX_PSW, RUN_PSW);
	if (start->isMain) {
		PutWord(ctx + TARGET_REG_SP * 4, start->sp);
		PutWord(ctx + TARGET_REG_LP * 4, start->lp);
	}
	return (WriteContext(ctx));
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 指定した始め方で実行する
// Param	: 始め方
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::run(const TARGETSTART *start)
{
	return (prepare(start) && resume());
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 指定したアドレスから実行する。sp と lp は変えない
// Param	: アドレス
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::run(u32 address)
{
	TARGETSTART start = { address, false, 0, 0 };
	return (run(&start));
}
//--------------------------------------------------------------------------------------------------
// resume
// Desc		: 止まった所から続ける
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::resume()
{
	if (!stop()) {
		return (false);
	}
	if (!mLink->startProgram()) {
		return (fail("connection closed"));
	}
	if (!SendCommand(CMD_GO)) {
		return (false);
	}
	mStopped = false;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// waitStop
// Desc		: 動いているプログラムが止まるのを待つ
// Param	: 待つ時間（ミリ秒）
//			: 止まった理由の格納先。まだ止まっていなければ 0
// Return	: 通信できていれば true
//--------------------------------------------------------------------------------------------------
bool Target::waitStop(u32 timeout, u32 *status)
{
	*status = 0;
	if (mStopped) {
		return (true);
	}
	u8 b;
	s32 n = mLink->recv(&b, 1, timeout);
	if (n < 0) {
		return (fail("connection closed"));
	}
	if ((n > 0) && (b >= REQ_FIRST)) {
		return (Request(b));
	}
	if (n > 0) {
		*status = b;
		mStopped = true;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// takeText
// Desc		: プログラムが表示した文字を取り出す
// Param	: なし
// Return	: 文字（なければ空）
//--------------------------------------------------------------------------------------------------
std::string Target::takeText()
{
	std::string text;
	text.swap(mText);
	return (text);
}
//--------------------------------------------------------------------------------------------------
// closeFiles
// Desc		: プログラムが開いたままのファイルを、全部閉じる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Target::closeFiles()
{
	mFiles.closeAll();
}
//--------------------------------------------------------------------------------------------------
// requestBreak
// Desc		: ブレークを送る
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::requestBreak()
{
	if (!mLink->breakProgram()) {
		return (fail("connection closed"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// reset
// Desc		: ボードをリセットする。ROM が動きはじめた状態になる
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::reset()
{
	mStopped = false;
	mFiles.closeAll();
	if (!mLink->resetBoard()) {
		return (fail(mLink->isConnected() ? "cannot reset" : "connection closed"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// isStopped
// Desc		: 止まっているか
// Param	: なし
// Return	: ROM のモニタが命令を待っていれば true
//--------------------------------------------------------------------------------------------------
bool Target::isStopped() const
{
	return (mStopped);
}
//--------------------------------------------------------------------------------------------------
// isConnected
// Desc		: ボードとつながっているか
// Param	: なし
// Return	: つながっているなら true
//--------------------------------------------------------------------------------------------------
bool Target::isConnected() const
{
	return (mLink->isConnected());
}
//--------------------------------------------------------------------------------------------------
// error
// Desc		: 最後の失敗の理由
// Param	: なし
// Return	: 文字列
//--------------------------------------------------------------------------------------------------
const std::string &Target::error() const
{
	return (mError);
}
//--------------------------------------------------------------------------------------------------
// fail
// Desc		: 失敗の理由を覚えて、false を返す
// Param	: 理由
// Return	: false
//--------------------------------------------------------------------------------------------------
bool Target::fail(const std::string &message)
{
	mError = message;
	return (false);
}
//--------------------------------------------------------------------------------------------------
// private
//--------------------------------------------------------------------------------------------------
// SendCommand
// Desc		: 命令の3バイトを送る
// Param	: 番号
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::SendCommand(u32 cmd)
{
	u8 b[3] = { 0x48, 0x75, (u8)cmd };
	if (!mLink->send(b, sizeof(b))) {
		return (fail("connection closed"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// SendWords
// Desc		: 数値を2つ送る（アドレスと長さ）
// Param	: 1つ目
//			: 2つ目
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::SendWords(u32 a, u32 b)
{
	u8 d[8];
	PutWord(d, a);
	PutWord(d + 4, b);
	if (!mLink->send(d, sizeof(d))) {
		return (fail("connection closed"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Recv
// Desc		: 決まったバイト数を受け取る。途中で止まったら、失敗にする
// Param	: 格納先
//			: バイト数
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::Recv(u8 *data, u32 size)
{
	while (size != 0) {
		s32 n = mLink->recv(data, size, REPLY_TIMEOUT);
		if (n < 0) {
			return (fail("connection closed"));
		}
		if (n == 0) {
			// ずれたかもしれないので、次は止めるところから 
			mStopped = false;
			return (fail("no answer from the ROM monitor (try rst)"));
		}
		data += n;
		size -= (u32)n;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// RecvWord
// Desc		: 4バイトの数値を受ける
// Param	: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::RecvWord(u32 *value)
{
	u8 b[4];
	if (!Recv(b, sizeof(b))) {
		return (false);
	}
	*value = GetWord(b);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// RecvString
// Desc		: 長さの付いた文字列を受ける
// Param	: 格納先（後ろに足す）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::RecvString(std::string *text)
{
	u32 rest;
	if (!RecvWord(&rest)) {
		return (false);
	}
	// 長さがおかしくても、一度に場所を取らないように、少しずつ受ける 
	u8 buf[256];
	while (rest != 0) {
		u32 n = (rest > sizeof(buf)) ? (u32)sizeof(buf) : rest;
		if (!Recv(buf, n)) {
			return (false);
		}
		text->append((const char *)buf, n);
		rest -= n;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// SendWord
// Desc		: 4バイトの数値を送る
// Param	: 値
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::SendWord(u32 value)
{
	u8 b[4];
	PutWord(b, value);
	return (mLink->send(b, sizeof(b)) || fail("connection closed"));
}
//--------------------------------------------------------------------------------------------------
// ReadContext
// Desc		: レジスタの 0xA8 バイトを、そのまま読む
// Param	: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::ReadContext(u8 *ctx)
{
	return (stop() && SendCommand(CMD_CTX_READ) && Recv(ctx, TARGET_CTX_SIZE));
}
//--------------------------------------------------------------------------------------------------
// WriteContext
// Desc		: レジスタの 0xA8 バイトを、そのまま書く
// Param	: 値
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::WriteContext(const u8 *ctx)
{
	if (!SendCommand(CMD_CTX_WRITE)) {
		return (false);
	}
	return (mLink->send(ctx, TARGET_CTX_SIZE) || fail("connection closed"));
}
//--------------------------------------------------------------------------------------------------
// Request
// Desc		: 動いているプログラムからのリクエストを処理する
// Param	: 番号
// Return	: 成功なら true（ファイルの操作の失敗は、プログラムに知らせるだけで、true）
//--------------------------------------------------------------------------------------------------
bool Target::Request(u8 no)
{
	u8 b;
	switch (no) {
	case REQ_PUTSTR:
		return (RecvString(&mText));
	case REQ_PUTCHAR:
		if (!Recv(&b, 1)) {
			return (false);
		}
		mText.push_back((char)b);
		return (true);
	case REQ_FOPEN:
		return (RequestOpen());
	case REQ_FCLOSE:
		if (!Recv(&b, 1)) {
			return (false);
		}
		mFiles.close(b);
		return (true);
	case REQ_FREAD:
		return (RequestRead());
	case REQ_FWRITE:
		return (RequestWrite());
	case REQ_FSEEK:
		return (RequestSeek());
	case REQ_NOP:
		return (true);
	case REQ_GETERROR:
		return (SendWord(mFiles.error()));
	default:
		break;
	}
	char message[64];
	snprintf(message, sizeof(message), "unsupported request (%02X) from the program", no);
	return (fail(message));
}
//--------------------------------------------------------------------------------------------------
// RequestOpen
// Desc		: ファイルを開く。ファイル名とモードを受けて、ファイル番号（失敗は 0xFF）を返す
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::RequestOpen()
{
	std::string name;
	std::string mode;
	if (!RecvString(&name) || !RecvString(&mode)) {
		return (false);
	}
	u8 fh = (u8)mFiles.open(name, mode);
	return (mLink->send(&fh, 1) || fail("connection closed"));
}
//--------------------------------------------------------------------------------------------------
// RequestRead
// Desc		: ファイルを読む。読めた長さに関係なく、求められた長さのデータ（足りない分は 0）と、結果を返す
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::RequestRead()
{
	u8 fh;
	u32 rest;
	if (!Recv(&fh, 1) || !RecvWord(&rest)) {
		return (false);
	}
	s32 total = 0;
	bool isEnd = false;
	u8 buf[FILE_BLOCK_SIZE];
	while (rest != 0) {
		u32 size = (rest > sizeof(buf)) ? (u32)sizeof(buf) : rest;
		memset(buf, 0, size);
		if (!isEnd) {
			s32 n = mFiles.read(fh, buf, size);
			isEnd = (n < (s32)size);
			total = (n < 0) ? -1 : (total + n);
		}
		if (!mLink->send(buf, size)) {
			return (fail("connection closed"));
		}
		rest -= size;
	}
	return (SendWord((u32)total));
}
//--------------------------------------------------------------------------------------------------
// RequestWrite
// Desc		: ファイルに書く。データを受けて、結果を返す。書けなくなっても、データは最後まで受ける
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::RequestWrite()
{
	u8 fh;
	u32 rest;
	if (!Recv(&fh, 1) || !RecvWord(&rest)) {
		return (false);
	}
	s32 total = 0;
	bool isEnd = false;
	u8 buf[FILE_BLOCK_SIZE];
	while (rest != 0) {
		u32 size = (rest > sizeof(buf)) ? (u32)sizeof(buf) : rest;
		if (!Recv(buf, size)) {
			return (false);
		}
		if (!isEnd) {
			s32 n = mFiles.write(fh, buf, size);
			isEnd = (n < (s32)size);
			total = (n < 0) ? -1 : (total + n);
		}
		rest -= size;
	}
	return (SendWord((u32)total));
}
//--------------------------------------------------------------------------------------------------
// RequestSeek
// Desc		: ファイルの位置を動かす。番号、位置、基準を受けて、結果を返す
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::RequestSeek()
{
	u8 fh;
	u32 pos;
	u8 from;
	if (!Recv(&fh, 1) || !RecvWord(&pos) || !Recv(&from, 1)) {
		return (false);
	}
	return (SendWord((u32)mFiles.seek(fh, (s32)pos, from)));
}

}	// db
}	// c62dev
