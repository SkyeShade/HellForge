/* The editor's catalogue (catalog.h). */
#include <ctype.h>
#include <stdlib.h>
#include <algorithm>
#include <iterator>
#include "catalog.h"
#include "hellforge_mod.h"
#include "json.h"

using hfjson::Value;

namespace catalog
{
bool Row::Whole() const { return type != HF_TYPE_F32; }

const Row::Option* Row::OptionOf(double value) const
{
    for (auto& o : options) if (o.value == value) return &o;
    return nullptr;
}

int Category::Count() const
{
    int n = 0;
    for (auto& p : parts) n += (int)p.rows.size();
    return n;
}

std::vector<Object*> Catalog::Of(const std::string& nav) const
{
    std::vector<Object*> out;
    for (auto& o : objects) if (o->visible && o->category == nav) out.push_back(o.get());
    return out;
}

const std::vector<Row*>& Catalog::Siblings(const Row* row) const
{
    static const std::vector<Row*> none;
    auto found = byLink.find(row->link);
    return found != byLink.end() ? found->second : none;
}

const Row::Option* Catalog::Reference(const std::string& pick, double value) const
{
    auto list = references.find(pick);
    if (list != references.end())
        for (auto& o : list->second) if (o.value == value) return &o;
    return nullptr;
}

static std::string ProjectileTitle(const HfContent& content, const std::string& identity)
{
    if (content.size >= offsetof(HfContent, title) + sizeof content.title && content.title && content.title[0])
        return content.title;
    size_t colon = identity.rfind(':');
    return colon != std::string::npos && colon + 1 < identity.size() ? identity.substr(colon + 1) : identity;
}

bool IsCopiedProjectile(const Row& row) { return row.category == "mod:copied-projectile"; }

static uint32_t SourceKind(const Row& row)
{
    if (row.pick == "projectile") return HF_KIND_PROJECTILE;
    if (!IsCopiedProjectile(row)) return 0;
    if (row.component == "CopiedProjectileLink") return HF_KIND_DAMAGE;
    if (row.component == "ProjectileSettings" && (row.offset == 144 || row.offset == 156)) return HF_KIND_EXPLOSION;
    return 0;
}

std::string CopiedSourcePrefix(const Row& row)
{
    const auto kind = SourceKind(row);
    if (kind == HF_KIND_DAMAGE) return COPIED_DAMAGE_SOURCE;
    if (kind == HF_KIND_EXPLOSION || kind == HF_KIND_PROJECTILE) return row.key + ".source/";
    return {};
}

/* Stock category schemas cannot accept a name-qualified field key. Store just their custom
 * references in the editor's mod values, which replay after declarations are available. */
static constexpr char PROJECTILE_SOURCE[] = "mod:projectile-source/";
std::string SourceCategory(const Row& row)
{
    return row.pick == "projectile" && row.category.rfind("mod:", 0) != 0 ? PROJECTILE_SOURCE + row.category : row.category;
}

static uint32_t FirstModSource(uint32_t kind)
{
    if (kind == HF_KIND_PROJECTILE) return 351;
    return kind == HF_KIND_DAMAGE ? 650 : FIRST_MOD_EXPLOSION;
}

static bool WholeId(double value) { return value >= 0 && value <= UINT32_MAX && (uint32_t)value == value; }

static bool StockSource(uint32_t kind, double value)
{
    return WholeId(value) && value < FirstModSource(kind) && (value != 0 || kind == HF_KIND_EXPLOSION);
}

void Catalog::SyncModSources(const std::vector<HfContent>& installed)
{
    modSourceIds.clear();
    modSourceKeys.clear();
    for (const HfContent& item : installed)
    {
        if ((item.kind != HF_KIND_DAMAGE && item.kind != HF_KIND_EXPLOSION && item.kind != HF_KIND_PROJECTILE) || item.id < FirstModSource(item.kind) ||
            item.id > UINT32_MAX || !item.mod || !*item.mod || !item.name || !*item.name) continue;
        const std::string owner = item.mod;
        const std::string identity = std::to_string(owner.size()) + ":" + owner + item.name;
        const auto id = std::make_pair(item.kind, (uint32_t)item.id);
        const auto name = std::make_pair(item.kind, identity);
        if (modSourceKeys.count(id) || modSourceIds.count(name)) continue;
        modSourceKeys.emplace(id, identity);
        modSourceIds.emplace(name, id.second);
    }
}

bool Catalog::CopiedSourceSlotsChanged(const Row& row, const decltype(modSourceKeys)& before) const
{
    const auto kind = SourceKind(row);
    if (!kind) return false;
    const auto first = std::make_pair(kind, uint32_t{0});
    const auto last = std::make_pair(kind, UINT32_MAX);
    return !std::equal(before.lower_bound(first), before.upper_bound(last),
        modSourceKeys.lower_bound(first), modSourceKeys.upper_bound(last));
}

std::string Catalog::CopiedSourceSaveKey(const Row& row, double value) const
{
    const auto kind = SourceKind(row);
    if (!kind || StockSource(kind, value)) return row.key;
    if (!WholeId(value)) return {};
    const auto found = modSourceKeys.find({kind, (uint32_t)value});
    return found == modSourceKeys.end() ? std::string{} : CopiedSourcePrefix(row) + found->second;
}

bool Catalog::CopiedSourceValue(const Row& row, const std::string& key, double stored, double* value) const
{
    const auto kind = SourceKind(row);
    if (!kind || (key == row.key && StockSource(kind, stored))) { *value = stored; return true; }
    const auto prefix = CopiedSourcePrefix(row);
    if (stored != 1 || key.rfind(prefix, 0) != 0) return false;
    const auto found = modSourceIds.find({kind, key.substr(prefix.size())});
    if (found == modSourceIds.end()) return false;
    *value = found->second;
    return true;
}

Row* Catalog::SavedEntry(const std::string& category, const std::string& target, const std::string& key) const
{
    const bool separate = category.rfind(PROJECTILE_SOURCE, 0) == 0;
    const auto suffix = key.find(".source/");
    if (suffix == std::string::npos) return separate ? nullptr : Entry(category, target, key);
    const auto original = separate ? category.substr(sizeof PROJECTILE_SOURCE - 1) : category;
    Row* row = Entry(original, target, key.substr(0, suffix));
    if (!row || !SourceKind(*row) || (separate && SourceCategory(*row) != category)) return nullptr;
    return row;
}

static std::string SettingKey(const std::string& component, uint64_t ref, uint16_t offset)
{
    return component + '\t' + std::to_string(ref) + '\t' + std::to_string(offset);
}

static void UnbindProjectileRows(Catalog& catalog, Object* page)
{
    for (Row* row : page->rows)
    {
        if (!row->ref) continue;
        catalog.bySetting.erase(SettingKey(row->component, row->ref, (uint16_t)row->offset));
        catalog.byEntry.erase(row->category + '\t' + row->target + '\t' + row->key);
        catalog.byLink.erase(row->link);
        row->ref = 0;
    }
}

static void BindProjectileRows(Catalog& catalog, Object* page, uint64_t type)
{
    for (Row* row : page->rows)
    {
        row->ref = type;
        const auto kind = SourceKind(*row);
        if (kind && row->hasMax)
        {
            const auto last = catalog.modSourceKeys.upper_bound({kind, UINT32_MAX});
            row->max = last != catalog.modSourceKeys.begin() && std::prev(last)->first.first == kind
                ? (double)std::prev(last)->first.second : FirstModSource(kind) - 1;
        }
        catalog.bySetting.emplace(SettingKey(row->component, type, (uint16_t)row->offset), row);
        catalog.byEntry.emplace(row->category + '\t' + row->target + '\t' + row->key, row);
        catalog.byLink[row->link].push_back(row);
    }
}

static const Object* StockPage(const Catalog& catalog, const char* section, uint64_t id)
{
    std::string key = std::string(section) + "/" + std::to_string(id);
    for (const auto& page : catalog.objects) if (page->id == key) return page.get();
    return nullptr;
}

static Row* MakeProjectileRow(Catalog& catalog, Object* page, const Row& source, bool damage)
{
    if (!source.Live() || source.Stat() || !source.choice.empty()) return nullptr;
    if (source.component != (damage ? "DamageInfo" : "ProjectileSettings")) return nullptr;
    catalog.rows.push_back(source);
    Row& row = catalog.rows.back();
    row.object = page;
    row.category = "mod:copied-projectile";
    row.target = page->id;
    if (damage) row.component = "ProjectileDamage";
    else if (row.offset == 60) row.component = "CopiedProjectileLink";
    if (damage) { row.key = "damage." + row.key; if (!row.slots.empty() || row.slot) row.slots = "damage." + row.slots; }
    row.ref = 0;
    row.link = page->id + "|" + row.component + "|" + std::to_string(row.offset);
    row.shared = false;
    row.also.clear();
    row.alsoIf.clear();
    row.alsoAmmo.clear();
    row.hd2r.clear();
    row.hd2rAs.clear();
    row.hasBase = false;
    return &row;
}

static Part ProjectilePart(Catalog& catalog, Object* page, const Part& source, const std::string& prefix, bool damage)
{
    Part part{source.title, prefix + "|" + source.key, source.prefix, source.fold, {}};
    for (const Row* r : source.rows)
    {
        if (Row* row = MakeProjectileRow(catalog, page, *r, damage))
        {
            part.rows.push_back(row);
            page->rows.push_back(row);
        }
    }
    return part;
}

static std::string CopiedSectionKey(const std::string& key, const std::string& stockPrefix, bool damage)
{
    if (key.size() <= stockPrefix.size() || key.compare(0, stockPrefix.size(), stockPrefix) != 0) return {};
    return (damage ? "damage:" : "projectile:") + key.substr(stockPrefix.size());
}

static void ProjectileGroups(Catalog& catalog, Object* page, const Object* model, bool damage)
{
    if (!model) return;
    const std::string prefix = page->id + (damage ? "|damage" : "|projectile");
    const std::string stockPrefix = model->id + "|c|";
    for (const Category& source : model->page)
    {
        Category category{source.title, prefix + "|" + source.key, source.prefix, source.flat, source.plain, {}};
        category.providerSection = CopiedSectionKey(source.key, stockPrefix, damage);
        for (const Part& item : source.parts)
            if (Part part = ProjectilePart(catalog, page, item, prefix, damage); !part.rows.empty())
                category.parts.push_back(std::move(part));
        if (!category.parts.empty()) page->page.push_back(std::move(category));
    }
}

static void SyncProjectileRows(Catalog& catalog, Object* page, const HfContent& content)
{
    auto old = catalog.modProjectileBases.find(page);
    if (old == catalog.modProjectileBases.end() || old->second != content.base)
    {
        page->page.clear();
        page->rows.clear();
        /* Damage type 1 supplies the stock damage fields and four status slots. Keep that schema even if the copy
         * changes its selected damage source so the Local Stats keys do not change with it. */
        ProjectileGroups(catalog, page, StockPage(catalog, "projectiles", content.base), false);
        ProjectileGroups(catalog, page, StockPage(catalog, "damage", 1), true);
        catalog.modProjectileBases[page] = content.base;
    }
    BindProjectileRows(catalog, page, content.id);
}

/* A mod can leave or change its assigned type without restarting. Pages keep their addresses for the editor's caches;
 * only active pages and the current type lookups are offered. */
void Catalog::SyncModProjectiles(const std::vector<HfContent>& installed)
{
    for (auto& page : modProjectilePages)
    {
        UnbindProjectileRows(*this, page.second);
        page.second->visible = false;
    }
    auto& picks = references["projectile"];
    picks.erase(std::remove_if(picks.begin(), picks.end(), [&](const Row::Option& option) {
        return modProjectileTypes.count(option.value) != 0;
    }), picks.end());
    modProjectileTypes.clear();
    for (const HfContent& content : installed)
    {
        if (content.size < offsetof(HfContent, name) + sizeof content.name || content.kind != HF_KIND_PROJECTILE ||
            !content.id || content.id > UINT32_MAX || !content.name || !content.name[0] || !content.mod || !content.mod[0] ||
            Reference("projectile", (double)content.id)) continue;
        auto key = std::make_pair(std::string(content.mod), std::string(content.name));
        Object*& page = modProjectilePages[key];
        if (page && page->visible) continue;
        if (!page)
        {
            auto object = std::make_unique<Object>();
            page = object.get();
            page->id = "mod/projectile/" + key.first + "/" + key.second;
            page->category = "projectiles";
            objects.push_back(std::move(object));
        }
        page->visible = true;
        SyncProjectileRows(*this, page, content);
        page->name = ProjectileTitle(content, key.second);
        const Row::Option* donor = Reference("projectile", (double)content.base);
        std::string base = donor ? donor->label : "Projectile " + std::to_string(content.base);
        page->subtitle = key.first + " | " + base;
        page->search = page->name + " " + page->subtitle + " " + key.second + " " + std::to_string(content.id);
        for (char& c : page->search) c = (char)tolower((unsigned char)c);
        page->detail = "Added by " + key.first + " | Based on " + base + " | Type " + std::to_string(content.id) + " | " + key.second;
        std::string note = page->subtitle + " | " + key.second + " | Type " + std::to_string(content.id);
        picks.push_back({(double)content.id, page->name, "", std::move(note), "Mods", {}, 0, ""});
        modProjectileTypes.insert((double)content.id);
    }
}

Row* Catalog::Setting(const std::string& component, uint64_t ref, uint16_t offset) const
{
    auto found = bySetting.find(SettingKey(component, ref, offset));
    return found != bySetting.end() ? found->second : nullptr;
}

Row* Catalog::Entry(const std::string& category, const std::string& target, const std::string& key) const
{
    auto found = byEntry.find(category + '\t' + target + '\t' + key);
    return found != byEntry.end() ? found->second : nullptr;
}

const Object* Catalog::StratagemObject(uint64_t type) const
{
    for (auto& o : objects)
        for (const Row* r : o->rows)
            if (r->component == "StratagemDefinition" && r->ref == type && o->id.rfind("mod/", 0) != 0) return o.get();
    return nullptr;
}

const Object* Catalog::EntityObject(uint64_t entity) const
{
    for (auto& o : objects)
        for (const Row* r : o->rows)
            if (r->ref == entity && r->component.find("ComponentData") != std::string::npos && o->id.rfind("mod/", 0) != 0) return o.get();
    return nullptr;
}

/* Where a row of like's page points in the copy (its kind's entry in remap); false when it has nothing to point at. */
static bool Pointed(const Row& r, const Remap& remap, uint64_t* ref)
{
    const std::map<uint64_t, uint64_t>* map = r.component == "StratagemDefinition" ? &remap.stratagem
        : r.component == "ProjectileSettings" ? &remap.projectile : r.component == "DamageInfo" ? &remap.damage
        : r.component == "ExplosionSettings" ? &remap.explosion : r.component == "BeamSettings" ? &remap.beam : r.component == "ArcSettings" ? &remap.arc
        : r.component.find("ComponentData") != std::string::npos ? &remap.entity : nullptr;
    if (map == nullptr) return false;
    auto found = map->find(r.ref);
    if (found == map->end()) return false;
    *ref = found->second;
    return true;
}

/* A part of like's page in the copy: its rows pointed through remap (into's own, on its indexes), the rows with nothing
 * to point at and those HellForge's catalogue reads another way left out. */
static Part CopyPart(Catalog* into, const Part& p, Object* copy, const CopyNames& names, const Remap& remap,
    const std::function<bool(const Row&, uint64_t ref)>& keep)
{
    Part part{p.title, names.id + p.key.substr(p.key.find('|')), p.prefix, p.fold, {}};
    for (const Row* r : p.rows)
    {
        uint64_t ref;
        if (!r->Live() || r->Stat() || !r->choice.empty() || !r->mountSlot.empty() || !Pointed(*r, remap, &ref) || (keep && !keep(*r, ref))) continue;
        into->rows.push_back(*r);
        Row& row = into->rows.back();
        row.object = copy;
        row.ref = ref;
        row.category = names.category;
        row.target = names.target;
        row.link = "mod|" + r->component + ":" + std::to_string(ref) + ":" + std::to_string(r->offset);
        row.also.clear();
        row.alsoIf.clear();
        row.alsoAmmo.clear();
        row.hd2r.clear();
        row.hd2rAs.clear();
        if (r->component.find("ComponentData") != std::string::npos) row.shared = false; /* the copy's own record */
        part.rows.push_back(&row);
        copy->rows.push_back(&row);
        into->byLink[row.link].push_back(&row);
        into->byEntry[row.category + '\t' + row.target + '\t' + row.key] = &row;
    }
    return part;
}

bool Catalog::AddOwnPart(Object* copy, const CopyNames& names, const OwnPart& p)
{
    const std::string& component = p.component;
    const uint64_t base = p.base, ref = p.ref;
    for (const Row* r : copy->rows) if (r->component == component && r->ref == ref) return false;
    std::vector<const Row*> found;
    std::vector<uint32_t> offsets;
    for (const Row& r : rows)
    {
        if (r.component != component || r.ref != base || !r.Live() || r.Stat() || !r.choice.empty()) continue;
        if (std::find(offsets.begin(), offsets.end(), r.offset) != offsets.end()) continue;
        offsets.push_back(r.offset);
        found.push_back(&r);
    }
    if (found.empty()) return false;
    Part own{p.title, names.id + "|own|" + p.role, "", false, {}};
    for (const Row* r : found)
    {
        Row row = *r; /* rows may grow: a copy first */
        row.object = copy;
        row.ref = ref;
        row.category = names.category;
        row.target = names.target;
        row.key = p.role + "." + r->key;
        row.link = "mod|" + component + ":" + std::to_string(ref) + ":" + std::to_string(r->offset);
        row.also.clear();
        row.alsoIf.clear();
        row.alsoAmmo.clear();
        row.hd2r.clear();
        row.hd2rAs.clear();
        rows.push_back(std::move(row));
        Row& added = rows.back();
        own.rows.push_back(&added);
        copy->rows.push_back(&added);
        byLink[added.link].push_back(&added);
        byEntry[added.category + '\t' + added.target + '\t' + added.key] = &added;
        bySetting.emplace(SettingKey(component, ref, (uint16_t)r->offset), &added);
    }
    for (Category& c : copy->page)
        if (c.title == p.category) { c.parts.push_back(own); return true; }
    copy->page.push_back(Category{p.category, names.id + "|own|" + p.category, "", false, false, {own}});
    return true;
}

Object* Catalog::AddCopy(const Object& like, const CopyNames& names, const Remap& remap, const std::function<bool(const Row&, uint64_t ref)>& keep)
{
    auto object = std::make_unique<Object>();
    Object* copy = object.get();
    copy->id = names.id;
    copy->name = names.name;
    copy->category = names.nav.empty() ? like.category : names.nav;
    copy->subtitle = like.subtitle;
    copy->icon = like.icon;
    copy->tone = like.tone;
    for (const Nav& n : navs) if (n.id == copy->category) copy->tone = n.tone;
    copy->sprite = like.sprite.empty() ? like.name : like.sprite; /* its icon: the page's, unless it has one of its own */
    copy->search = names.name + " " + like.subtitle + " " + like.category;
    for (char& c : copy->search) c = (char)tolower((unsigned char)c);
    for (const Category& c : like.page)
    {
        Category category2{c.title, names.id + c.key.substr(c.key.find('|')), c.prefix, c.flat, c.plain, {}};
        for (const Part& p : c.parts)
            if (Part part = CopyPart(this, p, copy, names, remap, keep); !part.rows.empty()) category2.parts.push_back(part);
        if (!category2.parts.empty()) copy->page.push_back(category2);
    }
    if (copy->rows.empty()) return nullptr;
    objects.push_back(std::move(object));
    return copy;
}

static uint32_t TypeOf(const std::string& storage)
{
    return storage == "f32" ? HF_TYPE_F32 : storage == "u32" ? HF_TYPE_U32 : storage == "i32" ? HF_TYPE_I32 : storage == "u64" ? HF_TYPE_U64 :
        storage == "u8" ? HF_TYPE_U8 : 0;
}

/* A list of strings into out; false when there is none (no member of that name, or not a list). */
static bool Strings(const Value& v, const char* name, std::vector<std::string>* out)
{
    const Value* list = v.Find(name, Value::Array);
    if (list == nullptr) return false;
    for (const Value& s : list->items) out->push_back(s.Str());
    return true;
}

/* A resource id written "0x..." (else 0). */
static uint64_t Hex(const std::string& text) { return text.rfind("0x", 0) == 0 ? strtoull(text.c_str() + 2, nullptr, 16) : 0; }

static void LoadNavs(const Value& root, Catalog* out)
{
    const Value* navs = root.Find("categories");
    if (navs == nullptr) return;
    for (const Value& n : navs->items)
    {
        Nav nav{n.GetString("id"), n.GetString("label"), n.GetString("group"), n.GetString("tone"), {}, false};
        nav.hasFilters = Strings(n, "filters", &nav.filters);
        nav.levels = n.GetBool("levels");
        out->navs.push_back(nav);
    }
}

static void ReadRange(const Value& r, Row& row)
{
    const Value* min = r.Find("min", Value::Number);
    const Value* max = r.Find("max", Value::Number);
    row.hasMin = min != nullptr;
    row.hasMax = max != nullptr;
    if (row.hasMin) row.min = min->AsNumber();
    if (row.hasMax) row.max = max->AsNumber();
}

static void ReadOptions(const Value& r, Row& row)
{
    if (const Value* options = r.Find("options", Value::Array))
        for (const Value& o : options->items)
        {
            row.options.push_back({o.GetNumber("value"), o.GetString("label"), o.GetString("icon"), o.GetString("note")});
            row.options.back().target = o.GetString("target");
            row.options.back().group = o.GetString("group");
            row.options.back().resource = Hex(o.GetString("resource"));
        }
    /* a field with named values (a flag, an enum, a trait or fire mode slot) */
    if (const Value* values = r.Find("values", Value::Array); values != nullptr && row.choice.empty())
        for (const Value& o : values->items) row.options.push_back({o.GetNumber("value"), o.GetString("label")});
}

static void ReadHd2rAs(const Value& r, Row& row)
{
    const Value* as = r.Find("hd2rAs", Value::Object);
    if (as == nullptr) return;
    for (auto& [key, a] : as->members)
    {
        Row::Hd2rAs& h = row.hd2rAs[key];
        h.kind = a.GetString("kind");
        h.slot = (int)a.GetNumber("slot");
        if (const Value* names = a.Find("names", Value::Object))
            for (auto& [name, n] : names->members) h.names[name] = n.AsNumber();
    }
}

static void ReadStat(const Value& r, Row& row)
{
    const Value* stat = r.Find("stat", Value::Array);
    if (stat == nullptr || stat->items.size() != 4) return;
    row.statKind = stat->items[0].Str();
    row.statComponent = stat->items[1].Str();
    row.statResource = Hex(stat->items[2].Str());
    row.statRecord = (int64_t)stat->items[3].AsNumber();
}

/* A row's fields, as the catalogue gives them. */
static void ReadRow(const Value& r, Row& row)
{
    row.label = r.GetString("label");
    row.difficulty = (int)r.GetNumber("difficulty");
    row.category = r.GetString("cat");
    row.target = r.GetString("target");
    row.key = r.GetString("key");
    row.component = r.GetString("component");
    std::string ref = r.GetString("ref");
    row.ref = ref.rfind("0x", 0) == 0 ? strtoull(ref.c_str() + 2, nullptr, 16) : strtoull(ref.c_str(), nullptr, 10);
    row.offset = (uint32_t)r.GetNumber("offset");
    row.type = TypeOf(r.GetString("type"));
    ReadRange(r, row);
    row.unit = r.GetString("unit");
    row.applies = r.GetString("applies", "boot");
    row.verified = r.GetBool("verified");
    row.unverified = r.GetBool("unverified");
    row.shared = r.GetBool("shared");
    row.link = r.GetString("link");
    Strings(r, "also", &row.also);
    Strings(r, "alsoIf", &row.alsoIf);
    row.alsoAmmo = r.GetString("alsoAmmo");
    row.choice = r.GetString("choice");
    row.size = (uint32_t)r.GetNumber("size", 0);
    row.note = r.GetString("note");
    ReadOptions(r, row);
    row.toggle = r.GetBool("toggle");
    row.code = r.GetString("format") == "code";
    row.pick = r.GetString("pick");
    row.fires = r.GetString("fires");
    row.mountSlot = r.GetString("mountSlot");
    row.slots = r.GetString("slots");
    row.slot = (int)r.GetNumber("slot", 0);
    row.unlimited = r.GetBool("unlimited");
    Strings(r, "hd2r", &row.hd2r);
    row.hd2rKind = r.GetString("hd2rKind", "number");
    ReadHd2rAs(r, row);
    if (const Value* exclude = r.Find("exclude", Value::Array))
        for (const Value& e : exclude->items) row.exclude.push_back(e.AsNumber());
    ReadStat(r, row);
    if (const Value* base = r.Find("base", Value::Number)) { row.hasBase = true; row.base = base->AsNumber(); }
}

/* A row of the part, unless it is one the editor cannot show (a storage it does not know, a choice with no options). */
static void LoadRow(const Value& r, Object* object, Part* part, Catalog* out)
{
    out->rows.emplace_back();
    Row& row = out->rows.back();
    row.object = object;
    ReadRow(r, row);
    if (row.type == 0 || (!row.choice.empty() && row.options.empty())) { out->rows.pop_back(); return; }
    part->rows.push_back(&row);
    object->rows.push_back(&row);
    out->byLink[row.link].push_back(&row);
    out->byEntry[row.category + '\t' + row.target + '\t' + row.key] = &row;
    for (auto& k : row.hd2r) out->byHd2r.emplace(k, &row);
    if (row.Live() && row.component.find("ComponentData") == std::string::npos)
        out->bySetting.emplace(SettingKey(row.component, row.ref, row.offset), &row);
}

/* A part of a page's category and its rows (a part left with no row is left out). */
static void LoadPart(const Value& s, Object* object, Category* category, Catalog* out)
{
    Part part{s.GetString("title"), object->id + "|" + s.GetString("key"), s.GetString("prefix"), s.GetBool("fold"), {}};
    if (const Value* rows = s.Find("rows"))
        for (const Value& r : rows->items) LoadRow(r, object, &part, out);
    if (!part.rows.empty()) category->parts.push_back(part);
}

/* An object's page: its categories, their parts and rows (a category left with no part is left out). */
static void LoadPage(const Value& o, Object* object, Catalog* out)
{
    const Value* page = o.Find("page");
    if (page == nullptr) return;
    for (const Value& c : page->items)
    {
        /* headers open and close per item (its id first): one weapon's open category stays its own */
        Category category{c.GetString("title"), object->id + "|" + c.GetString("key"), c.GetString("prefix"), c.GetBool("flat"), c.GetBool("plain"), {}};
        if (const Value* parts = c.Find("subs"))
            for (const Value& s : parts->items) LoadPart(s, object, &category, out);
        if (!category.parts.empty()) object->page.push_back(category);
    }
}

static void LoadObjects(const Value& root, Catalog* out)
{
    const Value* objects = root.Find("objects");
    if (objects == nullptr) return;
    for (const Value& o : objects->items)
    {
        auto object = std::make_unique<Object>();
        object->id = o.GetString("id");
        object->name = o.GetString("name");
        object->category = o.GetString("category");
        object->subtitle = o.GetString("subtitle");
        object->icon = o.GetString("icon");
        object->search = o.GetString("search");
        object->tone = o.GetString("tone");
        object->faction = o.GetString("faction");
        object->group = o.GetString("group");
        object->notOffered = o.GetString("notOffered");
        object->sprite = o.GetString("sprite");
        object->detail = o.GetString("detail");
        LoadPage(o, object.get(), out);
        out->objects.push_back(std::move(object));
    }
}

static void LoadReferences(const Value& root, Catalog* out)
{
    const Value* references = root.Find("references", Value::Object);
    if (references == nullptr) return;
    for (auto& list : references->members)
    {
        if (list.first == "warnings")
        {
            for (auto& w : list.second.members) out->warnings[w.first] = w.second.Str();
            continue;
        }
        for (const Value& o : list.second.items)
        {
            Row::Option option{o.GetNumber("value"), o.GetString("label"), "", o.GetString("note"), o.GetString("group"), {}};
            Strings(o, "warnings", &option.warnings);
            out->references[list.first].push_back(option);
        }
    }
}

/* HD2R Editor's ids of one kind of reference (a preset stores them), and back. */
static void LoadIds(const Value& hd2r, const char* name, std::map<std::string, double>* ids, std::map<double, std::string>* back)
{
    const Value* m = hd2r.Find(name, Value::Object);
    if (m == nullptr) return;
    for (auto& e : m->members)
    {
        double type = e.second.AsNumber();
        (*ids)[e.first] = type;
        back->emplace(type, e.first); /* the first id (in key order) names a type on export */
    }
}

static void LoadHd2r(const Value& root, Catalog* out)
{
    const Value* hd2r = root.Find("hd2r", Value::Object);
    if (hd2r == nullptr) return;
    LoadIds(*hd2r, "outputs", &out->hd2rOutputs, &out->outputOf);
    LoadIds(*hd2r, "explosions", &out->hd2rExplosions, &out->explosionOf);
    LoadIds(*hd2r, "statuses", &out->hd2rStatuses, &out->statusOf);
    out->hd2rEditor = hd2r->GetString("editor");
    out->hd2rRuntime = hd2r->GetString("runtime");
}

/* A file of the catalogue, parsed: false with *error naming it when it cannot be read, is not JSON or is of another
 * format, or (index given) is not of the index's catalogue (its build and schema). */
static bool ReadPart(const std::wstring& folder, const std::string& name, const Value* index, Value* root, std::string* error)
{
    std::string text, why;
    if (!hfjson::ReadFile(folder + L"\\" + hfjson::Wide(name), &text, &why))
    {
        *error = name + " " + why + (why == "is missing" ? " (rebuild the editor)" : "");
        return false;
    }
    if (!hfjson::Parse(text, root, &why)) { *error = name + ": " + why; return false; }
    bool other = index != nullptr && (root->GetString("build") != index->GetString("build") || root->GetString("schema") != index->GetString("schema"));
    if (root->GetNumber("format") != FORMAT || other) { *error = name + " is of another catalogue (rebuild the editor)"; return false; }
    return true;
}

bool Load(const std::wstring& folder, Catalog* out, std::string* error)
{
    Value index;
    if (!ReadPart(folder, INDEX_FILE, nullptr, &index, error)) return false;
    out->build = index.GetString("build");
    LoadNavs(index, out);
    /* every category's file, one at a time (each document goes once its objects are in) */
    if (const Value* files = index.Find("files", Value::Array))
        for (const Value& f : files->items)
        {
            Value part;
            if (!ReadPart(folder, f.Str(), &index, &part, error)) return false;
            LoadObjects(part, out);
        }
    LoadReferences(index, out);
    LoadHd2r(index, out);
    if (out->objects.empty()) { *error = std::string(INDEX_FILE) + " lists nothing"; return false; }
    return true;
}
} // namespace catalog
