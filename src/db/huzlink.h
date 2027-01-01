//--------------------------------------------------------------------------------------------------
// File		: huzlink.h
// Desc		: huz（エミュレータ）との通信路。TCP（Windows、Linux 共通）
//
// 出典: huz-c62emu の docs/debug-protocol.md（版 2）
//   形は、種類(1バイト)、長さ(4バイト、下位が先)、中身
//   0x00 HELLO（huz から。"HUZDBG" と版）、0x01 DATA、0x02 BREAK、0x03 RESET（要求と完了）、
//   0x04 RUN（次の DATA で、プログラムが動き始める）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_HUZLINK_H__
#define	__C62DEV_DB_HUZLINK_H__

#include "link.h"
#include <deque>
#include <string>
#include <vector>

#define	HUZLINK_PORT_DEFAULT	(6273)

namespace c62dev {
namespace db {

class HuzLink : public ILink {
public:
	HuzLink();
	virtual ~HuzLink();

	// つなぐ（127.0.0.1 の port）。名乗りを確かめる
	bool open(u32 port, std::string *err);
	void close();

	// ILink
	virtual bool send(const u8 *data, u32 size) override;
	virtual s32 recv(u8 *data, u32 size, u32 timeout) override;
	virtual bool startProgram() override;
	virtual bool breakProgram() override;
	virtual bool resetBoard() override;
	virtual bool isConnected() const override;

private:
	// コピー禁止 
	HuzLink(const HuzLink &);
	HuzLink &operator=(const HuzLink &);

	bool SendPacket(u32 type, const u8 *data, u32 size);
	bool SendAll(const u8 *data, size_t size);
	s32 Receive(u32 timeout);
	bool Parse();

	s64				mSock;		// OS の型をヘッダーに出さないため、整数で持つ（-1 は、なし）
	bool			mStarted;	// OS の通信機能を使い始めたか（Windows だけで意味がある）
	std::vector<u8>	mRaw;		// 届いて、まだ解釈していないもの
	std::deque<u8>	mData;		// DATA の中身
	bool			mHello;
	bool			mLost;		// 通信が切れた（相手がおかしい場合も）
	bool			mResetDone;
};

}	// db
}	// c62dev

#endif	// __C62DEV_DB_HUZLINK_H__
