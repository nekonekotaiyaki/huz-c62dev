//--------------------------------------------------------------------------------------------------
// File		: linker.cpp
// Desc		: リンカーの本体
//--------------------------------------------------------------------------------------------------
#include "linker.h"
#include <map>
#include <set>
#include <stdio.h>
#include <string.h>

using namespace c62dev::hufile;

namespace c62dev {
namespace lk {

// 取り込んだ .o（.A の部品を含む）
struct LINKOBJ {
	std::string			name;
	HUFILE				file;
	std::vector<int>	segGroup;		// セグメント番号（配列の位置）→ グループ
	std::vector<u32>	segOffset;		// グループの中での位置
	std::map<u32, int>	idToSeg;		// 種類番号 → セグメント（配列の位置）
};

// 同じ名前のセグメントをつないだもの
struct GROUP {
	std::string			name;
	u32					flags;
	bool				bss;
	bool				zero;			// zero クラス
	bool				offset;			// offset クラス（gp 相対）
	bool				placed;
	u32					size;
	u32					base;
	std::vector<u8>		data;
};

// 公開シンボル
struct SYMBOL {
	int					obj;
	int					seg;		// セグメント（配列の位置）
	u32					offset;
};

// .A の索引の1件
struct LIBREF {
	int					lib;
	int					member;
};

// 作業の全体
struct WORK {
	std::vector<LINKOBJ>				objs;
	std::vector<GROUP>					groups;
	std::map<std::string, SYMBOL>		symbols;
	std::map<std::string, int>			groupIndex;
	std::vector<std::vector<HUFILE> >	memberFiles;		// .A の部品を読んだもの
	std::map<std::string, LIBREF>		libIndex;
	std::vector<std::vector<bool> >		memberUsed;
	const std::vector<LKLIBRARY>		*libs;
};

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
// Hex
// Desc		: 16進数の文字列にする（エラーメッセージ用）
//--------------------------------------------------------------------------------------------------
static std::string Hex(u32 value)
{
	char buf[16];
	snprintf(buf, sizeof(buf), "0x%X", value);
	return (buf);
}
//--------------------------------------------------------------------------------------------------
// GpBase
// Desc		: gp の値を求める。gdseg の先頭 + 0x8000。gdseg がなければ、offset クラスで一番低いセグメントの先頭 + 0x8000
// Param	: 作業
//			: 値の格納先
// Return	: offset クラスのセグメントがあれば true
//--------------------------------------------------------------------------------------------------
static bool GpBase(const WORK *w, u32 *value)
{
	bool found = false;
	u32 low = 0;
	for (size_t i = 0; i < w->groups.size(); i++) {
		const GROUP *g = &w->groups[i];
		if (!g->offset) {
			continue;
		}
		if (g->name == "gdseg") {
			*value = g->base + LK_GP_OFFSET;
			return (true);
		}
		if (!found || (g->base < low)) {
			low = g->base;
			found = true;
		}
	}
	*value = low + LK_GP_OFFSET;
	return (found);
}
//--------------------------------------------------------------------------------------------------
// AddObject
// Desc		: .o を取り込み、公開シンボルを登録する
// Param	: 作業
//			: 名前
//			: .o
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool AddObject(WORK *w, const std::string &name, const HUFILE *file, std::string *err)
{
	if (file->kind != HUKIND_OBJ) {
		return (SetError(err, name + ": illegal object file"));
	}
	LINKOBJ o;
	o.name = name;
	o.file = *file;
	for (size_t i = 0; i < o.file.segments.size(); i++) {
		u32 id = HUSEG_KIND_NO(o.file.segments[i].kind);
		if (o.idToSeg.count(id) != 0) {
			return (SetError(err, name + ": duplicate segment id: " + Hex(id)));
		}
		o.idToSeg[id] = (int)i;
	}
	int index = (int)w->objs.size();
	for (size_t i = 0; i < o.file.publics.size(); i++) {
		const HUSYMBOL *p = &o.file.publics[i];
		bool wide = (p->attr == HUSYM_ATTR_WIDE);		// オフセットが 0xFFFF を超えるもの 
		if (!wide && ((p->attr != HUSYM_ATTR) || ((p->value >> 24) != HUSYM_ATTR))) {
			return (SetError(err, name + ": symbol " + p->name + " has illegal attribute (not 0xA0 or 0xA2)"));
		}
		u32 id = wide ? p->seg : HUSYM_OBJ_SEG(p->value);
		std::map<u32, int>::const_iterator it = o.idToSeg.find(id);
		if (it == o.idToSeg.end()) {
			return (SetError(err, name + ": symbol " + p->name + " refers to unknown segment id: " + Hex(id)));
		}
		if (w->symbols.count(p->name) != 0) {
			return (SetError(err, name + ": symbol " + p->name + " multi definition (also in " + w->objs[w->symbols[p->name].obj].name + ")"));
		}
		SYMBOL s;
		s.obj = index;
		s.seg = it->second;
		s.offset = wide ? p->value : HUSYM_OBJ_OFF(p->value);
		w->symbols[p->name] = s;
	}
	w->objs.push_back(o);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// BuildLibIndex
// Desc		: .A の部品を読み、公開シンボルの索引を作る（先に見つけたものを使う）
// Param	: 作業
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool BuildLibIndex(WORK *w, std::string *err)
{
	w->memberFiles.resize(w->libs->size());
	w->memberUsed.resize(w->libs->size());
	for (size_t l = 0; l < w->libs->size(); l++) {
		const LKLIBRARY *lib = &(*w->libs)[l];
		w->memberFiles[l].resize(lib->lib.members.size());
		w->memberUsed[l].assign(lib->lib.members.size(), false);
		for (size_t m = 0; m < lib->lib.members.size(); m++) {
			const HULIBMEMBER *mem = &lib->lib.members[m];
			std::string e;
			if (!load(mem->data.data(), mem->data.size(), &w->memberFiles[l][m], &e)) {
				return (SetError(err, lib->name + ": member " + mem->name + ": " + e));
			}
			for (size_t i = 0; i < w->memberFiles[l][m].publics.size(); i++) {
				const std::string *n = &w->memberFiles[l][m].publics[i].name;
				if (w->libIndex.count(*n) == 0) {
					LIBREF r;
					r.lib = (int)l;
					r.member = (int)m;
					w->libIndex[*n] = r;
				}
			}
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ResolveExterns
// Desc		: 外部参照を、.A の部品で解決する。取り込んだ部品の外部参照も解決する
// Param	: 作業
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool ResolveExterns(WORK *w, std::string *err)
{
	for (size_t i = 0; i < w->objs.size(); i++) {
		for (size_t k = 0; k < w->objs[i].file.externs.size(); k++) {
			std::string name = w->objs[i].file.externs[k];
			if (w->symbols.count(name) != 0) {
				continue;
			}
			std::map<std::string, LIBREF>::const_iterator it = w->libIndex.find(name);
			if (it == w->libIndex.end()) {
				continue;		// 未解決。特殊シンボルかもしれないので、後で調べる 
			}
			int l = it->second.lib;
			int m = it->second.member;
			if (w->memberUsed[l][m]) {
				continue;
			}
			w->memberUsed[l][m] = true;
			const LKLIBRARY *lib = &(*w->libs)[l];
			if (!AddObject(w, lib->name + "(" + lib->lib.members[m].name + ")", &w->memberFiles[l][m], err)) {
				return (false);
			}
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// BuildGroups
// Desc		: 同じ名前のセグメントをつなぐ。並びは cseg、dseg、bseg、その他（取り込んだ順）
// Param	: 作業
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool BuildGroups(WORK *w, std::string *err)
{
	std::vector<GROUP> found;
	std::map<std::string, int> idx;
	for (size_t i = 0; i < w->objs.size(); i++) {
		LINKOBJ *o = &w->objs[i];
		o->segGroup.assign(o->file.segments.size(), 0);
		o->segOffset.assign(o->file.segments.size(), 0);
		for (size_t s = 0; s < o->file.segments.size(); s++) {
			const HUSEGMENT *seg = &o->file.segments[s];
			std::map<std::string, int>::iterator it = idx.find(seg->name);
			if (it == idx.end()) {
				GROUP g;
				g.name = seg->name;
				g.flags = seg->flags;
				g.bss = ((seg->flags & HUSEG_FLAG_BSS) != 0);
				g.zero = ((seg->flags & HUSEG_FLAG_ZERO) != 0);
				g.offset = ((seg->flags & HUSEG_FLAG_OFFSET) != 0);
				g.placed = false;
				g.size = 0;
				g.base = 0;
				idx[seg->name] = (int)found.size();
				found.push_back(g);
				it = idx.find(seg->name);
			}
			GROUP *g = &found[it->second];
			if (g->flags != seg->flags) {
				return (SetError(err, o->name + ": segment " + seg->name + " flags differ from other objects: " + Hex(seg->flags) + " and " + Hex(g->flags)));
			}
			if ((u64)g->size + seg->size > 0xFFFFFFFFull) {
				return (SetError(err, "segment " + seg->name + " too large"));
			}
			o->segGroup[s] = it->second;
			o->segOffset[s] = g->size;
			g->size += seg->size;
			if (!g->bss) {
				g->data.insert(g->data.end(), seg->data.begin(), seg->data.end());
			}
		}
	}
	// 並べ替える（cseg、dseg、bseg が先） 
	const char *first[] = { "cseg", "dseg", "bseg" };
	std::vector<int> order;
	for (size_t f = 0; f < 3; f++) {
		std::map<std::string, int>::const_iterator it = idx.find(first[f]);
		if (it != idx.end()) {
			order.push_back(it->second);
		}
	}
	for (size_t g = 0; g < found.size(); g++) {
		bool already = false;
		for (size_t k = 0; k < order.size(); k++) {
			if (order[k] == (int)g) { already = true; }
		}
		if (!already) {
			order.push_back((int)g);
		}
	}
	std::vector<int> newIndex(found.size());
	for (size_t k = 0; k < order.size(); k++) {
		newIndex[order[k]] = (int)k;
		w->groups.push_back(found[order[k]]);
		w->groupIndex[found[order[k]].name] = (int)k;
	}
	for (size_t i = 0; i < w->objs.size(); i++) {
		for (size_t s = 0; s < w->objs[i].segGroup.size(); s++) {
			w->objs[i].segGroup[s] = newIndex[w->objs[i].segGroup[s]];
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Place
// Desc		: セグメントの配置を決める
// Param	: 作業
//			: 設定
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Place(WORK *w, const LKCONFIG *cfg, std::string *err)
{
	for (size_t p = 0; p < cfg->places.size(); p++) {
		const LKPLACE *pl = &cfg->places[p];
		u64 cursor = pl->address;
		for (size_t k = 0; k < pl->segments.size(); k++) {
			std::map<std::string, int>::const_iterator it = w->groupIndex.find(pl->segments[k]);
			if (it == w->groupIndex.end()) {
				continue;		// その名前のセグメントがなければ、何もしない 
			}
			GROUP *g = &w->groups[it->second];
			if (g->placed) {
				return (SetError(err, "segment " + g->name + " placement overlapped"));
			}
			g->base = (u32)cursor;
			g->placed = true;
			cursor += g->size;
			if (cursor > 0x100000000ull) {
				return (SetError(err, "segment " + g->name + " exceeds 32 bit address"));
			}
		}
		if ((pl->maxSize != 0) && (cursor - pl->address > pl->maxSize)) {
			return (SetError(err, "placement " + Hex(pl->address) + " exceeds specified size"));
		}
	}
	u64 cursor = cfg->base;
	for (size_t i = 0; i < w->groups.size(); i++) {
		GROUP *g = &w->groups[i];
		if (g->placed) {
			continue;
		}
		g->base = (u32)cursor;
		g->placed = true;
		cursor += g->size;
		if (cursor > 0x100000000ull) {
			return (SetError(err, "segment " + g->name + " exceeds 32 bit address"));
		}
	}
	// 重なりの確認 
	if (cfg->noOverlapCheck) {
		return (true);
	}
	for (size_t a = 0; a < w->groups.size(); a++) {
		for (size_t b = a + 1; b < w->groups.size(); b++) {
			const GROUP *x = &w->groups[a];
			const GROUP *y = &w->groups[b];
			if ((x->size == 0) || (y->size == 0)) {
				continue;
			}
			if (((u64)x->base < (u64)y->base + y->size) && ((u64)y->base < (u64)x->base + x->size)) {
				return (SetError(err, "segment " + x->name + " and " + y->name + " overlapped"));
			}
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// SymbolAddress
// Desc		: 公開シンボルの絶対アドレス
//--------------------------------------------------------------------------------------------------
static u32 SymbolAddress(const WORK *w, const SYMBOL *s)
{
	const LINKOBJ *o = &w->objs[s->obj];
	return (w->groups[o->segGroup[s->seg]].base + o->segOffset[s->seg] + s->offset);
}
//--------------------------------------------------------------------------------------------------
// SpecialSymbol
// Desc		: 特殊シンボル _S<名前>、_E<名前> を探す
// Param	: 作業
//			: 名前
//			: 値の格納先
//			: セグメントの格納先
// Return	: 見つかれば true
//--------------------------------------------------------------------------------------------------
static bool SpecialSymbol(const WORK *w, const std::string &name, u32 *value, int *group)
{
	if ((name.size() < 3) || (name[0] != '_') || ((name[1] != 'S') && (name[1] != 'E'))) {
		return (false);
	}
	std::map<std::string, int>::const_iterator it = w->groupIndex.find(name.substr(2));
	if (it == w->groupIndex.end()) {
		return (false);
	}
	const GROUP *g = &w->groups[it->second];
	u32 v = g->base;
	if (name[1] == 'E') {
		v += g->size;			// 最後のバイトの次（実物の fxlk のマップで確認）
	}
	if (g->offset) {
		v += LK_GP_OFFSET;
	}
	*value = v;
	*group = it->second;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Target
// Desc		: リロケーションの参照先の値を求める
// Param	: 作業
//			: 対象の .o の番号
//			: リロケーション
//			: 値の格納先
//			: 参照先のグループ（絶対アドレスのときは -1）
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Target(const WORK *w, int objIndex, const HURELOC *r, u32 *value, int *group, std::string *err)
{
	const LINKOBJ *o = &w->objs[objIndex];
	if ((r->flag == HUREL_FLAG_ABS) && (r->seg == 0)) {
		*value = r->value;
		*group = -1;
		return (true);
	}
	if (r->seg == HUREL_SEG_EXTERN) {
		if ((r->value == 0) || (r->value > o->file.externs.size())) {
			return (SetError(err, o->name + ": extern symbol index out of range: " + Hex(r->value)));
		}
		const std::string *name = &o->file.externs[r->value - 1];
		std::map<std::string, SYMBOL>::const_iterator it = w->symbols.find(*name);
		if (it != w->symbols.end()) {
			*value = SymbolAddress(w, &it->second);
			*group = w->objs[it->second.obj].segGroup[it->second.seg];
			return (true);
		}
		if (SpecialSymbol(w, *name, value, group)) {
			*group = -1;		// 特殊シンボルは、gp 相対（種類 0x05）の参照先にはできない
			return (true);
		}
		return (SetError(err, o->name + ": undefined symbol: " + *name));
	}
	std::map<u32, int>::const_iterator it = o->idToSeg.find(r->seg);
	if (it == o->idToSeg.end()) {
		return (SetError(err, o->name + ": relocation refers to unknown segment id: " + Hex(r->seg)));
	}
	int g = o->segGroup[it->second];
	*value = w->groups[g].base + o->segOffset[it->second] + r->value;
	*group = g;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Apply
// Desc		: リロケーションを1つ適用する
// Param	: 作業
//			: 対象の .o の番号
//			: セグメント（配列の位置）
//			: リロケーション
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Apply(WORK *w, int objIndex, int segIndex, const HURELOC *r, std::string *err)
{
	const LINKOBJ *o = &w->objs[objIndex];
	const HUSEGMENT *seg = &o->file.segments[segIndex];
	GROUP *g = &w->groups[o->segGroup[segIndex]];
	u32 fieldSize = ((r->kind == HUREL_KIND_JAL26) || (r->kind == HUREL_KIND_WORD32)) ? 4 : 2;
	if ((u64)r->pos + fieldSize > seg->size) {
		return (SetError(err, o->name + ": relocation position outside segment " + seg->name + ": " + Hex(r->pos)));
	}
	u8 *p = &g->data[o->segOffset[segIndex] + r->pos];

	u32 value;
	int tgt;
	if (!Target(w, objIndex, r, &value, &tgt, err)) {
		return (false);
	}
	u32 hw1 = (u32)p[0] | ((u32)p[1] << 8);
	u32 hw2 = (fieldSize == 4) ? ((u32)p[2] | ((u32)p[3] << 8)) : 0;
	bool zero;
	switch (r->kind) {
	case HUREL_KIND_JAL26:
		zero = (((hw1 & 0x3FF) | hw2) == 0);
		break;
	case HUREL_KIND_WORD32:
		zero = ((hw1 | hw2) == 0);
		break;
	default:
		zero = (hw1 == 0);
		break;
	}
	if (!zero) {
		return (SetError(err, o->name + ": value exists at relocation place (addend not supported): " + seg->name + "+" + Hex(r->pos)));
	}

	switch (r->kind) {
	case HUREL_KIND_HI1: {
		u32 hi = ((value >> 16) + ((value >> 15) & 1)) & 0xFFFF;
		p[0] = (u8)hi;
		p[1] = (u8)(hi >> 8);
		break;
	}
	case HUREL_KIND_LO16:
		p[0] = (u8)value;
		p[1] = (u8)(value >> 8);
		break;
	case HUREL_KIND_WORD32:
		p[0] = (u8)value;
		p[1] = (u8)(value >> 8);
		p[2] = (u8)(value >> 16);
		p[3] = (u8)(value >> 24);
		break;
	case HUREL_KIND_DISP16: {
		s32 off;
		if ((tgt >= 0) && w->groups[tgt].zero) {
			off = (s32)value;				// 0x0000〜0x7FFF と 0xFFFF8000〜0xFFFFFFFF だけが入る
		}
		else if ((tgt >= 0) && w->groups[tgt].offset) {
			u32 gp;
			GpBase(w, &gp);
			off = (s32)(value - gp);
		}
		else {
			return (SetError(err, o->name + ": 16 bit offset (kind 0x05) target is not in a zero/offset class segment: " + seg->name + "+" + Hex(r->pos)));
		}
		if ((off < -0x8000) || (off > 0x7FFF)) {
			return (SetError(err, o->name + ": 16 bit offset out of range (zero or gp relative): " + seg->name + "+" + Hex(r->pos)));
		}
		p[0] = (u8)off;
		p[1] = (u8)((u32)off >> 8);
		break;
	}
	case HUREL_KIND_JAL26: {
		u32 pc = g->base + o->segOffset[segIndex] + r->pos;
		s32 disp = (s32)(value - pc);
		if ((disp & 1) != 0) {
			return (SetError(err, o->name + ": jump target is odd address: " + seg->name + "+" + Hex(r->pos)));
		}
		if ((disp < -0x2000000) || (disp > 0x1FFFFFF)) {
			return (SetError(err, o->name + ": relative jump out of range (26 bit): " + seg->name + "+" + Hex(r->pos)));
		}
		u32 d = (u32)disp;
		hw1 |= (d >> 16) & 0x3FF;
		hw2 = d & 0xFFFF;
		p[0] = (u8)hw1;
		p[1] = (u8)(hw1 >> 8);
		p[2] = (u8)hw2;
		p[3] = (u8)(hw2 >> 8);
		break;
	}
	default:
		return (SetError(err, o->name + ": unsupported relocation kind"));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// initConfig
// Desc		: 設定の初期値にする
//--------------------------------------------------------------------------------------------------
void initConfig(LKCONFIG *config)
{
	config->base = LK_BASE_DEFAULT;
	config->stamp = 0;
	config->noOverlapCheck = false;
	config->places.clear();
}
//--------------------------------------------------------------------------------------------------
// link
// Desc		: リンクする
// Param	: .o の並び
//			: .A の並び
//			: 設定
//			: 出力（.ex）
//			: エラーメッセージの格納先（nullptr でもよい）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool link(const std::vector<LKOBJECT> *objects, const std::vector<LKLIBRARY> *libs, const LKCONFIG *config,
	HUFILE *out, std::string *err, LKINFO *info)
{
	if (info != nullptr) {
		info->modules.clear();
		info->symbols.clear();
	}
	WORK w;
	w.libs = libs;
	for (size_t i = 0; i < objects->size(); i++) {
		if (!AddObject(&w, (*objects)[i].name, &(*objects)[i].file, err)) {
			return (false);
		}
	}
	if (!BuildLibIndex(&w, err) || !ResolveExterns(&w, err)) {
		return (false);
	}
	if (!BuildGroups(&w, err) || !Place(&w, config, err)) {
		return (false);
	}

	// 未解決の外部参照を、まとめて報告する 
	std::set<std::string> undefined;
	for (size_t i = 0; i < w.objs.size(); i++) {
		for (size_t k = 0; k < w.objs[i].file.externs.size(); k++) {
			const std::string *n = &w.objs[i].file.externs[k];
			u32 v;
			int g;
			if ((w.symbols.count(*n) == 0) && !SpecialSymbol(&w, *n, &v, &g)) {
				undefined.insert(*n);
			}
		}
	}
	if (!undefined.empty()) {
		std::string msg = "undefined symbol(s):";
		for (std::set<std::string>::const_iterator it = undefined.begin(); it != undefined.end(); ++it) {
			msg += " " + *it;
		}
		return (SetError(err, msg));
	}

	// リロケーション 
	for (size_t i = 0; i < w.objs.size(); i++) {
		for (size_t s = 0; s < w.objs[i].file.segments.size(); s++) {
			const HUSEGMENT *seg = &w.objs[i].file.segments[s];
			if (seg->cmd.empty()) {
				continue;
			}
			std::vector<HURELOC> relocs;
			std::string e;
			if (!decodeRelocs(&seg->cmd, &relocs, &e)) {
				return (SetError(err, w.objs[i].name + ": segment " + seg->name + ": " + e));
			}
			if (!relocs.empty() && (seg->flags & HUSEG_FLAG_BSS)) {
				return (SetError(err, w.objs[i].name + ": bss segment " + seg->name + " has relocation"));
			}
			for (size_t k = 0; k < relocs.size(); k++) {
				if (!Apply(&w, (int)i, (int)s, &relocs[k], err)) {
					return (false);
				}
			}
		}
	}

	// 出力 
	init(out, HUKIND_EXE);
	out->stamp = config->stamp;
	for (size_t g = 0; g < w.groups.size(); g++) {
		HUSEGMENT seg;
		seg.name = w.groups[g].name;
		seg.flags = w.groups[g].flags | HUSEG_FLAG_EXE;
		seg.address = w.groups[g].base;
		seg.kind = HUSEG_KIND_MAKE(g + 1);
		seg.extra = 0;
		seg.size = w.groups[g].size;
		seg.data = w.groups[g].data;
		out->segments.push_back(seg);
	}
	// 公開シンボルの形: シンボルのセグメントで決める。offset クラスは 0xA6（gp との差とアドレス）、終わりが
	// 24bit を超えるセグメントは 0xA2（32bit）、それ以外は 0xA0（24bit）
	u32 gp = 0;
	GpBase(&w, &gp);
	for (size_t i = 0; i < w.objs.size(); i++) {
		for (size_t k = 0; k < w.objs[i].file.publics.size(); k++) {
			const std::string *n = &w.objs[i].file.publics[k].name;
			const SYMBOL *sy = &w.symbols[*n];
			u32 addr = SymbolAddress(&w, sy);
			const GROUP *g = &w.groups[w.objs[sy->obj].segGroup[sy->seg]];
			HUSYMBOL s;
			s.name = *n;
			if (g->offset) {
				s.attr = HUSYM_ATTR_GP;
				s.value = addr - gp;
				s.address = addr;
			}
			else if ((addr > 0x00FFFFFFu) || ((g->size != 0) && ((u64)g->base + g->size - 1 > 0x00FFFFFFu))) {
				s.attr = HUSYM_ATTR_WIDE;
				s.value = addr;
			}
			else {
				s.value = HUSYM_EXE_MAKE(addr);
			}
			out->publics.push_back(s);
			if (info != nullptr) {
				LKINFOSYMBOL is;
				is.name = *n;
				is.gp = g->offset;
				is.value = g->offset ? s.value : addr;
				is.address = addr;
				is.file = (u32)sy->obj + 1;
				info->symbols.push_back(is);
			}
		}
	}
	if (info != nullptr) {
		for (size_t i = 0; i < w.objs.size(); i++) {
			LKINFOMODULE m;
			m.name = w.objs[i].name;
			for (size_t k = 0; k < w.objs[i].file.segments.size(); k++) {
				const HUSEGMENT *sg = &w.objs[i].file.segments[k];
				if (sg->size == 0) {
					continue;
				}
				LKINFOSEG is;
				is.name = sg->name;
				is.start = w.groups[w.objs[i].segGroup[k]].base + w.objs[i].segOffset[k];
				is.size = sg->size;
				is.end = is.start + sg->size - 1;
				m.segments.push_back(is);
			}
			info->modules.push_back(m);
		}
		for (size_t g = 0; g < w.groups.size(); g++) {
			for (int e = 0; e < 2; e++) {
				u32 v;
				int dummy;
				LKINFOSYMBOL is;
				is.name = std::string("_") + (e ? "E" : "S") + w.groups[g].name;
				SpecialSymbol(&w, is.name, &v, &dummy);
				is.value = v;
				is.gp = w.groups[g].offset;			// 「値/アドレス/」の形。_S は実機で確認、_E は未確認（同じ形にした）
				is.address = w.groups[g].offset ? (v - 0x8000) : v;
				is.file = 1;
				info->symbols.push_back(is);
			}
		}
	}
	return (true);
}

}	// lk
}	// c62dev
