    /* Check size and the function pointers. In init, pass the base size without effect callbacks,
     * or the full struct with both callbacks or neither. The ID never goes in a game's status field. */
    uint32_t (*register_status)(HfMod* mod, const HfStatusDef* def);
    /* NULL removes the caller's layer. Set a same-mod named default in init after registering it.
     * The default is published with the definition. A named choice replaces stock on mixed routes.
     * An editor write is refused if a saved slot choice would still override it. */
    int (*set_status_binding)(HfMod* mod, const HfStatusBindingTarget* target, const char* name, float strength, uint32_t reserved);
    int (*get_status_binding)(HfMod* mod, const HfStatusBindingTarget* target, HfStatusBindingValue* out);
    /* Read a live named instance for the exact current recipient. Game thread, 1 with out filled or 0 if absent. */
    int (*custom_status_active)(HfMod* mod, uint32_t entity, uint32_t id, HfCustomStatusValue* out);
    /* Editor only. Prepare a named-layer edit without changing its effective choice. Prepare the candidate settings
     * bytes with no loader lock held. Finish once on the same thread with 1 only after those bytes are ready, then
     * promote them to the settings file only on COMMITTED. A stale receipt never updates a replacement source or
     * definition. A failure promoting the file after COMMITTED leaves the effective edit session-only. */
    uint64_t (*prepare_status_binding)(HfMod* mod, const HfStatusBindingTarget* target, const char* name, float strength, uint64_t expected_generation, uint32_t expected_definition);
    uint32_t (*finish_status_binding)(HfMod* mod, uint64_t receipt, int saved);

    /* Editor-only mixed slot transaction. READY and source_generation identify an exact source. */
    int (*get_status_slot)(HfMod* mod, const HfStatusBindingTarget* target, HfStatusSlotValue* out);
    uint64_t (*prepare_status_slot)(HfMod* mod, const HfStatusBindingTarget* target, const HfStatusSlotChoice* choice, uint64_t expected_generation, uint32_t expected_definition, uint32_t options);
    /* Copy an explosion with a mod-owned native sphere. A failed definition adds no explosion. */
    uint32_t (*add_native_field_explosion)(HfMod*, const HfExplosion*, const HfNativeStatusField*);
    /* Read the admitted native receiver's ordered profile from its owning eligibility callback only.
     * Pass the exact borrowed contact. Returns 0 when unavailable; this does not mean immune. */
    int (*status_receiver_profile)(HfMod*, const HfStatusContact*, HfStatusReceiverProfile*);
    /* Select a same-mod copied damage row and exact admitted group/descriptor, inside eligibility.
     * A selection only runs after this named instance commits. There is no target or credit parameter. */
    int (*select_native_status_pulse)(HfMod*, const HfStatusContact*, const HfStatusNativePulse*);
