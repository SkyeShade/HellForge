// SPDX-License-Identifier: GPL-3.0-or-later

// A normal private explosion copy with no inherited native field.
static uint32_t ApiAddNativeFieldExplosion(HfMod* mod, const HfExplosion* explosion, const HfNativeStatusField* field)
{
    HfnrTemplate nativeField;
    if (!mod || g_callingMod != mod || mod->staging || !g_modsSettingUp || ModGone(mod) ||
        strcmp(g_build,"25480438") || !HfnrCompile(field,RefStatusKnown,&nativeField)) return 0;
    const uint32_t type = ApiAddExplosion(mod,explosion);
    if (type)
    {
        g_explosions[type - EXP_VANILLA].nativeField = nativeField;
        InterlockedExchange(&g_csProjectileFieldWanted,1);
    }
    return type;
}

static int CsNsAuthoredLocal(const HfmadExplosion* request)
{
    ActHealth h;
    const char* reason;
    int authority = 0;
    const uint32_t avatar = ActLocalAvatar(g_eventsGame,1,&h,&reason);
    return avatar && avatar == request->owner && request->source && request->source != UINT32_MAX &&
        (!request->creditor || request->creditor == ActLocalPeer(g_eventsGame)) &&
        ActMission(g_eventsGame,&authority,NULL) && authority == 1;
}


static int CsNsSerialAvailable(uintptr_t manager,uint32_t count,uint32_t serial)
{
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t active;
        if (SafeRead(manager + HFNS_FIELDS + (uintptr_t)i * 80u + 0x18u,&active,sizeof active) ||
            active == serial) return 0;
    }
    return 1;
}

static int CsNsAllowsAuthored(const CsNsOrigin* origin,const HfnrTemplate* field)
{
    return field && (uintptr_t)field==origin->fieldTemplate &&
        (origin->projectile || CsNsAuthoredLocal(&origin->request));
}

static void CsNsSpawnAuthored(CsNsOrigin* origin)
{
    if (!origin || origin->attempted || origin->templateId) return;
    const HfnrTemplate* field = CsNsAuthoredTemplate(origin->source,origin->owner);
    if (!CsNsAllowsAuthored(origin,field)) return;
    HfcTime now;
    uintptr_t manager;
    const HfMod* owner;
    uint32_t id, count, sphere, expected;
    if (CsNativeMissionTime(&now) != HFC_ACTIVE || now.world != origin->world ||
        !EvpPtr(g_eventsGame + HFNS_MANAGER,&manager) || manager != origin->manager ||
        g_csNsCatalogue[origin->source].generation != origin->generation ||
        CsInstalledExplosionRow(g_eventsGame,origin->source,&owner) != origin->row || owner != origin->owner ||
        CsNsTemplateFor(origin->source,origin->row,owner,&id) != (uintptr_t)field || id ||
        SafeRead(manager + HFNS_COUNT,&count,sizeof count) || SafeRead(manager + 0x48008u,&sphere,sizeof sphere) ||
        SafeRead(manager + 0x12003cu,&expected,sizeof expected) ||
        count >= 4096u || !sphere || sphere >= 4096u || !expected || expected == UINT32_MAX ||
        !CsNsSerialAvailable(manager,count,expected)) return;

    _Alignas(16) CsNsFieldPlan plan;
    if (!CsNsPlanField(origin,&field->spec,&plan)) return;
    const int named=CsSlotsHaveNamed(&plan.choices);
    if (!plan.spec.slots[0].id && !named) return;
    origin->attempted=1;

    /* Native storage owns its copies; this call-local spec never enters the stock template table. */
    _Alignas(16) float pos[4] = {origin->request.centre[0],origin->request.centre[1],origin->request.centre[2],0};
    const uint32_t serial = g_csNsCreateOriginal(0,&plan.spec,pos,field->radius,field->radius,field->seconds,
         0,0,origin->request.creditor,origin->request.source);
    HfNativeStatusSlot slots[4];
    const uintptr_t native = serial == expected ? CsNsFieldRow(manager,serial) : 0;
    if (!native || SafeRead(native + 0x28u,slots,sizeof slots) || memcmp(slots,plan.spec.slots,sizeof slots) ||
        (named && !CsNsRecordBorn(origin,serial,&plan))) return;
    ApiLog((HfMod*)owner,"native field: source %u serial %u radius %.2f lifetime %.2f stock IDs %u,%u,%u,%u",
        origin->source,serial,(double)field->radius,(double)field->seconds,slots[0].id,slots[1].id,slots[2].id,slots[3].id);
}

static void CsNsSpawnRecordedAuthored(CsNsOrigin* origin,int recordedIndirect)
{
    /* Losing a known indirect witness is not the ordinary local fallback. */
    if (!recordedIndirect || origin->projectile) CsNsSpawnAuthored(origin);
}
