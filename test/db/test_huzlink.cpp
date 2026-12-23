//--------------------------------------------------------------------------------------------------
// File		: test_huzlink.cpp
// Desc		: huz との通信路のテスト。相手は、わざと1バイトずつ送る、にせものの huz
//--------------------------------------------------------------------------------------------------
#include "db/huzlink.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define	NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET		OSSOCKET;
typedef int			OSSOCKLEN;
#define	CloseSocket	closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int			OSSOCKET;
typedef socklen_t	OSSOCKLEN;
#define	CloseSocket	::close
#endif
#include <stdio.h>
#include <string.h>
#include <chrono>
#include <string>
#include <thread>

using namespace c62dev::db;

static int gFail = 0;
static int gCount = 0;

#define	CHECK(cond)	do { gCount++; if (!(cond)) { gFail++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void SendSlow(OSSOCKET s, const char *data, int size)
{
	for (int i = 0; i < size; i++) {
		::send(s, data + i, 1, 0);
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
}

// 名乗り、命令が来たら DATA、リセットの要求が来たら完了を返す。最後は、相手が切るまで待つ
static void FakeHuz(OSSOCKET listener)
{
	OSSOCKET s = ::accept(listener, nullptr, nullptr);
	int on = 1;
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof(on));
	SendSlow(s, "\x00\x07\x00\x00\x00HUZDBG\x01", 12);
	char type;
	while (::recv(s, &type, 1, 0) == 1) {
		char rest[4];
		for (int i = 0; i < 4; i++) {
			::recv(s, rest + i, 1, 0);
		}
		if (type == 2) {
			SendSlow(s, "\x01\x03\x00\x00\x00" "ABC", 8);
		}
		else {
			SendSlow(s, "\x03\x00\x00\x00\x00", 5);
		}
	}
	CloseSocket(s);
}

static void testSlow()
{
	OSSOCKET listener = ::socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	OSSOCKLEN len = sizeof(addr);
	bool ready = (::bind(listener, (const sockaddr *)&addr, sizeof(addr)) == 0) && (::listen(listener, 1) == 0) &&
		(::getsockname(listener, (sockaddr *)&addr, &len) == 0);
	CHECK(ready);
	if (!ready) {
		return;
	}
	std::thread huz(FakeHuz, listener);

	HuzLink link;
	std::string err;
	CHECK(link.open(ntohs(addr.sin_port), &err));

	// 分かれて届いても、時間切れ（0）にならない
	u8 buf[8];
	CHECK(link.breakProgram());
	CHECK(link.recv(buf, sizeof(buf), 3000) == 3);
	CHECK(memcmp(buf, "ABC", 3) == 0);

	// 何も来なければ、時間切れ。指定した時間は待つ
	auto start = std::chrono::steady_clock::now();
	CHECK(link.recv(buf, sizeof(buf), 100) == 0);
	CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(80));

	CHECK(link.resetBoard());
	link.close();
	huz.join();
	CloseSocket(listener);
}

int main(void)
{
#ifdef _WIN32
	WSADATA wsa;
	WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
	testSlow();
#ifdef _WIN32
	WSACleanup();
#endif
	printf("%d checks, %d failed\n", gCount, gFail);
	return (gFail == 0 ? 0 : 1);
}
