/* The crash note (crash_notes.c): every fatal code it watches is noted, at most four times per code, so one code's
 * faults leave the others theirs; an access violation says what it read, the other codes say nothing of an access; a
 * stack overflow is written by the crash worker, for the crashed thread; a code it does not watch is left alone. The
 * first noted fault leaves the small dump (crash-<pid>.dmp, written by the worker), the only one of the session. A Lua
 * error (LuaJIT's 0xE24C4A00 + status) is noted eight times with its status, and the fail-fast note repeats the last.
 * Included by stats_test.c. */

/* How often `needle` occurs in text. */
static int CrashCount(const char* text, const char* needle)
{
    int count = 0;
    for (const char* at = strstr(text, needle); at != NULL; at = strstr(at + 1, needle)) count++;
    return count;
}

/* The fixture's modloader.log, into text (size bytes, ending in 0). */
static void CrashLogText(const wchar_t* path, char* text, size_t size)
{
    FILE* file = _wfopen(path, L"rb");
    assert(file != NULL);
    size_t read = fread(text, 1, size - 1, file);
    text[read] = 0;
    fclose(file);
}

/* Raises `code` at the crash note `times` times, as the fault at 0x1234 with this stack. */
static void CrashRaise(EXCEPTION_POINTERS* info, DWORD code, int times)
{
    info->ExceptionRecord->ExceptionCode = code;
    for (int i = 0; i < times; i++) assert(CrashNote(info) == EXCEPTION_CONTINUE_SEARCH);
}

static void CrashNotesFixture(void)
{
    wchar_t folder[MAX_PATH], path[MAX_PATH];
    assert(GetTempPathW(MAX_PATH, folder));
    swprintf(folder + wcslen(folder), MAX_PATH - wcslen(folder), L"hellforge-crash-notes-%lu", GetCurrentProcessId());
    CreateDirectoryW(folder, NULL);
    swprintf(path, MAX_PATH, L"%ls\\modloader.log", folder);
    DeleteFileW(path);
    HANDLE saved = g_log;
    wchar_t savedLogs[MAX_PATH], dump[MAX_PATH];
    wcscpy(savedLogs, g_logs);
    wcscpy(g_logs, folder);
    swprintf(dump, MAX_PATH, L"%ls\\crash-%lu.dmp", folder, GetCurrentProcessId());
    DeleteFileW(dump);
    g_log = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    assert(g_log != INVALID_HANDLE_VALUE);
    SetEnvironmentVariableW(L"HELLFORGE_CRASH_DUMP", NULL); /* no full dump: the small one */
    StartCrashWorker();
    assert(g_crashWorkerReady && g_crashWorkerId != 0);

    static uintptr_t stack[300];
    EXCEPTION_RECORD record = {0};
    CONTEXT context = {0};
    context.Rsp = (DWORD64)(uintptr_t)stack;
    record.ExceptionAddress = (void*)(uintptr_t)0x1234;
    record.NumberParameters = 2;
    record.ExceptionInformation[1] = 0x10;
    EXCEPTION_POINTERS info = {&record, &context};
    /* a fault inside a DllMain (a tablet driver's Wintab32.dll): noted, its dump left for a later crash, or the dump and
     * the faulting thread wait for each other over the loader lock */
    RTL_CRITICAL_SECTION* loaderLock = *(RTL_CRITICAL_SECTION**)(__readgsqword(0x60) + 0x110);
    assert(!HoldsLoaderLock());
    EnterCriticalSection(loaderLock);
    assert(HoldsLoaderLock());
    CrashRaise(&info, EXCEPTION_ACCESS_VIOLATION, 1);
    LeaveCriticalSection(loaderLock);
    assert(g_crashDumped == 0 && GetFileAttributesW(dump) == INVALID_FILE_ATTRIBUTES);
    CrashRaise(&info, EXCEPTION_ACCESS_VIOLATION, 5);      /* four noted, the first of them above */
    record.NumberParameters = 0;
    CrashRaise(&info, CRASH_HEAP_CORRUPTION, 1);           /* the access violations left the other codes their notes */
    CrashRaise(&info, EXCEPTION_INT_DIVIDE_BY_ZERO, 1);
    CrashRaise(&info, EXCEPTION_ILLEGAL_INSTRUCTION, 1);
    CrashRaise(&info, 0xE06D7363, 1);                      /* a C++ exception: not a crash yet */
    CrashRaise(&info, EXCEPTION_STACK_OVERFLOW, 1);        /* through the worker */
    CrashRaise(&info, LUA_ERROR_CODE + 2, 9);               /* Lua errors: the first eight noted, the last kept */
    CrashRaise(&info, LUA_ERROR_CODE + 4, 1);
    static uintptr_t frames[512];
    FailFastNote((uintptr_t)frames, (uintptr_t)GetModuleHandleW(NULL) + 0x10); /* repeats the last Lua error */

    static char text[64 * 1024];
    CrashLogText(path, text, sizeof text);
    char thread[64];
    snprintf(thread, sizeof thread, "on thread %lu at ?+0x1234 (0x1234)", GetCurrentThreadId());
    assert(CrashCount(text, "crash: c0000005 ") == 4 && CrashCount(text, "(0x1234), reading 0x10; rax 0 ") == 4);
    assert(CrashCount(text, "crash: c0000374 ") == 1 && CrashCount(text, "crash: c0000094 ") == 1 && CrashCount(text, "crash: c000001d ") == 1);
    assert(CrashCount(text, "crash: c00000fd ") == 1 && CrashCount(text, thread) == 8 && CrashCount(text, "(0x1234); rax 0 ") == 4);
    assert(CrashCount(text, "e06d7363") == 0 && CrashCount(text, "crash: by module: at no module") == 8);
    char lua[160];
    snprintf(lua, sizeof lua, "raised: no message (a runtime error, thread %lu); stack:; outside the game: none", GetCurrentThreadId());
    assert(CrashCount(text, "crash: Lua error e24c4a02 ") == 8 && CrashCount(text, lua) == 8 && CrashCount(text, "e24c4a04") == 0);
    snprintf(lua, sizeof lua, "crash: the last Lua error raised before it: no message (out of memory, thread %lu)", GetCurrentThreadId());
    assert(CrashCount(text, lua) == 1 && CrashCount(text, "WwiseFlowCallbacks") == 0 && g_luaErrors == 10);
    assert(strstr(text, lua) > strstr(text, "crash: fail-fast about to end the game"));
    uintptr_t initLevel[3] = {0, 0x7000 + CRASH_FLOW_CALLBACKS_RETURN, 0};           /* InitLevel's return on the stack */
    assert(LuaErrorAtFlowCallbacks(initLevel, 3, 0x7000) && !LuaErrorAtFlowCallbacks(initLevel, 3, 0x8000));
    assert(!LuaErrorAtFlowCallbacks(initLevel, 3, 0) && GameLuaState(0) == 0 && !strcmp(LuaStatusName(LUA_ERROR_CODE + 9), "an unknown status"));
    char dumped[64];
    snprintf(dumped, sizeof dumped, "crash dump: small dump written (thread %lu, ", GetCurrentThreadId());
    assert(CrashCount(text, dumped) == 1 && CrashCount(text, "crash dump:") == 1 && g_crashWorkerReady);
    assert(strstr(text, dumped) > strstr(text, "crash: by module:")); /* after the first note */
    FILE* file = _wfopen(dump, L"rb");
    char signature[4] = {0};
    assert(file != NULL && fread(signature, 1, 4, file) == 4 && !memcmp(signature, "MDMP", 4));
    fclose(file);
    DeleteFileW(dump);

    CloseHandle(g_log);
    g_log = saved;
    wcscpy(g_logs, savedLogs);
    DeleteFileW(path);
    RemoveDirectoryW(folder);
    memset((void*)g_crashNoted, 0, sizeof g_crashNoted);
    g_crashDumped = 0;
    g_luaErrors = 0;
    puts("PASS crash notes: access violations, illegal instructions, heap corruption, stack overflow (by the worker) and "
        "divide by zero, four of each code; the small dump of the first, by the worker; Lua errors, eight noted, the last "
        "repeated by the fail-fast note");
}
