/* PlayroomsFix: a winhttp.dll that sits beside Playrooms.exe and makes the game fit in a PS4's memory (OrbisDesk).
 * Unofficial. Contains none of the game's files or bytes: only differences and checksums.
 *
 * UnityPlayer.dll loads it before any game code runs. It then
 *   1. checks all eight files: size, and every byte it is about to change plus 8 on each side. If anything is unknown, nothing is written
 *      (ForcePlugin... in PlayroomsFix.ini: only the unknown files are skipped; bytes it does not know are never changed);
 *   2. writes the changes (or, when switched off in PlayroomsFix.ini, the original bytes);
 *   3. in memory only: smaller DXVK memory blocks, and unloading the old level at the Christmas door, and another
 *      lighting shader for skin, because the game's own one hangs the PS4's graphics chip in the ending. */
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "exports.inc"
#include "patches.inc"
typedef unsigned long long u64;

#define GA_BUILD 0x6b271428u /* GameAssembly.dll of game version 1.0.9: the time stamp in its header, the same before and after patching */
#define FILES ((int)(sizeof(files) / sizeof(files[0])))
static char folder[MAX_PATH];
static CRITICAL_SECTION log_lock;
static volatile LONG device_made;

static void line(const char *format, ...)
{
    char b[600], path[MAX_PATH + 32];
    DWORD done;
    HANDLE f;
    va_list args;
    int n;
    va_start(args, format);
    n = vsnprintf(b, sizeof(b) - 2, format, args);
    va_end(args);
    if (n < 0) return;
    if (n > (int)sizeof(b) - 3) n = sizeof(b) - 3;
    b[n++] = '\r'; b[n++] = '\n';
    snprintf(path, sizeof(path), "%sPlayroomsFix.log", folder);
    EnterCriticalSection(&log_lock);
    f = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) { WriteFile(f, b, n, &done, NULL); CloseHandle(f); }
    LeaveCriticalSection(&log_lock);
}

#include "shared.inc"

/* ---------- the game's files ---------- */
static int read_at(HANDLE f, unsigned at, void *to, DWORD n)
{
    LARGE_INTEGER p; DWORD got = 0;
    p.QuadPart = at;
    return SetFilePointerEx(f, p, NULL, FILE_BEGIN) && ReadFile(f, to, n, &got, NULL) && got == n;
}

static int write_at(HANDLE f, unsigned at, const void *from, DWORD n)
{
    LARGE_INTEGER p; DWORD done = 0;
    p.QuadPart = at;
    return SetFilePointerEx(f, p, NULL, FILE_BEGIN) && WriteFile(f, from, n, &done, NULL) && done == n;
}

static HANDLE open_file(int i, DWORD access)
{
    char path[MAX_PATH + 64];
    snprintf(path, sizeof(path), "%s%s", folder, files[i].name);
    return CreateFileA(path, access, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
}

static u64 checksum(const unsigned char *b, int n) /* FNV-1a */
{
    u64 h = 0xcbf29ce484222325ULL;
    while (n--) h = (h ^ *b++) * 0x100000001b3ULL;
    return h;
}

/* bring one place into the wanted state: the difference turns original into patched and patched into original */
static int change(HANDLE f, int r, int want)
{
    unsigned char b[512];
    int n = runs[r].n;
    u64 goal = want ? runs[r].patched : runs[r].original;
    if (!read_at(f, runs[r].at, b, n)) return 0;
    if (checksum(b, n) == goal) return 1;
    for (int i = SIDE; i < n - SIDE; i++) b[i] ^= blob[runs[r].data + i - SIDE];
    return checksum(b, n) == goal && write_at(f, runs[r].at + SIDE, b + SIDE, n - 2 * SIDE);
}

/* the game's code is only ever changed in the exact build this was made for, forced or not */
static int is_code(int i) { return !strcmp(files[i].name, "GameAssembly.dll"); }
static int known_build(HANDLE f)
{
    unsigned at, stamp;
    return read_at(f, 60, &at, 4) && at < 4096 && read_at(f, at + 8, &stamp, 4) && stamp == GA_BUILD;
}

/* how many places still need writing to reach the wanted state; -1: not the file this was made for */
static int check(HANDLE f, int i, int want, int any_size)
{
    LARGE_INTEGER size;
    int todo = 0;
    if (!GetFileSizeEx(f, &size) || (size.QuadPart != files[i].size && (!any_size || is_code(i)))) return -1;
    if (is_code(i) && !known_build(f)) return -1;
    for (int r = files[i].first; r < files[i].first + files[i].count; r++) {
        unsigned char b[512];
        u64 sum;
        if (!read_at(f, runs[r].at, b, runs[r].n)) return -1;
        sum = checksum(b, runs[r].n);
        if (sum == (want ? runs[r].patched : runs[r].original)) continue;
        if (sum != (want ? runs[r].original : runs[r].patched)) return -1;
        todo++;
    }
    return todo;
}

/* 1: every file is in the wanted state. each_alone: a file that is not known is skipped instead of stopping everything */
static int patch_files(const int *want, int each_alone, int removing)
{
    int todo[FILES], total = 0, unknown = 0, good = 1;
    for (int i = 0; i < FILES; i++) {
        HANDLE f = open_file(i, GENERIC_READ);
        todo[i] = -1;
        if (f != INVALID_HANDLE_VALUE) { todo[i] = check(f, i, want[i], each_alone); CloseHandle(f); }
        if (todo[i] < 0) { line("%s: %s%s", files[i].name, f == INVALID_HANDLE_VALUE ? "cannot be opened" : "not the version this patch was made for", each_alone ? ", skipped" : ""); unknown++; todo[i] = 0; }
        else total += todo[i];
    }
    if (unknown && !each_alone) {
        line("NOTHING WAS CHANGED. The game may have been updated, or a file is changed by something else.");
        line("To try anyway, see ForcePluginOnIncompatibleVersionWarningThisMayCauseCorruption in PlayroomsFix.ini. Back up your save first.");
        return 0;
    }
    if (unknown) line("%s: %d of %d files are not known and stay as they are.", removing ? "RemovePatches" : "FORCED on an incompatible version", unknown, FILES);
    if (unknown == FILES) return 0;
    if (!total) { line("Game files: already as wanted."); return 1; }
    /* open all of them for writing first, so a file that cannot be written stops this before the first change */
    HANDLE f[FILES];
    for (int i = 0; i < FILES; i++) {
        f[i] = todo[i] ? open_file(i, GENERIC_READ | GENERIC_WRITE) : NULL;
        if (f[i] == INVALID_HANDLE_VALUE) {
            line("%s cannot be written (error %lu). NOTHING WAS CHANGED.", files[i].name, GetLastError());
            while (i--) if (f[i]) CloseHandle(f[i]);
            return 0;
        }
    }
    for (int i = 0; i < FILES; i++) {
        if (!f[i]) continue;
        for (int r = files[i].first; r < files[i].first + files[i].count; r++)
            if (!change(f[i], r, want[i])) good = 0;
        if (!FlushFileBuffers(f[i])) good = 0;
        if (check(f[i], i, want[i], each_alone)) good = 0;
        CloseHandle(f[i]);
        line("%s: %s%s", files[i].name, want[i] ? "patched" : "original bytes put back", good ? "" : " - FAILED");
    }
    line(good ? "Game files: done." : "Game files: NOT finished. Start the game again; the rest is tried again.");
    return good;
}

/* Unity's crash helper is a second program that takes memory and once crashed at start on a PS4 */
static void crash_helper(int off)
{
    char exe[MAX_PATH + 40], old[MAX_PATH + 40];
    snprintf(exe, sizeof(exe), "%sUnityCrashHandler64.exe", folder);
    snprintf(old, sizeof(old), "%sUnityCrashHandler64.exe.old", folder);
    if (MoveFileExA(off ? exe : old, off ? old : exe, 0)) line("UnityCrashHandler64.exe: %s", off ? "renamed to .old" : "name put back");
}

/* ---------- in memory ---------- */
/* HDRP lights the screen with 29 compute shaders, by the kinds of light and material in a tile. Number 12 (all lights, skin)
 * gets all 256 vector registers from OrbisDesk's graphics driver up to at least 04.79, and then never finishes on a PS4: the
 * ending freezes (OrbisDesk pull request #618). Number 7 (all lights, plain material) has every input in the same place and
 * stands in for it. They are recognised by the checksum inside the shader, so in a game version with other shaders nothing happens. */
#define SKIN_LIGHT 0xcf0cfcb6f2555478ull
#define PLAIN_LIGHT 0x1d46ca2a8fc138d3ull
static ID3D11ComputeShader *volatile skin_light, *volatile plain_light; /* the newest of each; references kept */
static HRESULT (STDMETHODCALLTYPE *real_CreateComputeShader)(ID3D11Device *d, const void *b, SIZE_T n, ID3D11ClassLinkage *l, ID3D11ComputeShader **o);
static HRESULT STDMETHODCALLTYPE my_CreateComputeShader(ID3D11Device *d, const void *b, SIZE_T n, ID3D11ClassLinkage *l, ID3D11ComputeShader **o)
{
    HRESULT hr = real_CreateComputeShader(d, b, n, l, o);
    u64 id = 0;
    if (FAILED(hr) || !o || !*o || n < 20) return hr;
    memcpy(&id, (const char *)b + 4, 8);
    if (id == SKIN_LIGHT || id == PLAIN_LIGHT) {
        ID3D11ComputeShader_AddRef(*o);
        if (id == SKIN_LIGHT) skin_light = *o; else plain_light = *o;
    }
    return hr;
}
static void (STDMETHODCALLTYPE *real_CSSetShader)(ID3D11DeviceContext *c, ID3D11ComputeShader *s, ID3D11ClassInstance *const *i, UINT n);
static void STDMETHODCALLTYPE my_CSSetShader(ID3D11DeviceContext *c, ID3D11ComputeShader *s, ID3D11ClassInstance *const *i, UINT n)
{
    static volatile LONG said;
    if (s && s == skin_light && plain_light) {
        s = plain_light;
        if (!said && !InterlockedExchange(&said, 1)) line("ending fix: the skin lighting shader is replaced");
    }
    real_CSSetShader(c, s, i, n);
}
static int cfg_ending;
static void hook_lighting(ID3D11Device *d)
{
    ID3D11DeviceContext *c;
    ID3D11Device_GetImmediateContext(d, &c);
    HOOK(ID3D11DeviceVtbl, d, CreateComputeShader);
    HOOK(ID3D11DeviceContextVtbl, c, CSSetShader);
    ID3D11DeviceContext_Release(c);
    line("ending fix: on");
}

static PFN_D3D11_CREATE_DEVICE real_create;
static HRESULT WINAPI my_create(IDXGIAdapter *a, D3D_DRIVER_TYPE t, HMODULE m, UINT f, const D3D_FEATURE_LEVEL *l, UINT n, UINT v, ID3D11Device **d, D3D_FEATURE_LEVEL *g, ID3D11DeviceContext **c)
{
    static volatile LONG limited;
    HRESULT hr;
    if (!InterlockedExchange(&limited, 1)) limit_blocks((char *)GetModuleHandleA("d3d11.dll"), cfg_block_mb);
    hr = real_create(a, t, m, f, l, n, v, d, g, c);
    if (SUCCEEDED(hr) && d && *d) {
        if (cfg_ending) hook_lighting(*d);
        InterlockedExchange(&device_made, 1);
    }
    return hr;
}

static int known_game; /* GameAssembly.dll is the build this was made for */
static DWORD WINAPI helper(void *unused)
{
    HMODULE unity = GetModuleHandleA("UnityPlayer.dll");
    (void)unused;
    if (!hook_import(unity ? unity : GetModuleHandleA(NULL), "d3d11.dll", "D3D11CreateDevice", (void *)my_create, (void **)&real_create)) line("Direct3D: not hooked, video memory blocks stay as they are");
    for (int i = 0; i < 6000 && !(device_made && GetModuleHandleA("GameAssembly.dll")); i++) Sleep(50);
    if (device_made && known_game) hook_game(); /* uses fixed places in the game's code */
    return 0;
}

/* a switch in PlayroomsFix.ini: 1, true, yes or on; 0, false, no or off; anything else counts as the default */
static int is_on(const char *key, int otherwise, const char *ini)
{
    static const char *const yes[] = {"1", "true", "yes", "on"}, *const no[] = {"0", "false", "no", "off"};
    char v[32];
    GetPrivateProfileStringA("Fix", key, "", v, sizeof(v), ini);
    v[strcspn(v, " \t;")] = 0;
    for (int i = 0; i < 4; i++) { if (!_stricmp(v, yes[i])) return 1; if (!_stricmp(v, no[i])) return 0; }
    return otherwise;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void *unused)
{
    (void)self; (void)unused;
    if (reason == DLL_PROCESS_ATTACH) {
        char path[MAX_PATH + 32], exe[MAX_PATH];
        int want[FILES], removing, force;
        HMODULE dll;
        HANDLE thread;
        GetModuleFileNameA(NULL, folder, sizeof(folder));
        lstrcpynA(exe, strrchr(folder, '\\') ? strrchr(folder, '\\') + 1 : folder, sizeof(exe));
        if (strrchr(folder, '\\')) strrchr(folder, '\\')[1] = 0;
        GetSystemDirectoryA(path, MAX_PATH);
        strcat(path, "\\winhttp.dll");
        if (!(dll = LoadLibraryA(path))) return FALSE;
        for (int i = 0; i < EXPORTS; i++) real[i] = (void *)GetProcAddress(dll, names[i]);
        if (_stricmp(exe, "Playrooms.exe")) return TRUE; /* only pass calls through in any other program */
        InitializeCriticalSection(&log_lock);
        snprintf(path, sizeof(path), "%sPlayroomsFix.log", folder);
        DeleteFileA(path); /* this plugin's own log of the last start */
        snprintf(path, sizeof(path), "%sPlayroomsFix.ini", folder);
        removing = is_on("RemovePatches", 0, path);
        force = is_on("ForcePluginOnIncompatibleVersionWarningThisMayCauseCorruption", 0, path);
        cfg_ending = is_on("EndingFix", 1, path);
        line("PlayroomsFix 2 (test version) for game version 1.0.9%s%s", removing ? ": RemovePatches" : "", force ? ": forced on other versions too" : "");
        for (int i = 0; i < FILES; i++) want[i] = !removing && (!strcmp(files[i].key, "always") || is_on(files[i].key, 1, path));
        cfg_block_mb = GetPrivateProfileIntA("Fix", "MaxBlockMB", 64, path);
        if (patch_files(want, force || removing, removing)) crash_helper(!removing);
        for (int i = 0; i < FILES; i++) if (is_code(i)) {
            HANDLE f = open_file(i, GENERIC_READ);
            if (f != INVALID_HANDLE_VALUE) { known_game = known_build(f); CloseHandle(f); }
        }
        if (!removing && (thread = CreateThread(NULL, 0, helper, NULL, 0, NULL))) CloseHandle(thread);
    }
    return TRUE;
}
