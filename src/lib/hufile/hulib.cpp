//--------------------------------------------------------------------------------------------------
// File		: hulib.cpp
// Desc		: ライブラリ（.A）の読み書き
//--------------------------------------------------------------------------------------------------
#include "hulib.h"
#include <string.h>

namespace c62dev {
namespace hufile {

#define	LIB_MAGIC			"HuLIB001"
#define	LIB_STAMP			(0x08)
#define	LIB_COUNT			(0x0C)
#define	LIB_PUB_TOTAL		(0x10)
#define	LIB_INDEX_OFFSET	(0x14)
#define	LIB_INDEX_SIZE		(0x18)
#define	LIB_RESERVED		(0x1C)

#define	ENT_NAME			(0x00)
#define	ENT_PUB_COUNT		(0x20)
#define	ENT_PUB_SIZE		(0x24)
#define	ENT_OFFSET			(0x28)
#define	ENT_SIZE			(0x2C)
#define	ENT_INFO			(0x30)

//--------------------------------------------------------------------------------------------------
// GetBe32 / PutBe32
// Desc		: ビッグエンディアンの32ビットを読む、書く
//--------------------------------------------------------------------------------------------------
static u32 GetBe32(const u8 *p)
{
	return (((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3]);
}
static void PutBe32(u8 *p, u32 value)
{
	p[0] = (u8)(value >> 24);
	p[1] = (u8)(value >> 16);
	p[2] = (u8)(value >> 8);
	p[3] = (u8)value;
}
//--------------------------------------------------------------------------------------------------
// SetError
// Desc		: エラーメッセージを入れる。false を返す
//--------------------------------------------------------------------------------------------------
static bool SetError(std::string *err, const std::string &msg)
{
	if (err != nullptr) {
		*err = msg;
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// MakeIndex
// Desc		: 部品1つの、公開シンボルの名前を NUL 区切りに並べる
// Param	: 部品の .o
//			: 名前の並びの格納先（NUL 区切り）
//			: 公開シンボル数の格納先
//			: エラーメッセージの格納先
//			: 部品の名前（エラー用）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool MakeIndex(const std::vector<u8> *obj, std::string *names, u32 *count, std::string *err, const std::string &name)
{
	HUFILE f;
	std::string e;
	if (!load(obj->data(), obj->size(), &f, &e)) {
		return (SetError(err, "部品 " + name + " が .o として読めない: " + e));
	}
	if (f.kind != HUKIND_OBJ) {
		return (SetError(err, "部品 " + name + " が .o ではない"));
	}
	names->clear();
	for (size_t i = 0; i < f.publics.size(); i++) {
		names->append(f.publics[i].name);
		names->push_back('\0');
	}
	*count = (u32)f.publics.size();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// initLib
// Desc		: 空にする
//--------------------------------------------------------------------------------------------------
void initLib(HULIB *lib)
{
	lib->stamp = 0;
	lib->members.clear();
}
//--------------------------------------------------------------------------------------------------
// loadLib
// Desc		: 読み込む
// Param	: ファイルの内容
//			: 大きさ
//			: 格納先
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool loadLib(const u8 *data, size_t size, HULIB *lib, std::string *err)
{
	if (size < HULIB_HEADER_SIZE) {
		return (SetError(err, "ファイルが小さすぎる（ヘッダがない）"));
	}
	if (memcmp(data, LIB_MAGIC, 8) != 0) {
		return (SetError(err, "識別子が HuLIB001 ではない"));
	}
	initLib(lib);
	lib->stamp = GetBe32(data + LIB_STAMP);

	u32 count = GetBe32(data + LIB_COUNT);
	u32 pubTotal = GetBe32(data + LIB_PUB_TOTAL);
	u32 indexOffset = GetBe32(data + LIB_INDEX_OFFSET);
	u32 indexSize = GetBe32(data + LIB_INDEX_SIZE);
	if (GetBe32(data + LIB_RESERVED) != 0) {
		return (SetError(err, "ヘッダの +0x1C が 0 ではない"));
	}
	if (count > HULIB_MEMBER_MAX) {
		return (SetError(err, "部品数が多すぎる"));
	}
	u64 tableEnd = (u64)HULIB_HEADER_SIZE + (u64)count * HULIB_ENTRY_SIZE;
	if (tableEnd > size) {
		return (SetError(err, "部品の表がファイルの外にある"));
	}
	if (indexOffset != tableEnd) {
		return (SetError(err, "索引の位置が、部品の表の直後ではない"));
	}
	if ((u64)indexOffset + indexSize > size) {
		return (SetError(err, "索引がファイルの外にある"));
	}

	u32 indexPos = 0;
	u64 pubSum = 0;
	for (u32 i = 0; i < count; i++) {
		const u8 *e = data + HULIB_HEADER_SIZE + (size_t)i * HULIB_ENTRY_SIZE;
		HULIBMEMBER m;
		u32 n = 0;
		while ((n < 0x20) && (e[ENT_NAME + n] != 0)) {
			n++;
		}
		if (n == 0x20) {
			return (SetError(err, "名前に NUL がない"));
		}
		m.name.assign((const char *)(e + ENT_NAME), n);
		u32 pubCount = GetBe32(e + ENT_PUB_COUNT);
		u32 pubSize = GetBe32(e + ENT_PUB_SIZE);
		u32 offset = GetBe32(e + ENT_OFFSET);
		u32 objSize = GetBe32(e + ENT_SIZE);
		memcpy(m.info, e + ENT_INFO, 16);
		if ((u64)offset + objSize > size) {
			return (SetError(err, "部品 " + m.name + " の中身がファイルの外にある"));
		}
		m.data.assign(data + offset, data + offset + objSize);

		// 索引との突き合わせ 
		std::string names;
		u32 count2 = 0;
		if (!MakeIndex(&m.data, &names, &count2, err, m.name)) {
			return (false);
		}
		if ((count2 != pubCount) || (names.size() != pubSize)) {
			return (SetError(err, "部品 " + m.name + " の公開シンボル数と大きさが、表と合わない"));
		}
		if (((u64)indexPos + pubSize > indexSize) ||
			(memcmp(data + indexOffset + indexPos, names.data(), pubSize) != 0)) {
			return (SetError(err, "部品 " + m.name + " の索引が、公開シンボルと合わない"));
		}
		indexPos += pubSize;
		pubSum += pubCount;
		lib->members.push_back(m);
	}
	if (indexPos != indexSize) {
		return (SetError(err, "索引の大きさが、部品の合計と合わない"));
	}
	if (pubSum != pubTotal) {
		return (SetError(err, "公開シンボルの総数が合わない"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// saveLib
// Desc		: 書き出す
// Param	: 書き出す内容
//			: 出力先（中身は消す）
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool saveLib(const HULIB *lib, std::vector<u8> *out, std::string *err)
{
	out->clear();
	if (lib->members.size() > HULIB_MEMBER_MAX) {
		return (SetError(err, "部品数が多すぎる"));
	}
	u32 count = (u32)lib->members.size();
	std::vector<std::string> names(count);
	std::vector<u32> counts(count);
	u32 pubTotal = 0;
	u32 indexSize = 0;
	u64 total = (u64)HULIB_HEADER_SIZE + (u64)count * HULIB_ENTRY_SIZE;
	for (u32 i = 0; i < count; i++) {
		const HULIBMEMBER *m = &lib->members[i];
		if (m->name.empty() || (m->name.size() > HULIB_NAME_MAX) || (m->name.find('\0') != std::string::npos)) {
			return (SetError(err, "部品の名前が、空か、31文字を超えているか、NUL を含む: " + m->name));
		}
		if (!MakeIndex(&m->data, &names[i], &counts[i], err, m->name)) {
			return (false);
		}
		pubTotal += counts[i];
		indexSize += (u32)names[i].size();
		total += m->data.size();
	}
	total += indexSize;
	if (total > 0xFFFFFFFFull) {
		return (SetError(err, "ライブラリが大きすぎる"));
	}

	out->assign((size_t)total, 0);
	u8 *p = out->data();
	memcpy(p, LIB_MAGIC, 8);
	PutBe32(p + LIB_STAMP, lib->stamp);
	u32 indexOffset = HULIB_HEADER_SIZE + count * HULIB_ENTRY_SIZE;
	PutBe32(p + LIB_COUNT, count);
	PutBe32(p + LIB_PUB_TOTAL, pubTotal);
	PutBe32(p + LIB_INDEX_OFFSET, indexOffset);
	PutBe32(p + LIB_INDEX_SIZE, indexSize);

	u32 indexPos = indexOffset;
	u32 objPos = indexOffset + indexSize;
	for (u32 i = 0; i < count; i++) {
		const HULIBMEMBER *m = &lib->members[i];
		u8 *e = p + HULIB_HEADER_SIZE + (size_t)i * HULIB_ENTRY_SIZE;
		memcpy(e + ENT_NAME, m->name.data(), m->name.size());
		PutBe32(e + ENT_PUB_COUNT, counts[i]);
		PutBe32(e + ENT_PUB_SIZE, (u32)names[i].size());
		PutBe32(e + ENT_OFFSET, objPos);
		PutBe32(e + ENT_SIZE, (u32)m->data.size());
		memcpy(e + ENT_INFO, m->info, 16);
		if (!names[i].empty()) {
			memcpy(p + indexPos, names[i].data(), names[i].size());
		}
		indexPos += (u32)names[i].size();
		if (!m->data.empty()) {
			memcpy(p + objPos, m->data.data(), m->data.size());
		}
		objPos += (u32)m->data.size();
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// findMember
// Desc		: 名前で部品を探す
// Param	: ライブラリ
//			: 名前
// Return	: 部品。なければ nullptr
//--------------------------------------------------------------------------------------------------
const HULIBMEMBER *findMember(const HULIB *lib, const char *name)
{
	for (size_t i = 0; i < lib->members.size(); i++) {
		if (lib->members[i].name == name) {
			return (&lib->members[i]);
		}
	}
	return (nullptr);
}

}	// hufile
}	// c62dev
