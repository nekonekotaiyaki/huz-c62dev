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
		c62dev::lk::printBanner(stderr);
		c62dev::lk::printUsage(stderr, "huzlk");
		return (1);
	}
	return (c62dev::lk::run(&args, stdout, stderr));
}
