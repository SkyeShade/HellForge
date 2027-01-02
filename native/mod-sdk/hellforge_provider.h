#ifndef HELLFORGE_PROVIDER_H
#define HELLFORGE_PROVIDER_H

/* Mod-owned local settings. Include hellforge_mod.h. Text is UTF-8; keys are stable ASCII identifiers. */
#define HF_PROVIDER_KEY_BYTES 64
#define HF_PROVIDER_TITLE_BYTES 128
#define HF_PROVIDER_OWNER_BYTES 80
#define HF_PROVIDER_REFERENCE_BYTES 128
#define HF_PROVIDER_REASON_BYTES 160
#define HF_PROVIDER_MAX_FIELDS 64u
#define HF_PROVIDER_MAX_ENUM_FIELDS 16u
#define HF_PROVIDER_MAX_CHOICES 32u

enum { HF_PROVIDER_BOOL = 1, HF_PROVIDER_I64, HF_PROVIDER_U64, HF_PROVIDER_F64,
    HF_PROVIDER_ENUM, HF_PROVIDER_KEY, HF_PROVIDER_REF };
enum { HF_PROVIDER_PRESENT = 1u, HF_PROVIDER_AUTO = 2u };
enum { HF_PROVIDER_EDITABLE = 1u, HF_PROVIDER_ALLOW_AUTO = 2u, HF_PROVIDER_BOUNDED = 4u };
enum { HF_PROVIDER_QUEUED = 1, HF_PROVIDER_RUNNING, HF_PROVIDER_COMMITTED, HF_PROVIDER_REFUSED, HF_PROVIDER_STALE };
enum { HF_PROVIDER_EFFECT_UNKNOWN = 0, HF_PROVIDER_EFFECT_NOW, HF_PROVIDER_EFFECT_NEXT_USE, HF_PROVIDER_EFFECT_REEQUIP,
    HF_PROVIDER_EFFECT_NEXT_MISSION };
enum { HF_PROVIDER_PERSIST_UNKNOWN = 0, HF_PROVIDER_PERSIST_SAVED, HF_PROVIDER_PERSIST_FAILED };

typedef struct HfProviderRef
{
    uint32_t kind;
    char owner[HF_PROVIDER_OWNER_BYTES];
    char identity[HF_PROVIDER_REFERENCE_BYTES];
} HfProviderRef;

typedef struct HfProviderValue
{
    uint32_t type, flags;
    union { int64_t i64; uint64_t u64; double f64; HfProviderRef reference; } data;
} HfProviderValue;

typedef struct HfProviderField
{
    uint32_t size, type, flags;
    char key[HF_PROVIDER_KEY_BYTES];
    char title[HF_PROVIDER_TITLE_BYTES];
    char unit[32];
    HfProviderValue minimum, maximum, step;
    HfProviderValue default_value, configured, effective;
} HfProviderField;

/* Exact Browse page identity, not a game record ID or runtime content kind. */
#define HF_PROVIDER_TARGET_EDITOR_PAGE 0x10000u
#define HF_PROVIDER_TARGET_EDITOR_CATEGORY 0x10001u
#define HF_PROVIDER_CATEGORY_POSITION_V1 1u
enum { HF_PROVIDER_CATEGORY_FIRST = 1, HF_PROVIDER_CATEGORY_LAST, HF_PROVIDER_CATEGORY_BEFORE, HF_PROVIDER_CATEGORY_AFTER };
#define HF_PROVIDER_PAGE_CATEGORY_BYTES 32
#define HF_PROVIDER_PAGE_ID_BYTES 512

typedef struct HfProviderGroup
{
    uint32_t size, field_count;
    uint64_t generation, revision;
    char owner[HF_PROVIDER_OWNER_BYTES];
    char key[HF_PROVIDER_KEY_BYTES];
    char title[HF_PROVIDER_TITLE_BYTES];
    /* Optional placement on an existing editor object, not a new page or runtime component. */
    uint32_t target_kind, target_reserved;
    uint64_t target;
    char target_section[HF_PROVIDER_KEY_BYTES];
    char target_category[HF_PROVIDER_PAGE_CATEGORY_BYTES];
    char target_page[HF_PROVIDER_PAGE_ID_BYTES];
    uint32_t category_position, category_reserved;
} HfProviderGroup;

typedef struct HfProviderEdit
{
    char key[HF_PROVIDER_KEY_BYTES];
    HfProviderValue value;
} HfProviderEdit;

typedef struct HfProviderBatch
{
    uint32_t size, count;
    uint64_t generation, revision;
    const HfProviderEdit* edits;
} HfProviderBatch;

typedef struct HfProviderResult
{
    uint32_t size, effect, persistence;
    char reason[HF_PROVIDER_REASON_BYTES];
} HfProviderResult;

/* Game thread. Return 1 only after atomically accepting the whole configuration, 0 without changing it. The
 * mod owns its gameplay writes and saving. The callback must not retain the batch or block on the game thread. */
typedef int (*HfProviderApply)(struct HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user);

/* Choices are immutable for a registration. Auto is a field flag, never an option value. */
typedef struct HfProviderChoice
{
    uint32_t size, reserved;
    uint64_t value;
    char title[HF_PROVIDER_TITLE_BYTES];
} HfProviderChoice;

typedef struct HfProviderEnumDef
{
    uint32_t size, choice_count;
    char field[HF_PROVIDER_KEY_BYTES];
    const HfProviderChoice* choices;
} HfProviderEnumDef;

/* Optional presentation on the existing target section. NATIVE references an exact catalogue key in
 * that section; its original editor validation, Apply, Host authority and saving remain unchanged.
 * FIELD names a field owned by this provider. Include each FIELD exactly once; NATIVE is not a field. */
#define HF_PROVIDER_LAYOUT_EXPORT "hellforge_provider_layout_api_v2"
#define HF_PROVIDER_LAYOUT_MAX_MEMBERS 128u
#define HF_PROVIDER_LAYOUT_ENTRY_BYTES 128
enum { HF_PROVIDER_LAYOUT_FIELD = 1, HF_PROVIDER_LAYOUT_NATIVE };

typedef struct HfProviderLayoutMember
{
    uint32_t size, kind;
    char key[HF_PROVIDER_LAYOUT_ENTRY_BYTES];
} HfProviderLayoutMember;

typedef struct HfProviderLayoutDef
{
    uint32_t size, count;
    int32_t order;
    uint32_t reserved;
    const HfProviderLayoutMember* members;
} HfProviderLayoutDef;

typedef struct HfProviderLayoutView
{
    uint32_t size, count;
    uint64_t generation, revision;
    int32_t order;
    uint32_t reserved;
} HfProviderLayoutView;

/* Resolve this named export; check size and require core == the attested HfApi. An older loader
 * ignores the layout tail. The output is a copy; a stale generation/revision returns 0. */
struct HfApi;
typedef struct HfProviderLayoutApiV1
{
    uint32_t size;
    const struct HfApi* core;
    int (*get)(struct HfMod* mod, uint64_t generation, uint64_t revision, HfProviderLayoutView* out,
        HfProviderLayoutMember* members, uint32_t capacity);
} HfProviderLayoutApiV1;
typedef const HfProviderLayoutApiV1* (*HfProviderLayoutExport)(void);

typedef struct HfProviderDef
{
    uint32_t size, field_count;
    char key[HF_PROVIDER_KEY_BYTES];
    char title[HF_PROVIDER_TITLE_BYTES];
    const HfProviderField* fields;
    HfProviderApply apply;
    void* user;
    /* Optional placement on an existing editor object, not a new page or runtime component. */
    uint32_t target_kind, target_reserved;
    uint64_t target;
    char target_section[HF_PROVIDER_KEY_BYTES];
    uint32_t enum_count, enum_reserved;
    const HfProviderEnumDef* enums;
    const HfProviderLayoutDef* layout; /* optional, copied during registration */
    /* Exact editor targets use target == 0 and an exact category and page ID. PAGE with an empty section adds
     * a page-level group. CATEGORY uses category_position and requires a stock section key only for BEFORE or AFTER. */
    char target_category[HF_PROVIDER_PAGE_CATEGORY_BYTES];
    char target_page[HF_PROVIDER_PAGE_ID_BYTES];
    uint32_t category_position, category_reserved; /* HF_PROVIDER_CATEGORY_POSITION_V1; reserved must be zero */
} HfProviderDef;

typedef struct HfProviderReceipt
{
    uint32_t size, status, effect, persistence;
    uint64_t ticket, generation, revision;
    char reason[HF_PROVIDER_REASON_BYTES];
} HfProviderReceipt;

/* Resolve the exact named loader export from the running process. A valid size alone cannot distinguish SDK forks. */
#define HF_PROVIDER_API_EXPORT "hellforge_provider_api_v2"
struct HfApi;
typedef const struct HfApi* (*HfProviderApiExport)(void);

/* HfApi's append-only provider table. Check HfApi.size through the last member after the export attests it. */
#define HF_PROVIDER_API_FIELDS \
    uint64_t (*provider_register)(HfMod* mod, const HfProviderDef* def); \
    int (*provider_group)(HfMod* mod, uint32_t index, HfProviderGroup* out); \
    int (*provider_field)(HfMod* mod, uint64_t generation, uint64_t revision, uint32_t index, HfProviderField* out); \
    uint64_t (*provider_submit)(HfMod* mod, const HfProviderBatch* batch); \
    int (*provider_poll)(HfMod* mod, uint64_t ticket, HfProviderReceipt* out); \
    int (*provider_report)(HfMod* mod, uint64_t generation, uint64_t revision, uint32_t count, const HfProviderEdit* actual); \
    int (*provider_enum_choice)(HfMod* mod, uint64_t generation, uint64_t revision, const char* field, uint32_t index, HfProviderChoice* out);

/* Explicit permissions for the SDK's typed live field writer. */
#define HF_LIVE_SHARED 0x1u /* the target's record may be one other entities share */
#define HF_LIVE_BASE 0x2u   /* with value NULL: back to the field's base (get_live), including a saved Local Stats edit */

/* Expanded after HfApi so the legacy helper continues to use the same checked single-field operation. */
#define HF_PROVIDER_LIVE_HELPER \
static inline int hf_live_field_(HfMod* mod, HfRef target, HfField field, HfValue value, uint32_t flags) { return HF_API(mod)->set_live(mod, target, &field, &value, flags); }
#define hf_live(mod, target, C, f, value, flags) hf_live_field_((mod), (target), HF_LITERAL(HfField) HF_FIELD(C, f), HF_LITERAL(HfValue) value, (flags))


#endif
