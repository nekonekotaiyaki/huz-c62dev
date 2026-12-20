//--------------------------------------------------------------------------------------------------
// File		: mapfile.cpp
// Desc		: マップファイルとシンボルファイル
//--------------------------------------------------------------------------------------------------
#include "mapfile.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>

using namespace c62dev::hufile;

namespace c62dev {
namespace lk {

//--------------------------------------------------------------------------------------------------
// Printf
// Desc		: 書式つきで文字列に足す
//--------------------------------------------------------------------------------------------------
static void Add(std::string *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void Add(std::string *s, const char *fmt, ...)
{
	char buf[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	*s += buf;
}
//--------------------------------------------------------------------------------------------------
// ByValue
// Desc		: 値の小さい順（符号なし）。同じ値は元の並び（公開シンボル、特殊シンボルの順。実物のマップと同じ）
//--------------------------------------------------------------------------------------------------
static bool ByValue(const LKINFOSYMBOL *a, const LKINFOSYMBOL *b)
{
	return (a->value < b->value);
}
static bool ByName(const LKINFOSYMBOL *a, const LKINFOSYMBOL *b)
{
	return (a->name < b->name);
}
//--------------------------------------------------------------------------------------------------
// AddTable
// Desc		: シンボル表を足す
//--------------------------------------------------------------------------------------------------
static void AddTable(std::string *s, const char *title, const std::vector<const LKINFOSYMBOL *> *list)
{
	Add(s, "### symbol table by %s ###\r\n", title);
	for (size_t i = 0; i < list->size(); i++) {
		const LKINFOSYMBOL *y = (*list)[i];
		if (y->gp) {
			Add(s, "%08X/%06X/%02X:%s\r\n", y->value, y->address & 0xFFFFFFu, y->file, y->name.c_str());
		}
		else {
			Add(s, "%08X:%02X:%s\r\n", y->value, y->file, y->name.c_str());
		}
	}
}
//--------------------------------------------------------------------------------------------------
// makeMap
//--------------------------------------------------------------------------------------------------
std::vector<u8> makeMap(const LKINFO *info, const HUFILE *ex)
{
	std::string s;
	for (size_t i = 0; i < info->modules.size(); i++) {
		const LKINFOMODULE *m = &info->modules[i];
		Add(&s, "%s\r\n", m->name.c_str());
		for (size_t k = 0; k < m->segments.size(); k++) {
			const LKINFOSEG *g = &m->segments[k];
			Add(&s, "\t%-16s%08X\t%08X\t(%08X)\r\n", g->name.c_str(), g->start, g->end, g->size);
		}
	}
	Add(&s, "All\r\n");
	for (size_t i = 0; i < ex->segments.size(); i++) {
		const HUSEGMENT *g = &ex->segments[i];
		if (g->size == 0) {
			continue;
		}
		Add(&s, "\t%-16s%08X\t%08X\t(%08X)\t%08X\r\n", g->name.c_str(), g->address, g->address + g->size - 1, g->size, g->address);
	}
	Add(&s, "\r\n");

	std::vector<const LKINFOSYMBOL *> list;
	for (size_t i = 0; i < info->symbols.size(); i++) {
		list.push_back(&info->symbols[i]);
	}
	std::stable_sort(list.begin(), list.end(), ByValue);
	AddTable(&s, "value", &list);
	Add(&s, "\r\n");
	std::sort(list.begin(), list.end(), ByName);
	AddTable(&s, "name", &list);
	return (std::vector<u8>(s.begin(), s.end()));
}
//--------------------------------------------------------------------------------------------------
// makeSymbolFile
//--------------------------------------------------------------------------------------------------
std::vector<u8> makeSymbolFile(const LKINFO *info)
{
	std::vector<u8> out;
	const char id[] = { 'H', 'U', '0', '1', 'S', 'Y', 'M', 0x1A };
	out.insert(out.end(), id, id + sizeof(id));
	out.insert(out.end(), 8, 0);
	std::vector<const LKINFOSYMBOL *> list;
	for (size_t i = 0; i < info->symbols.size(); i++) {
		list.push_back(&info->symbols[i]);
	}
	std::stable_sort(list.begin(), list.end(), ByValue);
	for (size_t i = 0; i < list.size(); i++) {
		const LKINFOSYMBOL *y = list[i];
		size_t n = y->name.size();
		if (n > 250) {
			n = 250;
		}
		out.push_back((u8)(4 + 1 + n));
		out.push_back((u8)y->value);
		out.push_back((u8)(y->value >> 8));
		out.push_back((u8)(y->value >> 16));
		out.push_back((u8)(y->value >> 24));
		out.push_back((u8)y->file);
		out.insert(out.end(), y->name.begin(), y->name.begin() + n);
	}
	out.push_back(0);
	return (out);
}

}	// lk
}	// c62dev
