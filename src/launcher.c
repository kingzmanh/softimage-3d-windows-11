/* "Softimage 3D.exe" - starts Softimage|3D 3.7 on Windows 11 the way the XP
 * machine did (SISOFT.BAT + SETENV.BAT + the FLEXlm service), with no visible
 * helper windows:
 *  - C:\SOFT3D_3.7 must exist (all of Softimage's own files use that path);
 *    if it is missing, a junction to this folder is made.
 *  - the licence file is the original one; only its SERVER line names this PC.
 *  - the licence server (lmgrd -app) runs hidden while Softimage runs.
 *  - soft.exe is a console program; its console (Softimage's messages) starts minimised. */
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SI "C:\\SOFT3D_3.7"

static void fail(const char *msg) {
    MessageBoxA(0, msg, "Softimage 3D", MB_ICONERROR);
    ExitProcess(1);
}

static DWORD find_proc(const char *exe) {
    DWORD pid = 0;
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 e; e.dwSize = sizeof e;
    if (Process32First(s, &e)) do {
        if (!_stricmp(e.szExeFile, exe)) { pid = e.th32ProcessID; break; }
    } while (Process32Next(s, &e));
    CloseHandle(s);
    return pid;
}
static void kill_proc(const char *exe) {
    DWORD pid;
    while ((pid = find_proc(exe))) {
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, 0, pid);
        if (!h) break;
        TerminateProcess(h, 0); WaitForSingleObject(h, 3000); CloseHandle(h);
    }
}

static BOOL run(char *cmd, DWORD flags, WORD show, PROCESS_INFORMATION *pi) {
    STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = show;
    return CreateProcessA(0, cmd, 0, 0, FALSE, flags, 0, 0, &si, pi);
}

static void setenv2(const char *k, const char *v) { SetEnvironmentVariableA(k, v); }

/* --icon-from <soft.exe> <out.exe>: write a copy of this launcher to <out.exe> whose icon
 * is the one in the user's own soft.exe (run once by setup; no Softimage art ships with us). */
#pragma pack(push, 2)
typedef struct { BYTE w, h, colors, res; WORD planes, bits; DWORD bytes; WORD id; } GRPENTRY;
typedef struct { WORD res, type, count; GRPENTRY e[1]; } GRPDIR;
#pragma pack(pop)

static HMODULE g_src; static LPSTR g_group;
static BOOL CALLBACK first_group(HMODULE m, LPCSTR type, LPSTR name, LONG_PTR p) {
    (void)m; (void)type; (void)p;
    g_group = IS_INTRESOURCE(name) ? name : _strdup(name);
    return FALSE;                                        /* first icon group = the program's icon */
}
static int icon_from(const char *soft, const char *out) {
    char me[MAX_PATH]; GetModuleFileNameA(0, me, MAX_PATH);
    if (!CopyFileA(me, out, FALSE)) return 2;
    g_src = LoadLibraryExA(soft, 0, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!g_src) return 3;
    EnumResourceNamesA(g_src, (LPCSTR)RT_GROUP_ICON, first_group, 0);
    HRSRC hg = g_group ? FindResourceA(g_src, g_group, (LPCSTR)RT_GROUP_ICON) : 0;
    if (!hg) return 4;
    GRPDIR *gd = (GRPDIR *)LockResource(LoadResource(g_src, hg));
    DWORD gsz = SizeofResource(g_src, hg);
    /* the launcher's only resources are its icon: start the copy with none */
    HANDLE upd = BeginUpdateResourceA(out, TRUE);
    if (!upd) return 5;
    /* add soft.exe's icon images and its group as icon group 1 */
    WORD lang = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
    for (int i = 0; i < gd->count; i++) {
        HRSRC hi = FindResourceA(g_src, MAKEINTRESOURCEA(gd->e[i].id), (LPCSTR)RT_ICON);
        if (!hi) continue;
        UpdateResourceA(upd, (LPCSTR)RT_ICON, MAKEINTRESOURCEA(gd->e[i].id), lang,
                        LockResource(LoadResource(g_src, hi)), SizeofResource(g_src, hi));
    }
    UpdateResourceA(upd, (LPCSTR)RT_GROUP_ICON, MAKEINTRESOURCEA(1), lang, gd, gsz);
    return EndUpdateResourceA(upd, FALSE) ? 0 : 1000 + (int)GetLastError();
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR args, int show) {
    (void)hi; (void)hp; (void)show;
    if (__argc == 4 && !strcmp(__argv[1], "--icon-from"))
        return icon_from(__argv[2], __argv[3]);
    char me[MAX_PATH], dir[MAX_PATH], cmd[4096], buf[4096];
    GetModuleFileNameA(0, me, MAX_PATH);
    strcpy(dir, me); *strrchr(dir, '\\') = 0;

    /* 1. C:\SOFT3D_3.7 */
    if (GetFileAttributesA(SI "\\3D\\bin\\soft.exe") == INVALID_FILE_ATTRIBUTES) {
        if (GetFileAttributesA(SI) != INVALID_FILE_ATTRIBUTES)
            fail("C:\\SOFT3D_3.7 exists but has no Softimage in it.");
        PROCESS_INFORMATION pi;
        snprintf(cmd, sizeof cmd, "cmd.exe /c mklink /J " SI " \"%s\"", dir);
        if (!run(cmd, CREATE_NO_WINDOW, SW_HIDE, &pi)) fail("Could not run mklink.");
        WaitForSingleObject(pi.hProcess, 10000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        if (GetFileAttributesA(SI "\\3D\\bin\\soft.exe") == INVALID_FILE_ATTRIBUTES)
            fail("Could not link C:\\SOFT3D_3.7 to this folder.");
    }

    /* 2. environment (SETENV.BAT); home = SI\home instead of C:\users\<name> */
    CreateDirectoryA(SI "\\home", 0);
    if (GetFileAttributesA(SI "\\home\\DatabaseDir.rsrc") == INVALID_FILE_ATTRIBUTES)
        CopyFileA(SI "\\3D\\bin\\DatabaseDir.rsrc", SI "\\home\\DatabaseDir.rsrc", TRUE);
    char tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp);
    size_t tl = strlen(tmp); if (tl && tmp[tl - 1] == '\\') tmp[tl - 1] = 0;
    setenv2("SI_LOCATION", SI);
    setenv2("EFFECTS_EDITOR", "notepad");
    setenv2("HOME", SI "\\home");
    setenv2("SI_DBDIR", SI "\\home");
    setenv2("PARTICLE_TMPDIR", tmp);
    GetEnvironmentVariableA("Path", buf, sizeof buf);
    snprintf(cmd, sizeof cmd, SI "\\3D\\bin;" SI "\\flexlm\\bin;" SI "\\3D\\custom\\bin;" SI "\\3D\\chnlDriver\\bin;"
             SI "\\mental_ray\\bin;" SI "\\3D\\dso;" SI "\\3D\\gifts\\bin;%s", buf);
    setenv2("Path", cmd);
    setenv2("SI_CHNLDRIVER", SI "\\3d\\chnlDriver\\bin");
    setenv2("SI_CUSTOM_ACTOR", SI "\\3D\\custom\\actor");
    setenv2("SI_CUSTOM_MATTER", SI "\\3D\\custom\\matter");
    setenv2("SI_CUSTOM_MODEL", SI "\\3D\\custom\\model");
    setenv2("SI_CUSTOM_MOTION", SI "\\3D\\custom\\motion");
    setenv2("SI_CUSTOM_TOOLS", SI "\\3D\\custom\\tools");
    setenv2("SI_CUSTOM_REFINE_MAX_OPT", "5");
    setenv2("SI_CUSTOM_REFINE_PATH", tmp);
    setenv2("SI_FONTS", SI "\\3D\\fonts");
    setenv2("SI_IMAGE_PATH", SI "\\3D\\dso\\sil");
    setenv2("SI_MAX_NB_POL", "60000");
    setenv2("SI_MI_PREVIEW", SI "\\mental_ray\\bin\\mi_preview.dll");
    setenv2("SI_MI_TRACER", SI "\\mental_ray\\bin\\ray.exe");
    setenv2("SI_PAINTERLY_FX", SI "\\3D\\Pfx");

    /* 3. licence file for this PC: the original file, SERVER line = this computer */
    const char *lic = SI "\\flexlm\\licenses\\license_run.dat";
    FILE *in = fopen(SI "\\flexlm\\licenses\\license.dat", "rb");
    if (!in) fail("Missing C:\\SOFT3D_3.7\\flexlm\\licenses\\license.dat");
    FILE *out = fopen(lic, "wb");
    if (!out) fail("Cannot write the licence file in C:\\SOFT3D_3.7\\flexlm\\licenses.");
    char pc[MAX_COMPUTERNAME_LENGTH + 1]; DWORD pcl = sizeof pc; GetComputerNameA(pc, &pcl);
    int first = 1;
    while (fgets(buf, sizeof buf, in)) {
        if (first && !_strnicmp(buf, "SERVER ", 7)) {
            char *rest = strchr(buf + 7, ' ');          /* keep host id and port */
            fprintf(out, "SERVER %s%s", pc, rest ? rest : "\r\n");
        } else fputs(buf, out);
        first = 0;
    }
    fclose(in); fclose(out);
    setenv2("LM_LICENSE_FILE", lic);

    /* 4. licence server */
    int started_lm = 0;
    if (!find_proc("lmgrd.exe")) {
        PROCESS_INFORMATION pi;
        snprintf(cmd, sizeof cmd, "\"" SI "\\flexlm\\bin\\lmgrd.exe\" -app -c \"%s\" -l \"" SI "\\home\\lmgrd.log\"", lic);
        if (!run(cmd, CREATE_NO_WINDOW, SW_HIDE, &pi)) fail("Could not start the licence server (lmgrd.exe).");
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        started_lm = 1;
        for (int i = 0; i < 50 && !find_proc("lmsoft.exe"); i++) Sleep(200);   /* vendor daemon up */
        Sleep(500);
    }

    /* 5. Softimage */
    PROCESS_INFORMATION pi;
    snprintf(cmd, sizeof cmd, "\"" SI "\\3D\\bin\\soft.exe\" %s", args ? args : "");
    SetCurrentDirectoryA(SI "\\home");
    if (!run(cmd, CREATE_NEW_CONSOLE, SW_SHOWMINNOACTIVE, &pi)) fail("Could not start soft.exe.");
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);

    /* 6. stop the licence server if we started it and no other Softimage program runs */
    if (started_lm && !find_proc("soft.exe")) {
        kill_proc("lmsoft.exe");
        kill_proc("lmgrd.exe");
    }
    return 0;
}
