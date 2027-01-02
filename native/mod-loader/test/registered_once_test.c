/* registered-items.json while the mods set up (registry.c RegisteredItemsReady): written once, after the last of them,
 * with every mod's items, also when one is refused; and at once for what comes later. Included by stats_test.c. */

/* The file's text (free it), or NULL when there is none; the file is removed. */
static char* TakeRegisteredItems(void)
{
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%ls\\registered-items.json", g_logs);
    HANDLE file = CreateFileW(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(file, NULL), read = 0;
    char* text = (char*)calloc(1, (size_t)size + 1);
    assert(text != NULL && ReadFile(file, text, size, &read, NULL) && read == size);
    CloseHandle(file);
    assert(DeleteFileW(path));
    return text;
}

static void RegisteredOnceFixture(void)
{
    wchar_t saved[MAX_PATH];
    wcscpy(saved, g_logs);
    assert(GetTempPathW(MAX_PATH, g_logs));
    swprintf(g_logs + wcslen(g_logs), MAX_PATH - wcslen(g_logs), L"hellforge-registered-once-%lu", GetCurrentProcessId());
    CreateDirectoryW(g_logs, NULL);
    int weaponsBefore = g_weaponCount, before = g_attachmentCount;
    LONG ready = InterlockedExchange(&g_fired[HF_EVENT_ENTITIES_READY], 0);
    assert(WeaponRoom(g_weaponCount + 1));
    memset(&g_weapons[g_weaponCount], 0, sizeof g_weapons[0]);
    g_weapons[g_weaponCount].id = 0x7E58u;
    g_weapons[g_weaponCount].mod = &g_mods[0];
    g_weaponCount++;
    const uint32_t weapon = 0x7E58u, none = 0x7E59u;
    char name[64];
    HfAttachment mag = {sizeof mag, 0xBA5E0001u, name, 0, NULL, NULL, &weapon, 1};

    g_modsSettingUp = 1;
    RegisteredItemsReady(); /* nothing added: nothing to write */
    for (int i = 0; i < 40; i++)
    {
        snprintf(name, sizeof name, "test/once/\"mag\"-%d", i);
        mag.weapons = i == 20 ? &none : &weapon; /* one refused */
        assert((ApiAddAttachment(&g_mods[0], &mag) != 0) == (i != 20));
    }
    assert(TakeRegisteredItems() == NULL);
    g_modsSettingUp = 0;
    RegisteredItemsReady();
    char* text = TakeRegisteredItems();
    assert(text != NULL && !strcmp(text + strlen(text) - 3, "]}\n") && Occurrences(text, "\"copyOf\":3126722561,") == 39);
    assert(strstr(text, "\"name\":\"test/once/\\\"mag\\\"-39\",\"weapons\":[32344]}") != NULL && strstr(text, "mag\\\"-20\"") == NULL);
    free(text);
    RegisteredItemsReady(); /* once */
    assert(TakeRegisteredItems() == NULL);

    snprintf(name, sizeof name, "test/once/late");
    mag.weapons = &weapon;
    assert(ApiAddAttachment(&g_mods[0], &mag) != 0);
    text = TakeRegisteredItems();
    assert(text != NULL && Occurrences(text, "\"copyOf\":3126722561,") == 40 && strstr(text, "test/once/late") != NULL);
    free(text);

    g_attachmentCount = before;
    g_weaponCount = weaponsBefore;
    InterlockedExchange(&g_fired[HF_EVENT_ENTITIES_READY], ready);
    RemoveDirectoryW(g_logs);
    wcscpy(g_logs, saved);
    puts("PASS registered items: written once after the mods set up, whole, with a refused one left out, and at once for a later one");
}
