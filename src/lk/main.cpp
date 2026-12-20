//--------------------------------------------------------------------------------------------------
// File		: main.cpp
// Desc		: huzlk（リンカー）の入り口
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include <vector>
#include "lkrun.h"

int main(int argc, char **argv)
{
	std::vector<std::string> args;
	for (int i = 1; i < argc; i++) {
		args.push_back(argv[i]);
	}
	if (args.empty()) {
		fprintf(stderr, "使い方: huzlk [スイッチ] ファイル名...\n");
		fprintf(stderr, "  -o 出力.ex  -p セグメント,アドレス[,サイズ]  / セグメント:アドレス  -l フォルダー  -v  -I  @ファイル名\n");
		return (1);
	}
	return (c62dev::lk::run(&args, stdout, stderr));
}
