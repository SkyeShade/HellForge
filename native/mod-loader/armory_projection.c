static uint32_t ArmoryCopyGroup(const HfContent* c, const HfArmoryListRow* row)
{
    if (c->id != row->loadout_id || c->entity != row->entity || !c->mod ||
        c->size < offsetof(HfContent, armory_group) + sizeof c->armory_group) return 0;
    if (c->armory_group == HF_CONTENT_ARMORY_MODDED) return HF_ARMORY_VIEW_MODDED;
    if (c->armory_group == HF_CONTENT_ARMORY_BACKPORT) return HF_ARMORY_VIEW_VANILLA;
    return 0;
}

/* Zero means unresolved; only the list provider can affirm stock. */
static uint32_t ArmoryRowGroup(const HfArmoryProjection* view, const HfArmoryListRow* row)
{
    uint32_t group = 0;
    if (row->loadout_id == 0 || row->entity == 0) return 0;
    for (uint32_t i = 0; i < view->copy_count; ++i)
    {
        const HfContent* c = &view->copies[i];
        if (c->kind != HF_KIND_ITEM || (c->id != row->loadout_id && c->entity != row->entity)) continue;
        if (group) return 0;
        group = ArmoryCopyGroup(c, row);
        if (!group) return 0;
    }
    return group ? group : row->stock ? HF_ARMORY_VIEW_VANILLA : 0;
}

static int ArmoryProjectionValid(const HfArmoryProjection* view)
{
    return view && view->size >= offsetof(HfArmoryProjection, copy_count) + sizeof view->copy_count &&
        view->slot >= HF_ARMORY_SLOT_PRIMARY && view->slot <= HF_ARMORY_SLOT_THROWABLE && view->view <= HF_ARMORY_VIEW_MODDED &&
        view->row_count <= HF_ARMORY_MAX_ROWS && view->copy_count <= HF_ARMORY_MAX_COPIES &&
        (!view->row_count || view->rows) && (!view->copy_count || view->copies);
}

static int ArmoryRowValid(const HfArmoryProjection* view, const HfArmoryListRow* row)
{
    return row->slot == view->slot && row->stock <= 1;
}

static uint32_t ApiArmoryProject(const HfArmoryProjection* view, uint32_t* indices, uint32_t capacity, uint32_t* count)
{
    if (!count || !ArmoryProjectionValid(view)) return HF_ARMORY_PROJECT_INVALID;
    uint32_t projected[HF_ARMORY_MAX_ROWS], used = 0;
    for (uint32_t i = 0; i < view->row_count; ++i)
    {
        const HfArmoryListRow* row = &view->rows[i];
        if (!ArmoryRowValid(view, row)) return HF_ARMORY_PROJECT_INVALID;
        if (view->view == HF_ARMORY_VIEW_ALL) { projected[used++] = i; continue; }
        uint32_t group = ArmoryRowGroup(view, row);
        if (!group) return HF_ARMORY_PROJECT_UNRESOLVED;
        if (group == view->view) projected[used++] = i;
    }
    if (used > capacity || (used && !indices)) return HF_ARMORY_PROJECT_NO_ROOM;
    if (used) memcpy(indices, projected, used * sizeof projected[0]);
    *count = used;
    return HF_ARMORY_PROJECT_OK;
}
