//--------------------------------------------------------------------------------------------------
// File		: linker.cpp
// Desc		: リンカーの本体
//--------------------------------------------------------------------------------------------------
#include "linker.h"
#include "lib/hufile/hucalc.h"
#include <algorithm>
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

// セグメントのクラス。-p の指定がないものを、続けて置く順
#define	CLASS_TEXT				(0)
#define	CLASS_DATA				(1)
#define	CLASS_OFFSET_DATA		(2)
#define	CLASS_OFFSET_BSS		(3)
#define	CLASS_BSS				(4)
#define	CLASS_ZERO				(5)
#define	CLASS_COUNT				(6)

// 同じ名前のセグメントをつないだもの
struct GROUP {
	std::string			name;
	u32					flags;
	bool				bss;
	bool				zero;			// zero クラス
	bool				offset;			// offset クラス（gp 相対）
	u32					number;			// .ex に書くセグメント番号
	size_t				appear;			// .o に出てきた順
	bool				placed;
	bool				hasOrigin;		// アドレスが .o で決まっている（.text "名前",アドレス など）
	u32					size;
	u32					base;
	std::vector<u8>		data;
};

// 公開シンボル
struct SYMBOL {
	int					obj;
	int					seg;		// セグメント（配列の位置）。-1 なら数（.equ を公開したもの）
	u32					offset;
};

// 作業の全体
struct WORK {
	std::vector<LINKOBJ>				objs;
	std::vector<GROUP>					groups;
	std::map<std::string, SYMBOL>		symbols;
	std::map<std::string, int>			groupIndex;
	std::vector<std::vector<HUFILE> >	memberFiles;		// .A の部品を読んだもの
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
		if ((id != 0) && (it == o.idToSeg.end())) {
			return (SetError(err, name + ": symbol " + p->name + " refers to unknown segment id: " + Hex(id)));
		}
		if (w->symbols.count(p->name) != 0) {
			return (SetError(err, name + ": symbol " + p->name + " multi definition (also in " + w->objs[w->symbols[p->name].obj].name + ")"));
		}
		SYMBOL s;
		s.obj = index;
		s.seg = (id != 0) ? it->second : -1;
		s.offset = wide ? p->value : HUSYM_OBJ_OFF(p->value);
		w->symbols[p->name] = s;
	}
	w->objs.push_back(o);
	return (true);
}
//--------------------------------------------------------------------------------------------------
// LoadMembers
// Desc		: .A の部品を読む
// Param	: 作業
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool LoadMembers(WORK *w, std::string *err)
{
	w->memberFiles.resize(w->libs->size());
	for (size_t l = 0; l < w->libs->size(); l++) {
		const LKLIBRARY *lib = &(*w->libs)[l];
		w->memberFiles[l].resize(lib->lib.members.size());
		for (size_t m = 0; m < lib->lib.members.size(); m++) {
			const HULIBMEMBER *mem = &lib->lib.members[m];
			std::string e;
			if (!load(mem->data.data(), mem->data.size(), &w->memberFiles[l][m], &e)) {
				return (SetError(err, lib->name + ": member " + mem->name + ": " + e));
			}
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// UpdateWanted
// Desc		: 取り込んだ .o に合わせて、探すものを書き換える。公開しているものを除き、まだ定義がない外部シンボルを加える
// Param	: 作業
//			: .o
//			: 探すもの
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void UpdateWanted(const WORK *w, const HUFILE *file, std::set<std::string> *wanted)
{
	for (size_t k = 0; k < file->publics.size(); k++) {
		wanted->erase(file->publics[k].name);
	}
	for (size_t k = 0; k < file->externs.size(); k++) {
		if (w->symbols.count(file->externs[k]) == 0) {
			wanted->insert(file->externs[k]);
		}
	}
}
//--------------------------------------------------------------------------------------------------
// AddLibrary
// Desc		: 1つの .A から、未解決の外部シンボルを公開している部品を取り込む。
//			: 部品の表を先頭から見て、取り込んだものがあれば、先頭からもう一度見る
// Param	: 作業
//			: .A の番号
//			: 未解決のもの（取り込んだ分だけ、書き換える）
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool AddLibrary(WORK *w, size_t index, std::set<std::string> *wanted, std::string *err)
{
	const LKLIBRARY *lib = &(*w->libs)[index];
	bool added = true;
	while (added) {
		added = false;
		for (size_t m = 0; m < lib->lib.members.size(); m++) {
			const HUFILE *file = &w->memberFiles[index][m];
			bool need = false;
			for (size_t k = 0; (k < file->publics.size()) && !need; k++) {
				need = (wanted->count(file->publics[k].name) != 0);
			}
			if (!need) {
				continue;
			}
			if (!AddObject(w, lib->name + "(" + lib->lib.members[m].name + ")", file, err)) {
				return (false);
			}
			UpdateWanted(w, file, wanted);
			added = true;
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// AddInputs
// Desc		: 入力の .o と .A を、コマンドラインに書かれた順に取り込む。.A は、その時点で未解決のものだけを調べて、
//			: 前のものには戻らない（FXLK.TXT 3.3）
// Param	: 作業
//			: 入力の .o
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool AddInputs(WORK *w, const std::vector<LKOBJECT> *objects, std::string *err)
{
	std::set<std::string> wanted;		// 未解決のもの。特殊シンボルも混ざるので、残ってもここではエラーにしない 
	size_t l = 0;
	for (size_t i = 0; i <= objects->size(); i++) {
		while ((l < w->libs->size()) && (((*w->libs)[l].after <= i) || (i == objects->size()))) {
			if (!AddLibrary(w, l, &wanted, err)) {
				return (false);
			}
			l++;
		}
		if (i < objects->size()) {
			const LKOBJECT *o = &(*objects)[i];
			if (!AddObject(w, o->name, &o->file, err)) {
				return (false);
			}
			UpdateWanted(w, &o->file, &wanted);
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// BuildGroups
// Desc		: 同じ名前のセグメントをつなぐ。並びは、-p に書いた順、そのあとに、.o に出てきた順（実物の .ex の並び）
// Param	: 作業
//			: 設定
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool BuildGroups(WORK *w, const LKCONFIG *cfg, std::string *err)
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
				g.flags = seg->flags & ~HUSEG_FLAG_EXE;
				g.bss = ((seg->flags & HUSEG_FLAG_BSS) != 0);
				g.zero = ((seg->flags & HUSEG_FLAG_ZERO) != 0);
				g.offset = ((seg->flags & HUSEG_FLAG_OFFSET) != 0);
				g.number = 0;
				g.appear = found.size();
				g.placed = false;
				g.hasOrigin = false;
				g.size = 0;
				g.base = 0;
				idx[seg->name] = (int)found.size();
				found.push_back(g);
				it = idx.find(seg->name);
			}
			GROUP *g = &found[it->second];
			if (seg->flags & HUSEG_FLAG_EXE) {
				if (g->hasOrigin) {
					return (SetError(err, o->name + ": invalid segment origin (" + seg->name + ")"));
				}
				g->hasOrigin = true;
				g->base = seg->address;
			}
			if (g->flags != (seg->flags & ~HUSEG_FLAG_EXE)) {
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
	// 並べ替える（-p に書いたものが先。番号は、使われなかった名前の分も数える） 
	std::vector<int> order;
	std::vector<bool> listed(found.size(), false);
	u32 number = 0;
	for (size_t p = 0; p < cfg->places.size(); p++) {
		for (size_t k = 0; k < cfg->places[p].segments.size(); k++) {
			number++;
			std::map<std::string, int>::const_iterator it = idx.find(cfg->places[p].segments[k]);
			if ((it != idx.end()) && !listed[it->second]) {
				listed[it->second] = true;
				found[it->second].number = number;
				order.push_back(it->second);
			}
		}
	}
	for (size_t g = 0; g < found.size(); g++) {
		if (!listed[g]) {
			found[g].number = ++number;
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
// PlaceClass
// Desc		: 続けて置くときの順番になるクラスを求める
// Param	: グループ
// Return	: CLASS_*
//--------------------------------------------------------------------------------------------------
static int PlaceClass(const GROUP *g)
{
	if (g->zero) {
		return (CLASS_ZERO);
	}
	if (g->offset) {
		return (g->bss ? CLASS_OFFSET_BSS : CLASS_OFFSET_DATA);
	}
	if (g->bss) {
		return (CLASS_BSS);
	}
	return ((g->flags & HUSEG_FLAG_TEXT) ? CLASS_TEXT : CLASS_DATA);
}
//--------------------------------------------------------------------------------------------------
// ByPlaceOrder
// Desc		: 続けて置く順に並べるときの比較。クラスの順、同じクラスなら .o に出てきた順
// Param	: 比べるもの
//			: 比べるもの
// Return	: a が先なら true
//--------------------------------------------------------------------------------------------------
static bool ByPlaceOrder(const GROUP *a, const GROUP *b)
{
	int ca = PlaceClass(a);
	int cb = PlaceClass(b);
	return ((ca != cb) ? (ca < cb) : (a->appear < b->appear));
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
	// .o でアドレスが決まっているもの 
	for (size_t i = 0; i < w->groups.size(); i++) {
		GROUP *g = &w->groups[i];
		if (!g->hasOrigin) {
			continue;
		}
		g->placed = true;
		if ((u64)g->base + g->size > 0x100000000ull) {
			return (SetError(err, "segment " + g->name + " exceeds 32 bit address"));
		}
	}
	for (size_t p = 0; p < cfg->places.size(); p++) {
		const LKPLACE *pl = &cfg->places[p];
		u64 cursor = pl->address;
		for (size_t k = 0; k < pl->segments.size(); k++) {
			std::map<std::string, int>::const_iterator it = w->groupIndex.find(pl->segments[k]);
			if (it == w->groupIndex.end()) {
				continue;		// その名前のセグメントがなければ、何もしない 
			}
			GROUP *g = &w->groups[it->second];
			if (g->hasOrigin) {
				return (SetError(err, "invalid segment origin (" + g->name + ")"));
			}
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
	// 残りは、クラスごとにまとめて、.o に出てきた順に、続きに置く。同じクラスに -p で置いたものがあれば、その一番後ろより
	// 前には置かない。zero クラスだけは、ほかと別に、0 から置く 
	std::vector<GROUP *> list;
	u64 placedEnd[CLASS_COUNT] = { 0 };
	for (size_t i = 0; i < w->groups.size(); i++) {
		GROUP *g = &w->groups[i];
		list.push_back(g);
		if (g->placed) {
			u64 *end = &placedEnd[PlaceClass(g)];
			*end = std::max(*end, (u64)g->base + g->size);
		}
	}
	std::sort(list.begin(), list.end(), ByPlaceOrder);
	u64 cursor = cfg->base;
	int current = -1;
	for (size_t i = 0; i < list.size(); i++) {
		GROUP *g = list[i];
		int c = PlaceClass(g);
		if (c != current) {
			current = c;
			cursor = (c == CLASS_ZERO) ? placedEnd[c] : std::max(cursor, placedEnd[c]);
		}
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
	if (s->seg < 0) {
		return (s->offset);
	}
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
// Desc		: 1つの参照の値を求める
// Param	: 作業
//			: 対象の .o の番号
//			: セグメント番号（0 は数、HUREL_SEG_EXTERN は外部シンボル）
//			: オフセット、外部シンボルの番号、または数
//			: 値の格納先
//			: 参照先のグループの格納先（数と特殊シンボルは -1）
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Target(const WORK *w, int objIndex, u8 seg, u32 number, u32 *value, int *group, std::string *err)
{
	const LINKOBJ *o = &w->objs[objIndex];
	*group = -1;
	if (seg == 0) {
		*value = number;
		return (true);
	}
	if (seg == HUREL_SEG_EXTERN) {
		if ((number == 0) || (number > o->file.externs.size())) {
			return (SetError(err, o->name + ": extern symbol index out of range: " + Hex(number)));
		}
		const std::string *name = &o->file.externs[number - 1];
		std::map<std::string, SYMBOL>::const_iterator it = w->symbols.find(*name);
		if (it != w->symbols.end()) {
			*value = SymbolAddress(w, &it->second);
			if (it->second.seg >= 0) {
				*group = w->objs[it->second.obj].segGroup[it->second.seg];
			}
			return (true);
		}
		int special;
		if (SpecialSymbol(w, *name, value, &special)) {
			return (true);
		}
		return (SetError(err, o->name + ": undefined symbol: " + *name));
	}
	std::map<u32, int>::const_iterator it = o->idToSeg.find(seg);
	if (it == o->idToSeg.end()) {
		return (SetError(err, o->name + ": relocation refers to unknown segment id: " + Hex(seg)));
	}
	*group = o->segGroup[it->second];
	*value = w->groups[*group].base + o->segOffset[it->second] + number;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Evaluate
// Desc		: リロケーションの値を求める
// Param	: 作業
//			: 対象の .o の番号
//			: リロケーション
//			: 値の格納先
//			: 参照先のグループの格納先（数、特殊シンボル、計算の手順なら -1）
//			: エラーメッセージの格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool Evaluate(const WORK *w, int objIndex, const HURELOC *r, u32 *value, int *group, std::string *err)
{
	// 16ビットのオフセットに書くとき、offset クラスのシンボルの値は、gp との差 
	bool relative = (r->kind == HUREL_KIND_DISP16) || (r->kind == HUREL_KIND_HALF);
	u32 gp = 0;
	GpBase(w, &gp);
	if (r->flag != HUREL_FLAG_STORE) {
		if (!Target(w, objIndex, r->seg, r->value, value, group, err)) {
			return (false);
		}
		*value += r->addend;
		if (relative && (*group >= 0) && w->groups[*group].offset) {
			*value -= gp;
		}
		return (true);
	}

	// 計算の手順。値の数が合っていることは、decodeRelocs が確かめている 
	std::vector<u32> stack;
	for (size_t i = 0; i < r->terms.size(); i++) {
		const HUTERM *t = &r->terms[i];
		if (!t->isOp) {
			u32 v;
			if (!Target(w, objIndex, t->code, t->value, &v, group, err)) {
				return (false);
			}
			if (relative && (*group >= 0) && w->groups[*group].offset) {
				v -= gp;
			}
			stack.push_back(v);
			continue;
		}
		HuOperator op = (HuOperator)t->code;
		std::string e;
		bool ok;
		if (isUnaryOperator(op)) {
			ok = calcUnary(op, &stack.back(), &e);
		}
		else {
			u32 right = stack.back();
			stack.pop_back();
			ok = calcBinary(op, stack.back(), right, &stack.back(), &e);
		}
		if (!ok) {
			return (SetError(err, w->objs[objIndex].name + ": " + e));
		}
	}
	*group = -1;
	*value = stack.back();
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
	// 書き込み方ごとの、書き換えるビットと、値の範囲。範囲を調べないものは low == high 
	static const struct {
		u16			kind;
		u32			size;		// 書き換える場所のバイト数
		u32			mask;		// 書き換えるビット（リトルエンディアンで読んだ値）
		s32			low;
		s32			high;
		const char	*error;
	} Fields[] = {
		{ HUREL_KIND_BYTE,		1,	0x000000FFu,	-128,		255,		"byte out of range" },
		{ HUREL_KIND_HALF,		2,	0x0000FFFFu,	-32768,		65535,		"word out of range" },
		{ HUREL_KIND_WORD32,	4,	0xFFFFFFFFu,	0,			0,			nullptr },
		{ HUREL_KIND_DISP16,	2,	0x0000FFFFu,	-32768,		32767,		"16 bit offset out of range (zero or gp relative)" },
		{ HUREL_KIND_LO16,		2,	0x0000FFFFu,	0,			0,			nullptr },
		{ HUREL_KIND_HI16,		2,	0x0000FFFFu,	0,			0,			nullptr },
		{ HUREL_KIND_HI1,		2,	0x0000FFFFu,	0,			0,			nullptr },
		{ HUREL_KIND_IMM5,		2,	0x0000001Fu,	0,			31,			"illegal immediate size" },
		{ HUREL_KIND_IMM5S,		2,	0x0000001Fu,	-16,		15,			"illegal immediate size" },
		{ HUREL_KIND_DISP9,		2,	0x000001FFu,	-256,		255,		"relative jump out of range (9 bit)" },
		{ HUREL_KIND_JAL26,		4,	0xFFFF03FFu,	-0x2000000,	0x1FFFFFF,	"relative jump out of range (26 bit)" },
	};
	const LINKOBJ *o = &w->objs[objIndex];
	const HUSEGMENT *seg = &o->file.segments[segIndex];
	GROUP *g = &w->groups[o->segGroup[segIndex]];
	std::string place = seg->name + "+" + Hex(r->pos);
	size_t f = 0;
	while (Fields[f].kind != r->kind) {
		f++;
		if (f >= sizeof(Fields) / sizeof(Fields[0])) {
			return (SetError(err, o->name + ": unsupported relocation kind"));
		}
	}
	if ((u64)r->pos + Fields[f].size > seg->size) {
		return (SetError(err, o->name + ": relocation position outside segment " + seg->name + ": " + Hex(r->pos)));
	}
	u8 *p = &g->data[o->segOffset[segIndex] + r->pos];
	u32 word = 0;
	for (u32 i = 0; i < Fields[f].size; i++) {
		word |= (u32)p[i] << (i * 8);
	}
	if ((word & Fields[f].mask) != 0) {
		return (SetError(err, o->name + ": value exists at relocation place (addend not supported): " + place));
	}

	u32 value;
	int tgt;
	if (!Evaluate(w, objIndex, r, &value, &tgt, err)) {
		return (false);
	}
	bool jump = (r->kind == HUREL_KIND_JAL26) || (r->kind == HUREL_KIND_DISP9);
	if (jump) {
		value -= g->base + o->segOffset[segIndex] + r->pos;
		if ((value & 1) != 0) {
			return (SetError(err, o->name + ": jump target is odd address: " + place));
		}
	}
	// 普通のセグメントのアドレスは、16ビットのオフセットには入らない 
	if ((r->kind == HUREL_KIND_DISP16) && (tgt >= 0) && !w->groups[tgt].zero && !w->groups[tgt].offset) {
		return (SetError(err, o->name + ": 16 bit offset (kind 0x05) target is not in a zero/offset class segment: " + place));
	}
	if ((Fields[f].low != Fields[f].high) && (((s32)value < Fields[f].low) || ((s32)value > Fields[f].high))) {
		return (SetError(err, o->name + ": " + Fields[f].error + ": " + place));
	}

	switch (r->kind) {
	case HUREL_KIND_HI16:
		value >>= 16;
		break;
	case HUREL_KIND_HI1:
		value = (value >> 16) + ((value >> 15) & 1);
		break;
	case HUREL_KIND_JAL26:
		// 1つ目のハーフワードに上の10ビット、2つ目に下の16ビット 
		value = ((value >> 16) & 0x3FF) | (value << 16);
		break;
	default:
		break;
	}
	word |= value & Fields[f].mask;
	for (u32 i = 0; i < Fields[f].size; i++) {
		p[i] = (u8)(word >> (i * 8));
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
// ByAddress
// Desc		: 公開シンボルを、アドレスの順に並べるときの比較
// Param	: 比べるもの（アドレスと名前）
//			: 比べるもの
// Return	: a が先なら true
//--------------------------------------------------------------------------------------------------
static bool ByAddress(const std::pair<u32, std::string> &a, const std::pair<u32, std::string> &b)
{
	return (a.first < b.first);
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
	if (!LoadMembers(&w, err) || !AddInputs(&w, objects, err)) {
		return (false);
	}
	if (!BuildGroups(&w, config, err) || !Place(&w, config, err)) {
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
		seg.kind = HUSEG_KIND_MAKE(w.groups[g].number);
		seg.extra = 0;
		seg.size = w.groups[g].size;
		seg.data = w.groups[g].data;
		out->segments.push_back(seg);
	}
	// 公開シンボルの形: offset クラスは 0xA6（gp との差とアドレス）、アドレスが 0xFFFF を超えるものは 0xA2（32bit）、
	// それ以外は 0xA0。並びは、アドレスの順（同じアドレスなら、取り込んだ順）
	std::vector<std::pair<u32, std::string> > sorted;
	for (size_t i = 0; i < w.objs.size(); i++) {
		for (size_t k = 0; k < w.objs[i].file.publics.size(); k++) {
			const std::string *n = &w.objs[i].file.publics[k].name;
			sorted.push_back(std::make_pair(SymbolAddress(&w, &w.symbols[*n]), *n));
		}
	}
	std::stable_sort(sorted.begin(), sorted.end(), ByAddress);
	u32 gp = 0;
	GpBase(&w, &gp);
	for (size_t i = 0; i < sorted.size(); i++) {
		const SYMBOL *sy = &w.symbols[sorted[i].second];
		u32 addr = sorted[i].first;
		bool offset = (sy->seg >= 0) && w.groups[w.objs[sy->obj].segGroup[sy->seg]].offset;
		HUSYMBOL s;
		s.name = sorted[i].second;
		if (offset) {
			s.attr = HUSYM_ATTR_GP;
			s.value = addr - gp;
			s.address = addr;
		}
		else if (addr > 0xFFFF) {
			s.attr = HUSYM_ATTR_WIDE;
			s.value = addr;
		}
		else {
			s.value = HUSYM_EXE_MAKE(addr);
		}
		out->publics.push_back(s);
		if (info != nullptr) {
			LKINFOSYMBOL is;
			is.name = s.name;
			is.gp = offset;
			is.value = offset ? s.value : addr;
			is.address = addr;
			is.file = (u32)sy->obj + 1;
			info->symbols.push_back(is);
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
