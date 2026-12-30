/* hooks, smaller DXVK memory blocks, and the Christmas door */
static void *patch(void **slot, void *mine)
{
    DWORD old, ignored;
    void *before = *slot;
    if (before == mine) return NULL;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) { line("hook: VirtualProtect failed %lu", GetLastError()); return NULL; }
    InterlockedExchangePointer(slot, mine);
    VirtualProtect(slot, sizeof(*slot), old, &ignored);
    return before;
}
/* the original is stored before the slot changes, so a call from another thread never finds it missing */
#define HOOK(type, object, method) do { void **s_ = (void **)&((type *)(object)->lpVtbl)->method; \
        if (*s_ != (void *)my_##method) { *(void **)&real_##method = *s_; patch(s_, (void *)my_##method); } } while (0)


#define DX_IMAGE 0x427000
static int cfg_block_mb = 64;

static int limit_blocks(char *dll, unsigned mb)
{
    static const struct { unsigned at, before; unsigned char code[11]; } spot[2] = {
        {0x10847b, 1, {0xb8, 0, 0, 0, 0x10}}, {0x108600, 7, {0x49, 0xc7, 0x81, 0x28, 0x01, 0, 0, 0, 0, 0, 0x10}}};
    IMAGE_NT_HEADERS *nt = dll ? (IMAGE_NT_HEADERS *)(dll + ((IMAGE_DOS_HEADER *)dll)->e_lfanew) : NULL;
    unsigned bytes = mb << 20;
    if (mb != 16 && mb != 32 && mb != 64 && mb != 128) { line("video memory blocks: left at DXVK's own size"); return 0; }
    if (!nt || nt->OptionalHeader.SizeOfImage != DX_IMAGE) { line("video memory blocks: another d3d11.dll, nothing changed"); return 0; }
    for (int i = 0; i < 2; i++) if (memcmp(dll + spot[i].at, spot[i].code, spot[i].before + 4)) { line("video memory blocks: unexpected code, nothing changed"); return 0; }
    for (int i = 0; i < 2; i++) {
        char *to = dll + spot[i].at + spot[i].before;
        DWORD old, unused;
        if (!VirtualProtect(to, 4, PAGE_EXECUTE_READWRITE, &old)) { line("video memory blocks: VirtualProtect failed (%lu) at spot %d", GetLastError(), i); return 0; }
        memcpy(to, &bytes, 4);
        VirtualProtect(to, 4, old, &unused);
        FlushInstructionCache(GetCurrentProcess(), to, 4);
        if (memcmp(to, &bytes, 4)) { line("video memory blocks: spot %d did not change", i); return 0; }
    }
    line("video memory blocks: at most %u MB instead of 256", mb);
    return 1;
}


static int hook_import(HMODULE module, const char *dll, const char *name, void *mine, void **real_out)
{
    BYTE *b = (BYTE *)module;
    IMAGE_NT_HEADERS *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (void *)(b + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; d++) {
        IMAGE_THUNK_DATA *names, *iat;
        if (_stricmp((char *)b + d->Name, dll) || !d->OriginalFirstThunk) continue;
        names = (void *)(b + d->OriginalFirstThunk);
        iat = (void *)(b + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG64) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + names->u1.AddressOfData))->Name, name)) continue;
            *real_out = (void *)iat->u1.Function;
            return patch((void **)&iat->u1.Function, mine) != NULL;
        }
    }
    return 0;
}

/* ---------- where the code is ---------- */

#define GA_STUB 0x34245a0
#define GA_SLOT 0x4173f00
#define GA_LOAD_SCENE_ASYNC 0x3023a40
#define GA_SCENE_AT 0x30234f0
#define GA_SCENE_COUNT 0x30244e0
#define GA_UNLOAD_SCENE_INTERNAL 0x3023f90
static char *game_code;
static int cfg_unload_first = 1;
static void *(*unload_unused)(void);

static void (*create_scene)(void *name, void *parameters, u64 *scene);
static int in_event; /* the last level loaded was an event level */

static int starts_with(void *name, const char *want)
{
    int len = name ? *(int *)((char *)name + 0x10) : 0, i = 0; /* an il2cpp string: length, then UTF-16 text */
    const WCHAR *text = (const WCHAR *)((char *)name + 0x14);
    while (want[i] && i < len && text[i] == (WCHAR)want[i]) i++;
    return !want[i];
}

/* Unity keeps the last loaded scene, so make an empty one first; then unload all the others and what only they used.
 * Unity does these jobs in the order they were asked for, before the load that follows. */
static void drop_loaded_levels(const char *why)
{
    static const WCHAR spare_name[] = L"PlayroomsBetween";
    struct { const void *text; int length; } span = {spare_name, 16};
    int parameters[2] = {0, 0}, n = 0, started = 0, count = ((int (*)(void *))(game_code + GA_SCENE_COUNT))(NULL);
    u64 scenes[8], spare = 0;
    if (!create_scene || !unload_unused || count < 1 || count > 8) { line("%s: %d levels loaded, functions missing or unexpected: normal load", why, count); return; }
    for (; n < count; n++) scenes[n] = ((u64 (*)(int, void *))(game_code + GA_SCENE_AT))(n, NULL);
    create_scene(&span, parameters, &spare);
    if (!spare || ((int (*)(void *))(game_code + GA_SCENE_COUNT))(NULL) != count + 1) { line("%s: no empty level made: normal load", why); return; }
    for (int i = 0; i < n; i++) if (((void *(*)(u64, int, void *))(game_code + GA_UNLOAD_SCENE_INTERNAL))(scenes[i], 1, NULL)) started++;
    line("%s: %d of %d old levels unloading, freeing unused assets %s", why, started, n, unload_unused() ? "started" : "NOT started");
}

static void *my_load_scene_async(void *name, int mode, void *method)
{
    void *(*load)(void *, int, void *) = (void *)(game_code + GA_LOAD_SCENE_ASYNC);
    if (mode == 0) { /* one level replaces the others */
        int event = starts_with(name, "EventLocation");
        if (event) drop_loaded_levels("into the event level");
        else if (in_event && starts_with(name, "LevelLocation")) drop_loaded_levels("back to the main level");
        in_event = event;
    }
    return load(name, mode, method);
}

static void hook_game(void)
{
    static const unsigned char stub[] = {0x48, 0x8b, 0x05}, tail[] = {0x48, 0x85, 0xc0, 0x74, 0x02, 0xff, 0xe0, 0xe9};
    static int done;
    char *g;
    void *(*resolve)(const char *);
    if (done || !cfg_unload_first || !(g = (char *)GetModuleHandleA("GameAssembly.dll"))) return;
    done = 1;
    if (((IMAGE_NT_HEADERS *)(g + ((IMAGE_DOS_HEADER *)g)->e_lfanew))->OptionalHeader.SizeOfImage < GA_SLOT + 8 ||
        memcmp(g + GA_STUB, stub, sizeof(stub)) || memcmp(g + GA_STUB + 7, tail, sizeof(tail))) { line("event level: GameAssembly.dll is not the patched one, nothing hooked"); return; }
    resolve = (void *)GetProcAddress((HMODULE)g, "il2cpp_resolve_icall");
    if (resolve) unload_unused = resolve("UnityEngine.Resources::UnloadUnusedAssets_Injected");
    if (resolve) create_scene = resolve("UnityEngine.SceneManagement.SceneManager::CreateScene_Injected");
    game_code = g;
    InterlockedExchangePointer((void *volatile *)(g + GA_SLOT), (void *)my_load_scene_async);
    line("event level: hook in place, UnloadUnusedAssets %s, CreateScene %s", unload_unused ? "found" : "NOT found", create_scene ? "found" : "NOT found");
}

