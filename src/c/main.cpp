//--------------------------------------------------------------------------------------------------
// File		: main.cpp
// Desc		: huzc（C コンパイラ）の入り口
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include <vector>
#include "crun.h"

int main(int argc, char **argv)
{
	std::vector<std::string> args;
	for (int i = 1; i < argc; i++) {
		args.push_back(argv[i]);
	}
	return (c62dev::c::run(&args, stdout, stderr));
}
