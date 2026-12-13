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

For mod settings with no Browse target, leave the target fields empty. In F8, open **Mods**, choose the mod, and
open its **Mod settings** row to edit it. Apply uses the provider's normal group. Unknown or removed Browse targets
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

The layout is additive and optional. It does not delete fields or edit another group's layout. Custom field values
still go to the registering mod's normal typed provider group. Native and provider Apply remain separate.

Before using the extension, resolve `HF_PROVIDER_LAYOUT_EXPORT` from the loader and check that the returned table
has the expected size and the same `core` pointer as the attested provider API. On older loaders, use a normal
provider definition instead. The loader copies the declaration during registration; it need not stay allocated.
