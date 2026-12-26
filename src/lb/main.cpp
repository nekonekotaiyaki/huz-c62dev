//--------------------------------------------------------------------------------------------------
// File		: main.cpp
// Desc		: huzlib（ライブラリアン）の入り口
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include <vector>
#include "lbrun.h"

int main(int argc, char **argv)
{
	std::vector<std::string> args;
	for (int i = 1; i < argc; i++) {
		args.push_back(argv[i]);
	}
	return (c62dev::lb::run(&args, stdout, stderr));
}
