//--------------------------------------------------------------------------------------------------
// File		: main.cpp
// Desc		: huzcc（コンパイラドライバ）の入り口
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include <vector>
#include "ccrun.h"

int main(int argc, char **argv)
{
	std::vector<std::string> args;
	for (int i = 1; i < argc; i++) {
		args.push_back(argv[i]);
	}
	return (c62dev::cc::run(&args, stdout, stderr));
}
