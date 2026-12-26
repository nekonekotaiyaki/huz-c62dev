//--------------------------------------------------------------------------------------------------
// File		: main.cpp
// Desc		: huzas（アセンブラ）の入り口
//--------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string>
#include <vector>
#include "asrun.h"
#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif


//--------------------------------------------------------------------------------------------------
// main
// Desc		: エントリ 
// Param	: 
// Return	: 
//--------------------------------------------------------------------------------------------------
int main(int argc, char **argv)
{
#if defined(_WIN32)
	// -s で読むソースの改行と Ctrl-Z は、アセンブラが処理する 
	_setmode(_fileno(stdin), _O_BINARY);
#endif
	std::vector<std::string> args;
	for (int i = 1; i < argc; i++) {
		args.push_back(argv[i]);
	}
	if (args.empty()) {
		c62dev::as::printBanner(stderr);
		c62dev::as::printUsage(stderr, "huzas");
		return (1);
	}
	return (c62dev::as::run(&args, stdin, stdout, stderr));
}
