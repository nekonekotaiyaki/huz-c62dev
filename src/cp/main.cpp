//--------------------------------------------------------------------------------------------------
// File		: main.cpp
// Desc		: huzcp（C のプリプロセッサ）の入り口
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include <vector>
#include "cprun.h"

int main(int argc, char **argv)
{
	std::vector<std::string> args;
	for (int i = 1; i < argc; i++) {
		args.push_back(argv[i]);
	}
	return (c62dev::cp::run(&args, stdout, stderr));
}
