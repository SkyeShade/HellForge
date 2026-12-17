# Laying out a mod's settings in the editor

<!-- diataxis: how-to -->

Set `HfProviderDef.target_kind` to `HF_PROVIDER_TARGET_EDITOR_PAGE`, leave `target` at zero, and set
`target_category` and `target_page` to the existing Browse object's exact `category` and `id`. These are the values
in the editor's generated catalogue, not the display name or a runtime table number. For an existing SDK-added
weapon or stratagem page, the page ID is `mod/<canonical content name>`; for a registered projectile page, it is
`mod/projectile/<owner>/<canonical content name>`. A mod cannot create a Browse page with this declaration.
A removed page, unknown ID or duplicated exact category and ID does not receive the group.

Leave `target_section` empty for a group on the page itself, including when there are no native rows. To place it
inside an existing section with a category header, supply the section key without the `c|` prefix. The original
`HF_KIND_ENTITY` target with a numeric entity and section still works for the same stock primary and secondary
weapon pages. On a copied projectile, prefix the stock section key with `projectile:` or `damage:`. For example,
`projectile:projectile` selects its projectile section, and `damage:damage` selects its linked damage section.

To add a top-level section beside the stock sections, set `target_kind` to `HF_PROVIDER_TARGET_EDITOR_CATEGORY`.
Set the same exact `target_category` and `target_page`, and leave `target` at zero.
Use a distinct group `key` for each section, even for two sections by the same mod on one page.
The group's `title` is the header. Select it to see which mod added it; its mod-added badge shows even when closed.

Set `category_position` to place the section:

| Position | `target_section` |
| --- | --- |
| `HF_PROVIDER_CATEGORY_FIRST` or `HF_PROVIDER_CATEGORY_LAST` | Leave it empty. |
| `HF_PROVIDER_CATEGORY_BEFORE` or `HF_PROVIDER_CATEGORY_AFTER` | Use the stock section key, such as `ammo`, without `c\|`. |

Use the exact catalogue key, not the heading's display text. A missing or ambiguous anchor does not show the section.
An after group comes before a before group at the same boundary. Within one position, lower `order` comes first,
then owner and group key. The stock sections stay in their original order.

In F8, open **Mods**, choose the mod and expand an item to see its stock and custom fields together.
Choose **Restore Mod Default** beside a changed field, or **Restore Mod Defaults** on the item to restore all its changed fields for this mod.
These buttons appear only when a value differs from its mod default. Use **Apply** to commit pending changes or **Discard** to drop them.

For mod settings with no Browse target, leave the target fields empty. In F8, open **Mods**, choose the mod, and
open its **Mod settings** row to edit it. Apply sends each provider's staged fields through its normal group, alongside any staged stock edits. Unknown or removed Browse targets
do not appear as untargeted settings.

Supply `layout` to control member order, or omit it for the registered field order on an exact-page target.
The provider's `title` is the group heading. Lower `order` appears first among authored groups on the page or in the
section; ties sort by owner and group key.

In the layout's `members`, list each provider field once, as `HF_PROVIDER_LAYOUT_FIELD` with its registered field
key. When targeting a section, you can also list an existing native scalar row as `HF_PROVIDER_LAYOUT_NATIVE`
with its exact catalogue key in that section. This moves that one native control, not a copy of its value. A missing, ambiguous, locked,
unsupported, or contested reference leaves the original row where it was.

The editor keeps the native label,
format, validation, Apply, Local Stats saving, and Host lock. The mod never sees a native edit in its provider
callback, and cannot set the native field's default or claim its value through a reference.

A top-level section works with or without `layout`, but cannot include `HF_PROVIDER_LAYOUT_NATIVE`.
If an older loader rejects the category target, an author can register an ordinary exact-page group instead.
The new section needs a loader and editor that both support the category target. An older editor does not show it.

The layout is additive and optional. It does not delete fields or edit another group's layout. Custom field values
still go to the registering mod's normal typed provider group. One Apply runs stock edits and provider groups independently.

Before using the extension, resolve `HF_PROVIDER_LAYOUT_EXPORT` from the loader and check that the returned table
has the expected size and the same `core` pointer as the attested provider API. On older loaders, use a normal
provider definition instead. The loader copies the declaration during registration; it need not stay allocated.
