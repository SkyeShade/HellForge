#pragma once

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HF_CUSTOM_STATUS_CORE
#define HFS_DEFS 128u
#define HFS_BINDINGS 512u
#define HFS_INSTANCES 1024u
#define HFS_AREAS 256u
#define HFS_AREA_DELIVERY
#define HFS_HIT_ADMISSION
#define HFS_NAME 192u
#define HFS_TITLE 128u

typedef struct HfsKey { uint32_t kind; uint64_t source; uint32_t slot; } HfsKey;
typedef struct HfsTarget { uint32_t entity; uint64_t incarnation; } HfsTarget;
typedef struct HfsDefinition
{
    const void* owner;
    uint32_t id;
    int pending;
    float seconds;
    char name[HFS_NAME], title[HFS_TITLE];
} HfsDefinition;
typedef struct HfsLayer { const void* owner; uint32_t id; float strength; } HfsLayer;
typedef struct HfsBinding { HfsKey key; HfsLayer author, editor; } HfsBinding;
typedef struct HfsInstance { HfsTarget target; uint32_t id; float strength; double until; } HfsInstance;

/* A future native adapter must carry one unique ticket from the source slot to the resolved recipient.
 * The native status queue does not itself supply a source, slot, ticket, or world generation. */
typedef struct HfsHitTrace { HfsKey key; HfsTarget target; uint64_t ticket, world; } HfsHitTrace;
typedef enum HfsDisposition { HFS_NO_DECISION, HFS_REFUSED, HFS_REMOTE_HANDOFF, HFS_LOCAL_ACCEPTED } HfsDisposition;
typedef struct HfsHitReceipt { HfsHitTrace trace; HfsDisposition disposition; } HfsHitReceipt;

typedef struct HfsFieldKey { uint32_t field; uint64_t world, incarnation; } HfsFieldKey;

typedef struct HfsArea
{
    HfsFieldKey key;
    uint64_t source;
    double until;
    HfsLayer slots[4];
    uint32_t kind;
} HfsArea;

/* Caller serializes state and supplies native admission and entity incarnation. No game rows carry custom IDs. */
typedef struct HfsState
{
    uint32_t next, definitionCount, bindingCount, instanceCount, areaCount;
    HfsDefinition definitions[HFS_DEFS];
    HfsBinding bindings[HFS_BINDINGS];
    HfsInstance instances[HFS_INSTANCES];
    HfsArea areas[HFS_AREAS];
} HfsState;

static inline int HfsPart(const char* text)
{
    if (!text || !text[0]) return 0;
    for (size_t i = 0; i < HFS_NAME; i++)
    {
        unsigned char ch = (unsigned char)text[i];
        if (!ch) return 1;
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
            ch == '_' || ch == '-' || ch == '.')) return 0;
    }
    return 0;
}

static inline HfsDefinition* HfsDefinitionOf(HfsState* s, const char* name)
{
    if (name)
        for (uint32_t i = 0; i < s->definitionCount; i++)
            if (!s->definitions[i].pending && !strcmp(s->definitions[i].name, name)) return &s->definitions[i];
    return NULL;
}

static inline HfsDefinition* HfsRawId(HfsState* s, uint32_t id)
{
    if (id)
        for (uint32_t i = 0; i < s->definitionCount; i++)
            if (s->definitions[i].id == id) return &s->definitions[i];
    return NULL;
}

static inline HfsDefinition* HfsId(HfsState* s, uint32_t id)
{
    HfsDefinition* def = HfsRawId(s, id);
    return def && !def->pending ? def : NULL;
}

typedef enum HfsDefinitionPhase { HFS_PUBLISHED, HFS_BOOT_STAGE, HFS_LIVE_STAGE } HfsDefinitionPhase;

/* A staged replacement may overlap a running name, never another pending definition. */
static inline uint32_t HfsDefine(HfsState* s, const void* owner, const char* modId, const char* name, const char* title,
    float seconds, HfsDefinitionPhase phase)
{
    if (!owner || !HfsPart(modId) || !HfsPart(name) || !isfinite(seconds) || seconds <= 0 ||
        (title && strlen(title) >= HFS_TITLE) || s->definitionCount >= HFS_DEFS || s->next == UINT32_MAX) return 0;
    char qualified[HFS_NAME];
    if (snprintf(qualified, sizeof qualified, "%s:%s", modId, name) >= (int)sizeof qualified) return 0;
    for (uint32_t i = 0; i < s->definitionCount; i++)
    {
        const HfsDefinition* d = &s->definitions[i];
        if (!strcmp(d->name, qualified) && (phase != HFS_LIVE_STAGE || d->pending || d->owner == owner)) return 0;
    }
    HfsDefinition* d = &s->definitions[s->definitionCount++];
    *d = (HfsDefinition){0};
    d->owner = owner;
    d->id = ++s->next;
    d->pending = phase != HFS_PUBLISHED;
    d->seconds = seconds;
    snprintf(d->name, sizeof d->name, "%s", qualified);
    snprintf(d->title, sizeof d->title, "%s", title && title[0] ? title : name);
    return d->id;
}

static inline uint32_t HfsRegister(HfsState* s, const void* owner, const char* modId, const char* name, const char* title, float seconds)
{
    return HfsDefine(s, owner, modId, name, title, seconds, HFS_PUBLISHED);
}

static inline void HfsPublish(HfsState* s, const void* owner)
{
    for (uint32_t i = 0; i < s->definitionCount; i++) if (s->definitions[i].owner == owner) s->definitions[i].pending = 0;
}

#define HFS_NATIVE_AREA_KIND 4u
#define HFS_ARC_KIND 6u

static inline int HfsKeyValid(HfsKey key) { return key.kind >= 1 && key.kind <= 7u && key.source != 0 && key.slot < 4; }

static inline HfsBinding* HfsBindingOf(HfsState* s, HfsKey key)
{
    for (uint32_t i = 0; i < s->bindingCount; i++)
    {
        HfsBinding* b = &s->bindings[i];
        if (key.kind == b->key.kind && key.source == b->key.source && key.slot == b->key.slot) return b;
    }
    return NULL;
}

static inline const HfsLayer* HfsRead(HfsState* s, HfsKey key, int base)
{
    HfsBinding* b = HfsBindingOf(s, key);
    if (!b) return NULL;
    if (!base && b->editor.owner) return &b->editor;
    return b->author.owner ? &b->author : NULL;
}

static inline int HfsBind(HfsState* s, HfsKey key, const void* owner, uint32_t id, float strength, int editor)
{
    if (!owner || !HfsKeyValid(key) || (id ? (!HfsId(s, id) || !isfinite(strength) || strength <= 0 || strength > 1000) : (!editor || strength != 0)))
        return 0;
    HfsBinding* b = HfsBindingOf(s, key);
    if (!b)
    {
        if (s->bindingCount == HFS_BINDINGS) return 0;
        b = &s->bindings[s->bindingCount++];
        *b = (HfsBinding){0};
        b->key = key;
    }
    HfsLayer* layer = editor ? &b->editor : &b->author;
    if (layer->owner && layer->owner != owner) return 0;
    *layer = (HfsLayer){owner, id, strength};
    return 1;
}

static inline int HfsUnbind(HfsState* s, HfsKey key, const void* owner, int editor)
{
    if (!owner || !HfsKeyValid(key)) return 0;
    HfsBinding* b = HfsBindingOf(s, key);
    if (!b) return 1;
    HfsLayer* layer = editor ? &b->editor : &b->author;
    if (layer->owner && layer->owner != owner) return 0;
    *layer = (HfsLayer){0};
    if (!b->author.owner && !b->editor.owner) *b = s->bindings[--s->bindingCount];
    return 1;
}

static inline int HfsSame(HfsTarget a, HfsTarget b) { return a.entity == b.entity && a.incarnation == b.incarnation; }

static inline const HfsInstance* HfsActive(const HfsState* s, HfsTarget target, uint32_t id, double now)
{
    for (uint32_t i = 0; i < s->instanceCount; i++)
    {
        const HfsInstance* n = &s->instances[i];
        if (n->id == id && HfsSame(n->target, target) && n->until > now) return n;
    }
    return NULL;
}

static inline void HfsExpire(HfsState* s, double now)
{
    for (uint32_t i = 0; i < s->instanceCount;)
        if (s->instances[i].until <= now) s->instances[i] = s->instances[--s->instanceCount];
        else i++;
}

static inline int HfsPulseAtStrength(HfsState* s, const HfsLayer* layer, HfsTarget target, float strength, double now)
{
    if (!isfinite(strength) || strength < 0 || !target.entity || target.entity == UINT32_MAX ||
        !target.incarnation || !isfinite(now) || now < 0) return 0;
    HfsDefinition* d = layer ? HfsId(s, layer->id) : NULL;
    if (!d || !isfinite(now + d->seconds) || now + d->seconds <= now) return 0;
    HfsExpire(s, now);
    for (uint32_t i = 0; i < s->instanceCount; i++)
    {
        HfsInstance* n = &s->instances[i];
        if (n->id == d->id && HfsSame(n->target, target))
        {
            n->until = now + d->seconds;
            n->strength = strength;
            return 1;
        }
    }
    if (s->instanceCount == HFS_INSTANCES) return 0;
    s->instances[s->instanceCount++] = (HfsInstance){target, d->id, strength, now + d->seconds};
    return 1;
}

#ifdef HFS_REGISTRY_FIXTURE
static inline int HfsPulse(HfsState* s, const HfsLayer* layer, HfsTarget target, float weight, double now)
{
    return layer && isfinite(weight) && weight > 0 && weight <= 1 &&
        HfsPulseAtStrength(s,layer,target,weight * layer->strength,now);
}

static inline int HfsDeliver(HfsState* s, HfsKey key, HfsTarget target, int admitted, double now)
{
    return admitted && (key.kind == 1 || key.kind == 2) && HfsPulse(s, HfsRead(s, key, 0), target, 1, now);
}

#endif
static inline int HfsSameHit(HfsHitTrace a, HfsHitTrace b)
{
    return a.ticket && a.ticket == b.ticket && a.world == b.world && HfsSame(a.target, b.target) &&
        a.key.kind == b.key.kind && a.key.source == b.key.source && a.key.slot == b.key.slot;
}

/* An exact definitive receipt consumes the ticket, even when native handling refused or chose remote delivery.
 * The caller must supply the current world and the exact native outcome; no eligibility is inferred here. */
static inline int HfsTakeHitReceipt(HfsHitTrace* pending, const HfsHitReceipt* receipt, uint64_t world)
{
    if (!pending || !receipt || !world || pending->world != world || !HfsSameHit(*pending, receipt->trace) ||
        receipt->disposition < HFS_REFUSED || receipt->disposition > HFS_LOCAL_ACCEPTED) return 0;
    pending->ticket = 0;
    return receipt->disposition == HFS_LOCAL_ACCEPTED && (pending->key.kind == 1 || pending->key.kind == 2) &&
        HfsKeyValid(pending->key);
}

#ifdef HFS_REGISTRY_FIXTURE
static inline int HfsAcceptHit(HfsState* s, HfsHitTrace* pending, const HfsHitReceipt* receipt, uint64_t world, double now)
{
    return HfsTakeHitReceipt(pending, receipt, world) && HfsDeliver(s, pending->key, pending->target, 1, now);
}

#endif
static inline HfsArea* HfsAreaOf(HfsState* s, HfsFieldKey key)
{
    for (uint32_t i = 0; i < s->areaCount; i++)
    {
        const HfsFieldKey* other = &s->areas[i].key;
        if (other->field == key.field && other->world == key.world && other->incarnation == key.incarnation) return &s->areas[i];
    }
    return NULL;
}

/* A native sphere snapshots its template when made. Store the resolved custom choices at the same boundary. */
static inline int HfsAreaMadeWithChoices(HfsState* s,HfsKey key,HfsFieldKey field,double until,const HfsLayer* captured)
{
    if ((key.kind != 3 && key.kind != HFS_NATIVE_AREA_KIND) || !HfsKeyValid(key) || !field.world || !field.incarnation || !isfinite(until) || until <= 0 ||
        s->areaCount == HFS_AREAS || HfsAreaOf(s, field)) return 0;
    HfsArea a = {0};
    a.key = field;
    a.source = key.source;
    a.kind = key.kind;
    a.until = until;
    int any = 0;
    for (key.slot = 0; key.slot < 4; key.slot++)
    {
        const HfsLayer* layer=captured ? captured+key.slot : HfsRead(s,key,0);
        if (layer && HfsId(s,layer->id)) { a.slots[key.slot]=*layer; any=1; }
    }
    if (any) s->areas[s->areaCount++] = a;
    return any;
}

static inline int HfsAreaMade(HfsState* s,HfsKey key,HfsFieldKey field,double until)
{
    return HfsAreaMadeWithChoices(s,key,field,until,NULL);
}

#ifdef HFS_REGISTRY_FIXTURE
static inline int HfsAreaTick(HfsState* s, HfsFieldKey field, HfsTarget target, int admitted, float weight, double now)
{
    if (!admitted) return 0;
    HfsArea* a = HfsAreaOf(s, field);
    if (!a || !(now < a->until)) return 0;
    int applied = 0;
    for (unsigned i = 0; i < 4; i++) if (a->slots[i].id) applied |= HfsPulse(s, &a->slots[i], target, weight, now);
    return applied;
}

#endif
static inline void HfsAreaRetire(HfsState* s, HfsFieldKey field)
{
    HfsArea* a = HfsAreaOf(s, field);
    if (a) *a = s->areas[--s->areaCount];
}

static inline void HfsForgetBindings(HfsState* s, const void* owner)
{
    for (uint32_t i = 0; i < s->bindingCount;)
    {
        HfsBinding* b = &s->bindings[i];
        if (b->author.owner == owner || (b->author.id && !HfsId(s, b->author.id))) b->author = (HfsLayer){0};
        if (b->editor.owner == owner) b->editor = (HfsLayer){0};
        if (!b->author.owner && !b->editor.owner) *b = s->bindings[--s->bindingCount];
        else i++;
    }
}

static inline void HfsForgetArea(HfsState* s, const void* owner, HfsArea* a)
{
    for (unsigned i = 0; i < 4; i++)
        if (a->slots[i].owner == owner || !HfsId(s, a->slots[i].id))
            a->slots[i] = (HfsLayer){0};
}

static inline int HfsAreaUsed(const HfsArea* a)
{
    for (unsigned i = 0; i < 4; i++) if (a->slots[i].id) return 1;
    return 0;
}

static inline void HfsForgetAreas(HfsState* s, const void* owner)
{
    for (uint32_t i = 0; i < s->areaCount;)
    {
        HfsArea* a = &s->areas[i];
        HfsForgetArea(s, owner, a);
        if (HfsAreaUsed(a)) i++;
        else *a = s->areas[--s->areaCount];
    }
}

static inline void HfsForget(HfsState* s, const void* owner)
{
    if (!owner) return;
    for (uint32_t i = 0; i < s->definitionCount;)
        if (s->definitions[i].owner == owner) s->definitions[i] = s->definitions[--s->definitionCount];
        else i++;
    HfsForgetBindings(s, owner);
    HfsForgetAreas(s, owner);
    for (uint32_t i = 0; i < s->instanceCount;)
        if (!HfsId(s, s->instances[i].id)) s->instances[i] = s->instances[--s->instanceCount];
        else i++;
}

static inline void HfsWorldEnd(HfsState* s) { s->instanceCount = 0; s->areaCount = 0; }
