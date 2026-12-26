//--------------------------------------------------------------------------------------------------
// File		: hufile.cpp
// Desc		: オブジェクトファイル（.o）と実行形式ファイル（.ex）の読み書き
//--------------------------------------------------------------------------------------------------
#include "hufile.h"
#include "hucalc.h"
#include <stdio.h>
#include <string.h>

namespace c62dev {
namespace hufile {

// ヘッダの位置
#define	HDR_MAGIC			(0x00)
#define	HDR_STAMP			(0x08)
#define	HDR_SEG_COUNT		(0x0C)
#define	HDR_PUB_COUNT		(0x10)
#define	HDR_PUB_OFFSET		(0x14)
#define	HDR_PUB_SIZE		(0x18)
#define	HDR_PUB_STR_SIZE	(0x1C)
#define	HDR_EXT_COUNT		(0x20)
#define	HDR_EXT_OFFSET		(0x24)
#define	HDR_EXT_STR_SIZE	(0x28)
#define	HDR_RESERVED		(0x2C)
#define	HDR_DBG_COUNT		(0x30)
#define	HDR_DBG_OFFSET		(0x34)
#define	HDR_DBG_SIZE		(0x38)
#define	HDR_DBG_STR_SIZE	(0x3C)

// セグメントヘッダの位置
#define	SEG_NAME			(0x00)
#define	SEG_DATA_OFFSET		(0x10)
#define	SEG_SIZE			(0x14)
#define	SEG_CMD_OFFSET		(0x18)
#define	SEG_CMD_SIZE		(0x1C)
#define	SEG_FLAGS			(0x20)
#define	SEG_ADDRESS			(0x24)
#define	SEG_KIND			(0x28)
#define	SEG_EXTRA			(0x2C)

//--------------------------------------------------------------------------------------------------
// GetBe32
// Desc		: ビッグエンディアンの32ビットを読む
// Param	: 先頭
// Return	: 値
//--------------------------------------------------------------------------------------------------
static u32 GetBe32(const u8 *p)
{
	return (((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3]);
}
//--------------------------------------------------------------------------------------------------
// PutBe32
// Desc		: ビッグエンディアンの32ビットを書く
// Param	: 先頭
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void PutBe32(u8 *p, u32 value)
{
	p[0] = (u8)(value >> 24);
	p[1] = (u8)(value >> 16);
	p[2] = (u8)(value >> 8);
	p[3] = (u8)value;
}
//--------------------------------------------------------------------------------------------------
// SetError
// Desc		: エラーメッセージを入れる（err が nullptr なら何もしない）
// Param	: 格納先
//			: メッセージ
// Return	: false（呼び出し側が、そのまま return するため）
//--------------------------------------------------------------------------------------------------
static bool SetError(std::string *err, const std::string &msg)
{
	if (err != nullptr) {
		*err = msg;
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// InRange
// Desc		: [offset, offset+size) がファイルの中に収まっているか
// Param	: ファイルの大きさ
//			: 位置（足し算であふれないように、64ビット）
//			: 大きさ
// Return	: 収まっていれば true
//--------------------------------------------------------------------------------------------------
static bool InRange(size_t fileSize, u64 offset, u64 size)
{
	return ((offset + size) <= (u64)fileSize);
}
//--------------------------------------------------------------------------------------------------
// SplitStrings
// Desc		: NUL 区切りの文字列の並びを、個数ぶんの名前に分ける。ちょうど使い切る必要がある
// Param	: 先頭
//			: 大きさ
//			: 個数
//			: 結果の格納先
// Return	: 分けられたら true
//--------------------------------------------------------------------------------------------------
static bool SplitStrings(const u8 *p, u32 size, u32 count, std::vector<std::string> *out)
{
	out->clear();
	u32 pos = 0;
	for (u32 i = 0; i < count; i++) {
		u32 end = pos;
		while ((end < size) && (p[end] != 0)) {
			end++;
		}
		if (end >= size) {
			return (false);		// NUL がない 
		}
		out->push_back(std::string((const char *)(p + pos), end - pos));
		pos = end + 1;
	}
	return (pos == size);
}
//--------------------------------------------------------------------------------------------------
// init
// Desc		: 空の HUFILE にする
// Param	: 格納先
//			: 種類
// Return	: なし
//--------------------------------------------------------------------------------------------------
void init(HUFILE *file, HuKind kind)
{
	file->kind = kind;
	file->stamp = 0;
	file->reserved = 0;
	file->segments.clear();
	file->publics.clear();
	file->externs.clear();
	file->debugCount = 0;
	file->debugTable.clear();
	file->debugStrings.clear();
}
//--------------------------------------------------------------------------------------------------
// load
// Desc		: 読み込む
// Param	: ファイルの内容
//			: 大きさ
//			: 格納先
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool load(const u8 *data, size_t size, HUFILE *file, std::string *err)
{
	if (size < HUFILE_HEADER_SIZE) {
		return (SetError(err, "ファイルが小さすぎる（ヘッダがない）"));
	}

	// 識別子 
	HuKind kind;
	if (memcmp(data, "HuOBJ", 5) == 0) {
		kind = HUKIND_OBJ;
	}
	else if (memcmp(data, "HuEXE", 5) == 0) {
		kind = HUKIND_EXE;
	}
	else {
		return (SetError(err, "識別子が HuOBJ、HuEXE ではない"));
	}
	if (memcmp(data + 5, "001", 3) != 0) {
		return (SetError(err, "識別子の後ろ3文字が 001 ではない"));
	}

	init(file, kind);
	file->stamp = GetBe32(data + HDR_STAMP);
	file->reserved = GetBe32(data + HDR_RESERVED);

	u32 segCount = GetBe32(data + HDR_SEG_COUNT);
	u32 pubCount = GetBe32(data + HDR_PUB_COUNT);
	u32 pubOffset = GetBe32(data + HDR_PUB_OFFSET);
	u32 pubSize = GetBe32(data + HDR_PUB_SIZE);
	u32 pubStrSize = GetBe32(data + HDR_PUB_STR_SIZE);
	u32 extCount = GetBe32(data + HDR_EXT_COUNT);
	u32 extOffset = GetBe32(data + HDR_EXT_OFFSET);
	u32 extStrSize = GetBe32(data + HDR_EXT_STR_SIZE);
	u32 dbgCount = GetBe32(data + HDR_DBG_COUNT);
	u32 dbgOffset = GetBe32(data + HDR_DBG_OFFSET);
	u32 dbgSize = GetBe32(data + HDR_DBG_SIZE);
	u32 dbgStrSize = GetBe32(data + HDR_DBG_STR_SIZE);

	// セグメント 
	if (segCount > HUFILE_SEGMENT_MAX) {
		return (SetError(err, "セグメント数が多すぎる"));
	}
	if (!InRange(size, HUFILE_HEADER_SIZE, (u64)segCount * HUFILE_SEGHEAD_SIZE)) {
		return (SetError(err, "セグメントヘッダがファイルの外にある"));
	}
	for (u32 i = 0; i < segCount; i++) {
		const u8 *h = data + HUFILE_HEADER_SIZE + i * HUFILE_SEGHEAD_SIZE;
		HUSEGMENT seg;

		u32 n = 0;
		while ((n < HUFILE_SEGNAME_SIZE) && (h[SEG_NAME + n] != 0)) {
			n++;
		}
		seg.name.assign((const char *)(h + SEG_NAME), n);

		u32 dataOffset = GetBe32(h + SEG_DATA_OFFSET);
		seg.size = GetBe32(h + SEG_SIZE);
		u32 cmdOffset = GetBe32(h + SEG_CMD_OFFSET);
		u32 cmdSize = GetBe32(h + SEG_CMD_SIZE);
		seg.flags = GetBe32(h + SEG_FLAGS);
		seg.address = GetBe32(h + SEG_ADDRESS);
		seg.kind = GetBe32(h + SEG_KIND);
		seg.extra = GetBe32(h + SEG_EXTRA);

		if (!(seg.flags & HUSEG_FLAG_BSS)) {
			if (!InRange(size, dataOffset, seg.size)) {
				return (SetError(err, "セグメント " + seg.name + " の生データがファイルの外にある"));
			}
			seg.data.assign(data + dataOffset, data + dataOffset + seg.size);
		}
		if (cmdSize != 0) {
			if (!InRange(size, cmdOffset, cmdSize)) {
				return (SetError(err, "セグメント " + seg.name + " のコマンドデータがファイルの外にある"));
			}
			seg.cmd.assign(data + cmdOffset, data + cmdOffset + cmdSize);
		}
		file->segments.push_back(seg);
	}

	// 公開シンボル 
	if (pubCount > size) {
		return (SetError(err, "公開シンボル数が多すぎる"));
	}
	if (!InRange(size, pubOffset, pubSize) || !InRange(size, (u64)pubOffset + pubSize, pubStrSize)) {
		return (SetError(err, "公開シンボルがファイルの外にある"));
	}
	{
		std::vector<std::string> names;
		if (!SplitStrings(data + pubOffset + pubSize, pubStrSize, pubCount, &names)) {
			return (SetError(err, "公開シンボルの文字列が、個数と大きさに合わない"));
		}
		u32 pos = 0;
		for (u32 i = 0; i < pubCount; i++) {
			HUSYMBOL sym;
			sym.name = names[i];
			if (pos + 4 > pubSize) {
				return (SetError(err, "公開シンボル表の大きさが、個数と合わない"));
			}
			const u8 *e = data + pubOffset + pos;
			if (e[0] == HUSYM_ATTR_WIDE) {
				if ((pos + 6 > pubSize) || ((file->kind == HUKIND_EXE) && (e[1] != 0x00))) {
					return (SetError(err, "公開シンボル " + sym.name + " の 0xA2 の形が違う"));
				}
				sym.attr = HUSYM_ATTR_WIDE;
				sym.seg = e[1];
				sym.value = GetBe32(e + 2);
				pos += 6;
			}
			else if (e[0] == HUSYM_ATTR_GP) {
				if ((pos + 10 > pubSize) || (e[1] != 0x00)) {
					return (SetError(err, "公開シンボル " + sym.name + " の 0xA6 の形が違う"));
				}
				sym.attr = HUSYM_ATTR_GP;
				sym.value = GetBe32(e + 2);
				sym.address = GetBe32(e + 6);
				pos += 10;
			}
			else {
				sym.value = GetBe32(e);
				pos += 4;
			}
			file->publics.push_back(sym);
		}
		if (pos != pubSize) {
			return (SetError(err, "公開シンボル表の大きさが、個数と合わない"));
		}
	}

	// 外部シンボル 
	if (extCount > size) {
		return (SetError(err, "外部シンボル数が多すぎる"));
	}
	if ((extCount == 0) && (extStrSize != 0)) {
		return (SetError(err, "外部シンボルの個数が0なのに、文字列がある"));
	}
	if ((extStrSize != 0) && !InRange(size, extOffset, extStrSize)) {
		return (SetError(err, "外部シンボルの文字列がファイルの外にある"));
	}
	if (extCount != 0) {
		if (!SplitStrings(data + extOffset, extStrSize, extCount, &file->externs)) {
			return (SetError(err, "外部シンボルの文字列が、個数と大きさに合わない"));
		}
	}

	// デバッグ情報（中身は見ない） 
	file->debugCount = dbgCount;
	if ((dbgSize != 0) || (dbgStrSize != 0)) {
		if (!InRange(size, dbgOffset, dbgSize) || !InRange(size, (u64)dbgOffset + dbgSize, dbgStrSize)) {
			return (SetError(err, "デバッグ情報がファイルの外にある"));
		}
		file->debugTable.assign(data + dbgOffset, data + dbgOffset + dbgSize);
		file->debugStrings.assign(data + dbgOffset + dbgSize, data + dbgOffset + dbgSize + dbgStrSize);
	}
	else if (dbgCount != 0) {
		return (SetError(err, "デバッグ情報の個数があるのに、大きさが0"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// save
// Desc		: 書き出す。配置は、実物と同じ並び（hufile.h）
// Param	: 書き出す内容
//			: 出力先（中身は消す）
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool save(const HUFILE *file, std::vector<u8> *out, std::string *err)
{
	out->clear();
	if (file->segments.size() > HUFILE_SEGMENT_MAX) {
		return (SetError(err, "セグメント数が多すぎる"));
	}
	bool isExe = (file->kind == HUKIND_EXE);

	// 入力の確認 
	for (size_t i = 0; i < file->segments.size(); i++) {
		const HUSEGMENT *seg = &file->segments[i];
		if (seg->name.size() > HUFILE_SEGNAME_SIZE) {
			return (SetError(err, "セグメント名が16文字を超えている: " + seg->name));
		}
		if (seg->name.find('\0') != std::string::npos) {
			return (SetError(err, "セグメント名に NUL がある"));
		}
		if (seg->flags & HUSEG_FLAG_BSS) {
			if (!seg->data.empty()) {
				return (SetError(err, "bss セグメントに生データがある: " + seg->name));
			}
		}
		else if (seg->data.size() != seg->size) {
			return (SetError(err, "セグメントの大きさと生データの大きさが違う: " + seg->name));
		}
		if (isExe && !seg->cmd.empty()) {
			return (SetError(err, ".ex にコマンドデータは置けない: " + seg->name));
		}
	}
	u32 pubStrSize = 0;
	for (size_t i = 0; i < file->publics.size(); i++) {
		if (file->publics[i].name.find('\0') != std::string::npos) {
			return (SetError(err, "公開シンボル名に NUL がある"));
		}
		pubStrSize += (u32)file->publics[i].name.size() + 1;
	}
	u32 extStrSize = 0;
	for (size_t i = 0; i < file->externs.size(); i++) {
		if (file->externs[i].find('\0') != std::string::npos) {
			return (SetError(err, "外部シンボル名に NUL がある"));
		}
		extStrSize += (u32)file->externs[i].size() + 1;
	}
	if ((file->debugCount == 0) && (!file->debugTable.empty() || !file->debugStrings.empty())) {
		return (SetError(err, "デバッグ情報の個数が0なのに、中身がある"));
	}

	// 配置を決める 
	u32 segCount = (u32)file->segments.size();
	u32 pos = HUFILE_HEADER_SIZE + segCount * HUFILE_SEGHEAD_SIZE;
	std::vector<u32> dataOffset(segCount);
	std::vector<u32> cmdOffset(segCount);
	for (u32 i = 0; i < segCount; i++) {
		dataOffset[i] = pos;
		pos += (u32)file->segments[i].data.size();
	}
	for (u32 i = 0; i < segCount; i++) {
		cmdOffset[i] = pos;
		pos += (u32)file->segments[i].cmd.size();
	}
	u32 pubOffset = pos;
	u32 pubSize = 0;
	for (size_t i = 0; i < file->publics.size(); i++) {
		u8 a = file->publics[i].attr;
		pubSize += (a == HUSYM_ATTR_GP) ? 10 : ((a == HUSYM_ATTR_WIDE) ? 6 : 4);
	}
	pos += pubSize + pubStrSize;
	u32 extOffset = 0;
	if (!file->externs.empty()) {
		extOffset = pos;
		pos += extStrSize;
	}
	u32 dbgOffset = 0;
	bool hasDbg = (file->debugCount != 0) || !file->debugTable.empty() || !file->debugStrings.empty();
	if (hasDbg) {
		dbgOffset = pos;
		pos += (u32)(file->debugTable.size() + file->debugStrings.size());
	}

	// 書き出す 
	out->assign(pos, 0);
	u8 *p = out->data();
	memcpy(p + HDR_MAGIC, isExe ? "HuEXE" : "HuOBJ", 5);
	memcpy(p + 5, "001", 3);
	PutBe32(p + HDR_STAMP, file->stamp);
	PutBe32(p + HDR_SEG_COUNT, segCount);
	PutBe32(p + HDR_PUB_COUNT, (u32)file->publics.size());
	// 公開シンボルがなければ、位置も 0（実物の fxas の .o で確認。.ex は見ていないので、今までどおり） 
	bool noPublic = (file->publics.empty() && (file->kind == HUKIND_OBJ));
	PutBe32(p + HDR_PUB_OFFSET, noPublic ? 0 : pubOffset);
	PutBe32(p + HDR_PUB_SIZE, pubSize);
	PutBe32(p + HDR_PUB_STR_SIZE, pubStrSize);
	PutBe32(p + HDR_EXT_COUNT, (u32)file->externs.size());
	PutBe32(p + HDR_EXT_OFFSET, extOffset);
	PutBe32(p + HDR_EXT_STR_SIZE, extStrSize);
	PutBe32(p + HDR_RESERVED, file->reserved);
	PutBe32(p + HDR_DBG_COUNT, file->debugCount);
	PutBe32(p + HDR_DBG_OFFSET, dbgOffset);
	PutBe32(p + HDR_DBG_SIZE, (u32)file->debugTable.size());
	PutBe32(p + HDR_DBG_STR_SIZE, (u32)file->debugStrings.size());

	for (u32 i = 0; i < segCount; i++) {
		const HUSEGMENT *seg = &file->segments[i];
		u8 *h = p + HUFILE_HEADER_SIZE + i * HUFILE_SEGHEAD_SIZE;
		memcpy(h + SEG_NAME, seg->name.data(), seg->name.size());
		PutBe32(h + SEG_DATA_OFFSET, dataOffset[i]);
		PutBe32(h + SEG_SIZE, seg->size);
		PutBe32(h + SEG_CMD_OFFSET, isExe ? 0 : cmdOffset[i]);
		PutBe32(h + SEG_CMD_SIZE, (u32)seg->cmd.size());
		PutBe32(h + SEG_FLAGS, seg->flags);
		PutBe32(h + SEG_ADDRESS, seg->address);
		PutBe32(h + SEG_KIND, seg->kind);
		PutBe32(h + SEG_EXTRA, seg->extra);
		if (!seg->data.empty()) {
			memcpy(p + dataOffset[i], seg->data.data(), seg->data.size());
		}
		if (!seg->cmd.empty()) {
			memcpy(p + cmdOffset[i], seg->cmd.data(), seg->cmd.size());
		}
	}

	u32 strPos = pubOffset + pubSize;
	u32 pubPos = pubOffset;
	for (size_t i = 0; i < file->publics.size(); i++) {
		if (file->publics[i].attr == HUSYM_ATTR_WIDE) {
			p[pubPos] = HUSYM_ATTR_WIDE;
			p[pubPos + 1] = file->publics[i].seg;
			PutBe32(p + pubPos + 2, file->publics[i].value);
			pubPos += 6;
		}
		else if (file->publics[i].attr == HUSYM_ATTR_GP) {
			p[pubPos] = HUSYM_ATTR_GP;
			p[pubPos + 1] = 0x00;
			PutBe32(p + pubPos + 2, file->publics[i].value);
			PutBe32(p + pubPos + 6, file->publics[i].address);
			pubPos += 10;
		}
		else {
			PutBe32(p + pubPos, file->publics[i].value);
			pubPos += 4;
		}
		const std::string *name = &file->publics[i].name;
		memcpy(p + strPos, name->c_str(), name->size() + 1);
		strPos += (u32)name->size() + 1;
	}
	strPos = extOffset;
	for (size_t i = 0; i < file->externs.size(); i++) {
		const std::string *name = &file->externs[i];
		memcpy(p + strPos, name->c_str(), name->size() + 1);
		strPos += (u32)name->size() + 1;
	}
	if (hasDbg) {
		if (!file->debugTable.empty()) {
			memcpy(p + dbgOffset, file->debugTable.data(), file->debugTable.size());
		}
		if (!file->debugStrings.empty()) {
			memcpy(p + dbgOffset + file->debugTable.size(), file->debugStrings.data(), file->debugStrings.size());
		}
	}
	return (true);
}

//--------------------------------------------------------------------------------------------------
// IsKnownKind
// Desc		: 知っている書き込み方か
// Param	: 種類（HUREL_KIND_*）
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsKnownKind(u32 kind)
{
	switch (kind) {
	case HUREL_KIND_BYTE:
	case HUREL_KIND_HALF:
	case HUREL_KIND_WORD32:
	case HUREL_KIND_DISP16:
	case HUREL_KIND_LO16:
	case HUREL_KIND_HI16:
	case HUREL_KIND_HI1:
	case HUREL_KIND_IMM5:
	case HUREL_KIND_IMM5S:
	case HUREL_KIND_DISP9:
	case HUREL_KIND_JAL26:
		return (true);
	default:
		return (false);
	}
}
//--------------------------------------------------------------------------------------------------
// DecodeTerms
// Desc		: 計算の手順を読む（0x88 まで）
// Param	: コマンドデータ
//			: 位置（読んだ分だけ進める）
//			: 記録の格納先（flag、kind、terms）
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool DecodeTerms(const std::vector<u8> *cmd, size_t *offset, HURELOC *r, std::string *err)
{
	const u8 *p = cmd->data();
	size_t size = cmd->size();
	size_t i = *offset;
	u32 depth = 0;			// 積んである値の数 
	r->flag = HUREL_FLAG_STORE;
	r->seg = 0;
	r->value = 0;
	while (i + 2 <= size) {
		u8 flag = p[i];
		HUTERM t;
		t.isOp = (flag == HUREL_FLAG_OP);
		t.code = p[i + 1];
		t.value = 0;
		if (flag == HUREL_FLAG_STORE) {
			if (depth != 1) {
				return (SetError(err, "計算の手順の結果が、1つにならない"));
			}
			r->kind = t.code;
			*offset = i + 2;
			return (true);
		}
		else if (flag == HUREL_FLAG_OP) {
			u32 need = isUnaryOperator((HuOperator)t.code) ? 1 : 2;
			if (depth < need) {
				return (SetError(err, "計算の手順の値が足りない"));
			}
			depth -= need - 1;
			i += 2;
		}
		else if ((flag == HUREL_FLAG_PUSH16) || (flag == HUREL_FLAG_PUSH32)) {
			size_t n = (flag == HUREL_FLAG_PUSH32) ? 6 : 4;
			if (i + n > size) {
				break;
			}
			t.value = (n == 6) ? GetBe32(p + i + 2) : (((u32)p[i + 2] << 8) | p[i + 3]);
			depth++;
			i += n;
		}
		else {
			return (SetError(err, "計算の手順の中に、ほかの記録がある"));
		}
		r->terms.push_back(t);
	}
	return (SetError(err, "コマンドデータの記録が途中で終わっている"));
}
//--------------------------------------------------------------------------------------------------
// decodeRelocs
// Desc		: コマンドデータを解釈する
// Param	: コマンドデータ（空なら、記録なし）
//			: 結果の格納先
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool decodeRelocs(const std::vector<u8> *cmd, std::vector<HURELOC> *out, std::string *err)
{
	out->clear();
	const u8 *p = cmd->data();
	size_t size = cmd->size();
	size_t i = 0;
	u32 pos = 0;
	bool moved = false;
	if (size == 0) {
		return (true);
	}
	for (;;) {
		if (i + 2 > size) {
			return (SetError(err, "コマンドデータが終端なしで終わっている"));
		}
		if ((p[i] & 0x80) == 0) {
			// 位置を進める量、または終端 
			u32 delta = ((u32)p[i] << 8) | p[i + 1];
			i += 2;
			if (delta == 0) {
				if (i != size) {
					return (SetError(err, "コマンドデータの終端の後ろに、続きがある"));
				}
				if (moved) {
					return (SetError(err, "位置を進めた後に、記録がない"));
				}
				return (true);
			}
			if ((u64)pos + delta > 0xFFFFFFFFull) {
				return (SetError(err, "位置が32ビットを超えている"));
			}
			pos += delta;
			moved = true;
			continue;
		}
		if (!moved && !out->empty()) {
			return (SetError(err, "同じ位置に、記録が2つある"));
		}
		moved = false;
		if (i + 3 > size) {
			return (SetError(err, "コマンドデータの記録が途中で終わっている"));
		}
		HURELOC r;
		r.pos = pos;
		r.flag = p[i];
		if ((r.flag == HUREL_FLAG_PUSH16) || (r.flag == HUREL_FLAG_PUSH32)) {
			if (!DecodeTerms(cmd, &i, &r, err)) {
				return (false);
			}
		}
		else if ((r.flag == HUREL_FLAG_ADD16) || (r.flag == HUREL_FLAG_ADD32)) {
			size_t n = (r.flag == HUREL_FLAG_ADD32) ? 8 : 6;
			if (i + n > size) {
				return (SetError(err, "コマンドデータの記録が途中で終わっている"));
			}
			r.kind = p[i + 1];
			r.seg = HUREL_SEG_EXTERN;
			r.value = ((u32)p[i + 2] << 8) | p[i + 3];
			r.addend = (n == 8) ? GetBe32(p + i + 4) : (u32)(s32)(s16)(((u32)p[i + 4] << 8) | p[i + 5]);
			i += n;
		}
		else {
			r.kind = (u16)(((u32)p[i + 1] << 8) | p[i + 2]);
			i += 3;
		}
		if (r.flag == HUREL_FLAG_REF) {
			if (i + 3 > size) {
				return (SetError(err, "コマンドデータの記録が途中で終わっている"));
			}
			r.seg = p[i];
			r.value = ((u32)p[i + 1] << 8) | p[i + 2];
			i += 3;
		}
		else if (r.flag == HUREL_FLAG_ABS) {
			if (i + 5 > size) {
				return (SetError(err, "コマンドデータの記録が途中で終わっている"));
			}
			if (p[i] == HUREL_SEG_EXTERN) {
				return (SetError(err, "未対応の記録（フラグ 0x81 の外部シンボル）"));
			}
			r.seg = p[i];
			r.value = GetBe32(p + i + 1);
			i += 5;
		}
		else if ((r.flag != HUREL_FLAG_ADD16) && (r.flag != HUREL_FLAG_ADD32) && (r.flag != HUREL_FLAG_STORE)) {
			char buf[64];
			snprintf(buf, sizeof(buf), "未対応の記録（フラグ 0x%02X）", r.flag);
			return (SetError(err, buf));
		}
		if (!IsKnownKind(r.kind)) {
			char buf[64];
			snprintf(buf, sizeof(buf), "未対応の種類（0x%X）", r.kind);
			return (SetError(err, buf));
		}
		out->push_back(r);
	}
}
//--------------------------------------------------------------------------------------------------
// PutValue
// Desc		: ビッグエンディアンの値を足す
// Param	: 出力先
//			: 値
//			: true なら4バイト、false なら2バイト
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void PutValue(std::vector<u8> *out, u32 value, bool wide)
{
	if (wide) {
		out->push_back((u8)(value >> 24));
		out->push_back((u8)(value >> 16));
	}
	out->push_back((u8)(value >> 8));
	out->push_back((u8)value);
}
//--------------------------------------------------------------------------------------------------
// encodeRelocs
// Desc		: コマンドデータにする
// Param	: 記録（位置は、増えていく順）
//			: 出力先（中身は消す）
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool encodeRelocs(const std::vector<HURELOC> *relocs, std::vector<u8> *out, std::string *err)
{
	out->clear();
	u32 pos = 0;
	for (size_t n = 0; n < relocs->size(); n++) {
		const HURELOC *r = &(*relocs)[n];
		if ((n != 0) && (r->pos <= pos)) {
			return (SetError(err, "位置が増えていない"));
		}
		u32 delta = r->pos - pos;
		pos = r->pos;
		while (delta != 0) {
			u32 step = (delta > HUREL_ADVANCE_MAX) ? HUREL_ADVANCE_MAX : delta;
			out->push_back((u8)(step >> 8));
			out->push_back((u8)step);
			delta -= step;
		}
		if (r->flag == HUREL_FLAG_STORE) {
			for (size_t k = 0; k < r->terms.size(); k++) {
				const HUTERM *t = &r->terms[k];
				bool wide = !t->isOp && (t->value > 0xFFFF);
				out->push_back(t->isOp ? HUREL_FLAG_OP : (wide ? HUREL_FLAG_PUSH32 : HUREL_FLAG_PUSH16));
				out->push_back(t->code);
				if (!t->isOp) {
					PutValue(out, t->value, wide);
				}
			}
			out->push_back(r->flag);
			out->push_back((u8)r->kind);
			continue;
		}
		if ((r->flag == HUREL_FLAG_ADD16) || (r->flag == HUREL_FLAG_ADD32)) {
			out->push_back(r->flag);
			out->push_back((u8)r->kind);
			PutValue(out, r->value, false);
			PutValue(out, r->addend, (r->flag == HUREL_FLAG_ADD32));
			continue;
		}
		out->push_back(r->flag);
		PutValue(out, r->kind, false);
		if (r->flag == HUREL_FLAG_REF) {
			if (r->value > 0xFFFF) {
				return (SetError(err, "オフセットが 0xFFFF を超えている"));
			}
			out->push_back(r->seg);
			PutValue(out, r->value, false);
		}
		else if (r->flag == HUREL_FLAG_ABS) {
			if (r->seg == HUREL_SEG_EXTERN) {
				return (SetError(err, "未対応の記録（フラグ 0x81 の外部シンボル）"));
			}
			out->push_back(r->seg);
			PutValue(out, r->value, true);
		}
		else {
			return (SetError(err, "未対応のフラグ"));
		}
	}
	out->push_back(0);
	out->push_back(0);
	return (true);
}

}	// hufile
}	// c62dev
