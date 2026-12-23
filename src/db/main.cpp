//--------------------------------------------------------------------------------------------------
// File		: main.cpp
// Desc		: huzdb のエントリー
//--------------------------------------------------------------------------------------------------
#include "command.h"
#include "huzlink.h"
#include "version.h"
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <iostream>

using namespace c62dev::db;

//--------------------------------------------------------------------------------------------------
// OnInterrupt
// Desc		: CTRL+C のシグナル
// Param	: シグナル番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void OnInterrupt(int)
{
	signal(SIGINT, OnInterrupt);		// Windows では、1回ごとに元に戻るため 
	Command::interrupt();
}
//--------------------------------------------------------------------------------------------------
// PrintUsage
// Desc		: 使い方を表示する
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void PrintUsage()
{
	fprintf(stderr, "Usage: huzdb [options]\n");
	fprintf(stderr, "\t-p port\t\thuz debugger port (default %d)\n", HUZLINK_PORT_DEFAULT);
	fprintf(stderr, "\t-c commands\texecute commands and quit\n");
}
//--------------------------------------------------------------------------------------------------
// main
// Desc		: エントリー
// Param	: 引数の数
//			: 引数
// Return	: 終了コード。-c のコマンドが失敗したら 1
//--------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
	u32 port = HUZLINK_PORT_DEFAULT;
	bool once = false;
	std::string commands;
	for (int i = 1; i < argc; i++) {
		if ((strcmp(argv[i], "-p") == 0) && (i + 1 < argc)) {
			char *end;
			unsigned long v = strtoul(argv[++i], &end, 10);
			if ((*end != '\0') || (v == 0) || (v > 65535)) {
				fprintf(stderr, "huzdb: illegal port: %s\n", argv[i]);
				return (1);
			}
			port = (u32)v;
		}
		else if ((strcmp(argv[i], "-c") == 0) && (i + 1 < argc)) {
			once = true;
			commands = argv[++i];
		}
		else {
			PrintUsage();
			return (1);
		}
	}

	HuzLink link;
	std::string err;
	if (!link.open(port, &err)) {
		fprintf(stderr, "huzdb: %s\n", err.c_str());
		return (1);
	}
	Target target(&link);
	Command command(&target, stdout);
	signal(SIGINT, OnInterrupt);

	if (once) {
		bool ok = !command.execute(commands) || !command.failed();
		command.execute("q");
		return (ok ? 0 : 1);
	}

	printf("HUZDB Version %d.%d %s\n", HUZDB_VERSION_MAJOR, HUZDB_VERSION_MINOR, HUZDB_COPYRIGHT);
	for (;;) {
		printf("-");
		fflush(stdout);
		std::string line;
		if (!std::getline(std::cin, line)) {
			// 入力待ちでの CTRL+C は、終了しない（Windows では、読み込みが失敗する） 
			if (!Command::takeInterrupt()) {
				command.execute("q");
				break;
			}
			std::cin.clear();
			clearerr(stdin);
			printf("\n");
			continue;
		}
		if (!command.execute(line)) {
			break;
		}
		fflush(stdout);
	}
	return (0);
}
