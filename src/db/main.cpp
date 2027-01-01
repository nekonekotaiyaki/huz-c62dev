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
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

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
	fprintf(stderr, "Usage: huzdb [options] [@command_file] [\"command\"...]\n");
	fprintf(stderr, "\t-p port   huz debugger port (default %d)\n", HUZLINK_PORT_DEFAULT);
}
//--------------------------------------------------------------------------------------------------
// ReadCommandFile
// Desc		: コマンドファイルを読む
// Param	: パス
//			: 行の格納先（後ろに足す）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ReadCommandFile(const char *path, std::vector<std::string> *lines)
{
	std::ifstream f(path);
	if (!f) {
		fprintf(stderr, "huzdb: %s: No such file or directory\n", path);
		return (false);
	}
	std::string line;
	while (std::getline(f, line)) {
		// MS-DOS のエディターは、終わりに 0x1A を付けることがある。その後ろは読まない 
		size_t end = line.find('\x1A');
		if (end != std::string::npos) {
			lines->push_back(line.substr(0, end));
			break;
		}
		lines->push_back(line);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// main
// Desc		: エントリー。引数のコマンドを実行してから、キーボードのコマンドを待つ（FXDB と同じ）
// Param	: 引数の数
//			: 引数
// Return	: 終了コード。引数のコマンドのどれかが失敗するか、通信が切れたら 1
//--------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
	u32 port = HUZLINK_PORT_DEFAULT;
	std::vector<std::string> commands;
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
		else if (argv[i][0] == '-') {
			PrintUsage();
			return (1);
		}
		else if (argv[i][0] == '@') {
			if (!ReadCommandFile(argv[i] + 1, &commands)) {
				return (1);
			}
		}
		else {
			commands.push_back(argv[i]);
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

	printf("HUZDB Version %d.%d %s\n", HUZDB_VERSION_MAJOR, HUZDB_VERSION_MINOR, HUZDB_COPYRIGHT);

	int result = 0;
	for (const auto &c : commands) {
		bool isContinue = command.execute(c);
		fflush(stdout);
		if (command.failed()) {
			result = 1;
		}
		if (!isContinue) {
			return (result);
		}
	}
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
			if (!target.isConnected()) {
				result = 1;
			}
			break;
		}
		fflush(stdout);
	}
	return (result);
}
