//--------------------------------------------------------------------------------------------------
// File		: huzlink.cpp
// Desc		: huz との通信路。OS による違いは、このファイルの中だけに置く
//--------------------------------------------------------------------------------------------------
#include "huzlink.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define	NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <string.h>
#include <chrono>
#include <cstddef>

#ifdef _WIN32
typedef SOCKET	OSSOCKET;
#define	OS_SEND_FLAGS	(0)
#else
typedef int		OSSOCKET;
#define	OS_SEND_FLAGS	(MSG_NOSIGNAL)		// 相手が切ったときに、シグナルで終了しないように
#endif

#define	NO_SOCKET		(-1)
#define	HEADER_SIZE		(5)
#define	PAYLOAD_MAX		(65536)
#define	MSG_HELLO		(0x00)
#define	MSG_DATA		(0x01)
#define	MSG_BREAK		(0x02)
#define	MSG_RESET		(0x03)
#define	MSG_RUN			(0x04)
#define	HELLO_TEXT		"HUZDBG"
#define	HELLO_VERSION	(2)
#define	REPLY_TIMEOUT	(3000)		// 名乗り、リセットの完了を待つ時間（ミリ秒）
#define	WAIT_STEP		(100)

namespace c62dev {
namespace db {

//--------------------------------------------------------------------------------------------------
// GetTime
// Desc		: 時間を計るための時刻
// Param	: なし
// Return	: 時刻（ミリ秒）
//--------------------------------------------------------------------------------------------------
static s64 GetTime()
{
	using namespace std::chrono;
	return ((s64)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
//--------------------------------------------------------------------------------------------------
// HuzLink
// Desc		: コンストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
HuzLink::HuzLink()
{
	mSock = NO_SOCKET;
	mStarted = false;
	mHello = false;
	mLost = false;
	mResetDone = false;
}
//--------------------------------------------------------------------------------------------------
// ~HuzLink
// Desc		: デストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
HuzLink::~HuzLink()
{
	close();
}
//--------------------------------------------------------------------------------------------------
// open
// Desc		: huz につなぐ
// Param	: ポート番号
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HuzLink::open(u32 port, std::string *err)
{
	close();
#ifdef _WIN32
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
		*err = "cannot start network";
		return (false);
	}
#endif
	mStarted = true;

	mSock = (s64)::socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons((u16)port);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if ((mSock == NO_SOCKET) || (::connect((OSSOCKET)mSock, (const sockaddr *)&addr, sizeof(addr)) != 0)) {
		*err = "cannot connect to huz (127.0.0.1:" + std::to_string(port) + ")";
		close();
		return (false);
	}
	int on = 1;
	setsockopt((OSSOCKET)mSock, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof(on));

	s64 limit = GetTime() + REPLY_TIMEOUT;
	while (!mHello && (GetTime() < limit)) {
		if (Receive(WAIT_STEP) < 0) {
			*err = "connection closed (huz is used by another debugger, not a huz port, or huz and huzdb are different versions)";
			close();
			return (false);
		}
	}
	if (!mHello) {
		*err = "no answer from huz";
		close();
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// close
// Desc		: 切る
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void HuzLink::close()
{
	if (mSock != NO_SOCKET) {
#ifdef _WIN32
		closesocket((OSSOCKET)mSock);
#else
		::close((OSSOCKET)mSock);
#endif
		mSock = NO_SOCKET;
	}
	if (mStarted) {
#ifdef _WIN32
		WSACleanup();
#endif
		mStarted = false;
	}
	mRaw.clear();
	mData.clear();
	mHello = false;
	mLost = false;
	mResetDone = false;
}
//--------------------------------------------------------------------------------------------------
// send
// Desc		: ボードへ送る
// Param	: データ
//			: バイト数
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HuzLink::send(const u8 *data, u32 size)
{
	while (size != 0) {
		u32 n = (size > PAYLOAD_MAX) ? PAYLOAD_MAX : size;
		if (!SendPacket(MSG_DATA, data, n)) {
			return (false);
		}
		data += n;
		size -= n;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// recv
// Desc		: ボードから受け取る
// Param	: 格納先
//			: 格納先の大きさ
//			: 待つ時間（ミリ秒）
// Return	: 受け取ったバイト数。0 は時間切れ、-1 は切れた
//--------------------------------------------------------------------------------------------------
s32 HuzLink::recv(u8 *data, u32 size, u32 timeout)
{
	// 1つのパケットが、分かれて届くことがある。受け取れても、データがそろうまでは待ち続ける 
	s64 limit = GetTime() + timeout;
	s64 rest = timeout;
	while (mData.empty()) {
		s32 r = Receive((u32)rest);
		if ((r < 0) && mData.empty()) {
			return (-1);
		}
		// CTRL+C のシグナルで、待ちが途中で終わることもある（r は 0）。時間が来るまでは続ける 
		rest = limit - GetTime();
		if (rest <= 0) {
			if (r == 0) {
				break;
			}
			rest = 0;
		}
	}
	u32 n = 0;
	while ((n < size) && !mData.empty()) {
		data[n++] = mData.front();
		mData.pop_front();
	}
	return ((s32)n);
}
//--------------------------------------------------------------------------------------------------
// startProgram
// Desc		: 次に送るもので、プログラムが動き始めることを知らせる
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HuzLink::startProgram()
{
	return (SendPacket(MSG_RUN, nullptr, 0));
}
//--------------------------------------------------------------------------------------------------
// breakProgram
// Desc		: ボード上のプログラムを止める
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HuzLink::breakProgram()
{
	return (SendPacket(MSG_BREAK, nullptr, 0));
}
//--------------------------------------------------------------------------------------------------
// resetBoard
// Desc		: リセットして、終わるまで待つ
// Param	: なし
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HuzLink::resetBoard()
{
	mResetDone = false;
	if (!SendPacket(MSG_RESET, nullptr, 0)) {
		return (false);
	}
	s64 limit = GetTime() + REPLY_TIMEOUT;
	while (!mResetDone && (GetTime() < limit)) {
		if (Receive(WAIT_STEP) < 0) {
			return (false);
		}
	}
	return (mResetDone);
}
//--------------------------------------------------------------------------------------------------
// isConnected
// Desc		: つながっているか
// Param	: なし
// Return	: つながっているなら true。送るか受け取るときに、切れたことが分かると false になる
//--------------------------------------------------------------------------------------------------
bool HuzLink::isConnected() const
{
	return ((mSock != NO_SOCKET) && !mLost);
}
//--------------------------------------------------------------------------------------------------
// private
//--------------------------------------------------------------------------------------------------
// SendPacket
// Desc		: huz へ、1つ送る
// Param	: 種類
//			: 中身。なければ nullptr
//			: 中身のバイト数
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HuzLink::SendPacket(u32 type, const u8 *data, u32 size)
{
	std::vector<u8> b(HEADER_SIZE + (size_t)size);
	b[0] = (u8)type;
	b[1] = (u8)size;
	b[2] = (u8)(size >> 8);
	b[3] = (u8)(size >> 16);
	b[4] = (u8)(size >> 24);
	if (size != 0) {
		memcpy(b.data() + HEADER_SIZE, data, size);
	}
	return (SendAll(b.data(), b.size()));
}
//--------------------------------------------------------------------------------------------------
// SendAll
// Desc		: 全部送り終わるまで送る
// Param	: データ
//			: バイト数
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool HuzLink::SendAll(const u8 *data, size_t size)
{
	if (mSock == NO_SOCKET) {
		return (false);
	}
	while (size != 0) {
		int n = (int)::send((OSSOCKET)mSock, (const char *)data, (int)size, OS_SEND_FLAGS);
#ifndef _WIN32
		if ((n < 0) && (errno == EINTR)) {
			continue;
		}
#endif
		if (n <= 0) {
			mLost = true;
			return (false);
		}
		data += n;
		size -= (size_t)n;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Receive
// Desc		: 届くまで待って、受け取って、解釈する
// Param	: 待つ時間（ミリ秒）
// Return	: 1 は受け取った、0 は時間切れ、-1 は切れた（相手がおかしい場合も）
//--------------------------------------------------------------------------------------------------
s32 HuzLink::Receive(u32 timeout)
{
	if (mSock == NO_SOCKET) {
		return (-1);
	}
	fd_set fds;
	FD_ZERO(&fds);
	FD_SET((OSSOCKET)mSock, &fds);
	timeval tv;
	tv.tv_sec = (long)(timeout / 1000);
	tv.tv_usec = (long)(timeout % 1000) * 1000;
	int r = ::select((int)mSock + 1, &fds, nullptr, nullptr, &tv);
	if (r == 0) {
		return (0);
	}
	if (r < 0) {
#ifndef _WIN32
		if (errno == EINTR) {
			return (0);			// CTRL+C など。呼び出し側に戻す 
		}
#endif
		mLost = true;
		return (-1);
	}
	u8 buf[16384];
	int n = (int)::recv((OSSOCKET)mSock, (char *)buf, sizeof(buf), 0);
	if (n <= 0) {
		mLost = true;
		return (-1);
	}
	mRaw.insert(mRaw.end(), buf, buf + n);
	if (!Parse()) {
		mLost = true;
		return (-1);
	}
	return (1);
}
//--------------------------------------------------------------------------------------------------
// Parse
// Desc		: 届いたものを、そろっている分だけ解釈する
// Param	: なし
// Return	: 知らない形が来たら false
//--------------------------------------------------------------------------------------------------
bool HuzLink::Parse()
{
	size_t pos = 0;
	while (mRaw.size() - pos >= HEADER_SIZE) {
		const u8 *p = mRaw.data() + pos;
		u32 size = (u32)p[1] | ((u32)p[2] << 8) | ((u32)p[3] << 16) | ((u32)p[4] << 24);
		if ((size > PAYLOAD_MAX) || (p[0] == MSG_BREAK) || (p[0] > MSG_RESET) || (!mHello && (p[0] != MSG_HELLO))) {
			return (false);
		}
		if (mRaw.size() - pos - HEADER_SIZE < size) {
			break;
		}
		const u8 *d = p + HEADER_SIZE;
		switch (p[0]) {
		case MSG_HELLO:
			if ((size != sizeof(HELLO_TEXT)) || (memcmp(d, HELLO_TEXT, sizeof(HELLO_TEXT) - 1) != 0) ||
				(d[sizeof(HELLO_TEXT) - 1] != HELLO_VERSION)) {
				return (false);
			}
			mHello = true;
			break;
		case MSG_DATA:
			mData.insert(mData.end(), d, d + size);
			break;
		default:
			// リセットの完了。それより前のデータは、リセット前のもの 
			mData.clear();
			mResetDone = true;
			break;
		}
		pos += HEADER_SIZE + (size_t)size;
	}
	mRaw.erase(mRaw.begin(), mRaw.begin() + (std::ptrdiff_t)pos);
	return (true);
}

}	// db
}	// c62dev
