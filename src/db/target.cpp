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

#define	CTX_PSW			(0x90)
#define	CTX_PIR			(0x94)
#define	CTX_PC			(0xA4)
#define	RUN_PSW			(0x1000)		// 割り込み禁止で始める

// プログラムからのリクエスト
#define	REQ_FIRST		(0x80)
#define	REQ_PUTSTR		(0x80)
#define	REQ_PUTCHAR		(0x81)
#define	REQ_NOP			(0x88)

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
// Desc		: 止まった理由の表示
// Param	: 実行ステータス（PIO.TXT）
// Return	: 文字列
//--------------------------------------------------------------------------------------------------
std::string statusText(u32 status)
{
	switch (status) {
	case 0x01:	return ("key break");
	case 0x02:	return ("trace");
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
			return (Fail("connection closed"));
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
	if (!stop() || !SendCommand(CMD_CTX_READ) || !Recv(ctx, sizeof(ctx))) {
		return (false);
	}
	for (u32 i = 0; i < TARGET_REG_COUNT; i++) {
		regs->r[i] = GetWord(ctx + i * 4);
	}
	regs->psw = GetWord(ctx + CTX_PSW);
	regs->pir = GetWord(ctx + CTX_PIR);
	regs->pc = GetWord(ctx + CTX_PC);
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
// prepare
// Desc		: 次に再開したとき、指定したアドレスから動くようにする
// Param	: アドレス
//			: スタックポインタ。変えないなら nullptr
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::prepare(u32 address, const u32 *sp)
{
	u8 ctx[TARGET_CTX_SIZE];
	if (!stop() || !SendCommand(CMD_CTX_READ) || !Recv(ctx, sizeof(ctx)) || !SendCommand(CMD_BEFORE_RUN)) {
		return (false);
	}
	PutWord(ctx + CTX_PC, address);
	PutWord(ctx + CTX_PSW, RUN_PSW);
	if (sp != nullptr) {
		PutWord(ctx + TARGET_REG_SP * 4, *sp);
	}
	if (!SendCommand(CMD_CTX_WRITE)) {
		return (false);
	}
	if (!mLink->send(ctx, sizeof(ctx))) {
		return (Fail("connection closed"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 指定したアドレスから実行する
// Param	: アドレス
//			: スタックポインタ。変えないなら nullptr
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::run(u32 address, const u32 *sp)
{
	return (prepare(address, sp) && resume());
}
//--------------------------------------------------------------------------------------------------
// resume
// Desc		: 止まった所から続ける
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::resume()
{
	if (!stop() || !SendCommand(CMD_GO)) {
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
		return (Fail("connection closed"));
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
// requestBreak
// Desc		: ブレークを送る
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::requestBreak()
{
	if (!mLink->breakProgram()) {
		return (Fail("connection closed"));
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
	if (!mLink->resetBoard()) {
		return (Fail("cannot reset"));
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
// private
//--------------------------------------------------------------------------------------------------
// Fail
// Desc		: 失敗の理由を覚えて、false を返す
// Param	: 理由
// Return	: false
//--------------------------------------------------------------------------------------------------
bool Target::Fail(const std::string &message)
{
	mError = message;
	return (false);
}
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
		return (Fail("connection closed"));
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
		return (Fail("connection closed"));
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
			return (Fail("connection closed"));
		}
		if (n == 0) {
			// ずれたかもしれないので、次は止めるところから 
			mStopped = false;
			return (Fail("no answer from the ROM monitor (try rst)"));
		}
		data += n;
		size -= (u32)n;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Request
// Desc		: 動いているプログラムからのリクエストを処理する
// Param	: 番号
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Target::Request(u8 no)
{
	switch (no) {
	case REQ_PUTSTR:
		{
			u8 head[4];
			if (!Recv(head, sizeof(head))) {
				return (false);
			}
			// 長さがおかしくても、一度に場所を取らないように、少しずつ受ける 
			u8 buf[256];
			for (u32 rest = GetWord(head); rest != 0;) {
				u32 n = (rest > sizeof(buf)) ? (u32)sizeof(buf) : rest;
				if (!Recv(buf, n)) {
					return (false);
				}
				mText.append((const char *)buf, n);
				rest -= n;
			}
			return (true);
		}
	case REQ_PUTCHAR:
		{
			u8 c;
			if (!Recv(&c, 1)) {
				return (false);
			}
			mText.push_back((char)c);
			return (true);
		}
	case REQ_NOP:
		return (true);
	default:
		break;
	}
	char message[64];
	snprintf(message, sizeof(message), "unsupported request (%02X) from the program", no);
	return (Fail(message));
}

}	// db
}	// c62dev
