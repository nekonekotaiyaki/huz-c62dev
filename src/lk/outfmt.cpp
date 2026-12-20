//--------------------------------------------------------------------------------------------------
// File		: outfmt.cpp
// Desc		: .ex 以外の出力形式（bin、bx、mot、hex）
//--------------------------------------------------------------------------------------------------
#include "outfmt.h"
#include <stdio.h>
#include <string.h>

using namespace c62dev::hufile;

namespace c62dev {
namespace lk {

//--------------------------------------------------------------------------------------------------
// SetError
// Desc		: エラーメッセージを入れて false を返す
//--------------------------------------------------------------------------------------------------
static bool SetError(std::string *err, const std::string &msg)
{
	if (err != nullptr) {
		*err = msg;
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// HasData
// Desc		: 出力するセグメントか（bss でなく、大きさがある）
//--------------------------------------------------------------------------------------------------
static bool HasData(const HUSEGMENT *s)
{
	return (!(s->flags & HUSEG_FLAG_BSS) && (s->size != 0) && (s->data.size() == s->size));
}
//--------------------------------------------------------------------------------------------------
// AddLine
// Desc		: 文字列に、行を足す（CR LF）
//--------------------------------------------------------------------------------------------------
static void AddLine(std::vector<u8> *out, const std::string &line)
{
	out->insert(out->end(), line.begin(), line.end());
	out->push_back('\r');
	out->push_back('\n');
}
//--------------------------------------------------------------------------------------------------
// Hex2
// Desc		: 16進数2桁（大文字）
//--------------------------------------------------------------------------------------------------
static void Hex2(std::string *s, u32 v)
{
	char buf[4];
	snprintf(buf, sizeof(buf), "%02X", v & 0xFF);
	*s += buf;
}
//--------------------------------------------------------------------------------------------------
// MakeBin
// Desc		: bin。最低アドレスから最高アドレスの次まで。隙間は 0xFF
//--------------------------------------------------------------------------------------------------
static bool MakeBin(const HUFILE *ex, std::vector<u8> *out, std::string *err)
{
	bool found = false;
	u64 lo = 0;
	u64 hi = 0;
	for (size_t i = 0; i < ex->segments.size(); i++) {
		const HUSEGMENT *s = &ex->segments[i];
		if (!HasData(s)) {
			continue;
		}
		u64 end = (u64)s->address + s->size;
		if (!found || (s->address < lo)) {
			lo = s->address;
		}
		if (!found || (end > hi)) {
			hi = end;
		}
		found = true;
	}
	out->clear();
	if (!found) {
		return (true);
	}
	if (hi - lo > LK_BIN_MAX_SIZE) {
		return (SetError(err, "bin output too large"));
	}
	out->assign((size_t)(hi - lo), 0xFF);
	for (size_t i = 0; i < ex->segments.size(); i++) {
		const HUSEGMENT *s = &ex->segments[i];
		if (HasData(s)) {
			memcpy(out->data() + (s->address - lo), s->data.data(), s->size);
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// MakeBx
// Desc		: bx。HU00BIN の16バイトの後ろに、{ u16 長さ、u32 アドレス、データ } を並べ、最後に u16 0
//--------------------------------------------------------------------------------------------------
static bool MakeBx(const HUFILE *ex, std::vector<u8> *out, std::string *err)
{
	(void)err;
	out->clear();
	const char id[] = { 'H', 'U', '0', '0', 'B', 'I', 'N', 0x1A };
	out->insert(out->end(), id, id + sizeof(id));
	out->insert(out->end(), 8, 0);
	for (size_t i = 0; i < ex->segments.size(); i++) {
		const HUSEGMENT *s = &ex->segments[i];
		if (!HasData(s)) {
			continue;
		}
		for (u32 off = 0; off < s->size; ) {
			u32 n = s->size - off;
			if (n > 0xFFFF) {
				n = 0xFFFF;
			}
			u32 addr = s->address + off;
			out->push_back((u8)n);
			out->push_back((u8)(n >> 8));
			out->push_back((u8)addr);
			out->push_back((u8)(addr >> 8));
			out->push_back((u8)(addr >> 16));
			out->push_back((u8)(addr >> 24));
			out->insert(out->end(), s->data.begin() + off, s->data.begin() + off + n);
			off += n;
		}
	}
	out->push_back(0);
	out->push_back(0);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// MakeMot
// Desc		: Motorola S（S2 と S8）
//--------------------------------------------------------------------------------------------------
static bool MakeMot(const HUFILE *ex, std::vector<u8> *out, std::string *err)
{
	(void)err;
	out->clear();
	for (size_t i = 0; i < ex->segments.size(); i++) {
		const HUSEGMENT *s = &ex->segments[i];
		if (!HasData(s)) {
			continue;
		}
		for (u32 off = 0; off < s->size; ) {
			u32 n = s->size - off;
			if (n > LK_TEXT_LINE_MAX) {
				n = LK_TEXT_LINE_MAX;
			}
			u32 addr = s->address + off;
			u32 len = 3 + n + 1;
			u32 sum = len + ((addr >> 16) & 0xFF) + ((addr >> 8) & 0xFF) + (addr & 0xFF);
			std::string line = "S2";
			Hex2(&line, len);
			Hex2(&line, addr >> 16);
			Hex2(&line, addr >> 8);
			Hex2(&line, addr);
			for (u32 k = 0; k < n; k++) {
				u8 b = s->data[off + k];
				Hex2(&line, b);
				sum += b;
			}
			Hex2(&line, ~sum);
			AddLine(out, line);
			off += n;
		}
	}
	AddLine(out, "S804000000FB");
	return (true);
}
//--------------------------------------------------------------------------------------------------
// HexRecord
// Desc		: Intel hex の1行（:LLAAAATTデータCC）
//--------------------------------------------------------------------------------------------------
static std::string HexRecord(u32 addr16, u32 type, const u8 *data, u32 n)
{
	std::string line = ":";
	u32 sum = n + ((addr16 >> 8) & 0xFF) + (addr16 & 0xFF) + type;
	Hex2(&line, n);
	Hex2(&line, addr16 >> 8);
	Hex2(&line, addr16);
	Hex2(&line, type);
	for (u32 k = 0; k < n; k++) {
		Hex2(&line, data[k]);
		sum += data[k];
	}
	Hex2(&line, (0x100 - (sum & 0xFF)) & 0xFF);
	return (line);
}
//--------------------------------------------------------------------------------------------------
// MakeHex
// Desc		: Intel hex
//--------------------------------------------------------------------------------------------------
static bool MakeHex(const HUFILE *ex, std::vector<u8> *out, std::string *err)
{
	(void)err;
	out->clear();
	u32 curHigh = 0;
	for (size_t i = 0; i < ex->segments.size(); i++) {
		const HUSEGMENT *s = &ex->segments[i];
		if (!HasData(s)) {
			continue;
		}
		for (u32 off = 0; off < s->size; ) {
			u32 addr = s->address + off;
			u32 high = addr >> 16;
			u32 n = s->size - off;
			if (n > LK_TEXT_LINE_MAX) {
				n = LK_TEXT_LINE_MAX;
			}
			if (n > 0x10000u - (addr & 0xFFFF)) {
				n = 0x10000u - (addr & 0xFFFF);			// 64KB の境目で分ける
			}
			if (high != curHigh) {
				u32 base = (high << 12) & 0x00FFFFFFu;
				u8 ext[3] = { (u8)(base >> 16), (u8)(base >> 8), (u8)base };
				AddLine(out, HexRecord(0, 0x02, ext, 3));
				curHigh = high;
			}
			AddLine(out, HexRecord(addr & 0xFFFF, 0x00, s->data.data() + off, n));
			off += n;
		}
	}
	AddLine(out, ":00000001FF");
	return (true);
}
//--------------------------------------------------------------------------------------------------
// formatExtension
//--------------------------------------------------------------------------------------------------
const char *formatExtension(LKFormat format)
{
	switch (format) {
	case LKFORMAT_BIN:	return (".bin");
	case LKFORMAT_BX:	return (".bx");
	case LKFORMAT_MOT:	return (".mot");
	case LKFORMAT_HEX:	return (".hex");
	default:			return (".ex");
	}
}
//--------------------------------------------------------------------------------------------------
// makeOutput
// Desc		: .ex 以外の出力形式にする
// Param	: 結果の .ex（HUKIND_EXE）
//			: 形式
//			: 出力の格納先
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool makeOutput(const HUFILE *ex, LKFormat format, std::vector<u8> *out, std::string *err)
{
	switch (format) {
	case LKFORMAT_BIN:	return (MakeBin(ex, out, err));
	case LKFORMAT_BX:	return (MakeBx(ex, out, err));
	case LKFORMAT_MOT:	return (MakeMot(ex, out, err));
	case LKFORMAT_HEX:	return (MakeHex(ex, out, err));
	default:
		return (SetError(err, "illegal output format"));
	}
}

}	// lk
}	// c62dev
