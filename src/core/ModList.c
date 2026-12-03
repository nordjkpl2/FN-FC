/*
 * Friday Night Funkin' C Engine (c) 2026 nordjkpl
 * ModList.c - lista de mods, ordem (modsList.txt), ativos e runsGlobally.
 */

#include "core/ModList.h"
#include "core/ModPath.h"
#include "GameData.h"
#include "raylib.h"
#include "yyjson.h"
#include <stdio.h>
#include <string.h>

#define LIST_FILE "assets/mods/modsList.txt"
#define DIRECT_NAME "(direto)"

typedef struct {
    char name[MOD_NAME_MAX];
    char root[256];
    bool global;
} ModInfo;

static ModInfo mods[MOD_LIST_MAX];
static int modCount;
static bool scanned;

static void Add(const char* name, const char* root)
{
    if (modCount >= MOD_LIST_MAX || strlen(name) >= MOD_NAME_MAX || strlen(root) >= sizeof(mods[0].root))
        return;
    ModInfo* m = &mods[modCount++];
    strcpy(m->name, name);
    strcpy(m->root, root);
    char path[300];
    snprintf(path, sizeof(path), "%s/pack.json", root);
    yyjson_doc* d = FileExists(path) ? yyjson_read_file(path, YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS, NULL, NULL) : NULL;
    m->global = d != NULL && yyjson_get_bool(yyjson_obj_get(yyjson_doc_get_root(d), "runsGlobally"));
    yyjson_doc_free(d);
}

static int DisabledIndex(const char* name)
{
    for (int i = 0; i < gameDisabledModCount; i++)
        if (strcmp(gameDisabledMods[i], name) == 0)
            return i;
    return -1;
}

static void SetDisabled(const char* name, bool off)
{
    const int i = DisabledIndex(name);
    if (off && i < 0 && gameDisabledModCount < MOD_DISABLED_MAX) {
        snprintf(gameDisabledMods[gameDisabledModCount++], MOD_NAME_MAX, "%s", name);
    } else if (!off && i >= 0) {
        memmove(gameDisabledMods[i], gameDisabledMods[i + 1], (size_t)(gameDisabledModCount - i - 1) * MOD_NAME_MAX);
        gameDisabledModCount--;
    }
}

/* modsList.txt: quem esta listado vai para frente na ordem do arquivo; o resto segue a ordem da pasta. */
static void ApplyListFile(void)
{
    if (!FileExists(LIST_FILE))
        return;
    char* text = LoadFileText(LIST_FILE);
    if (text == NULL)
        return;
    int placed = 0;
    for (char* line = strtok(text, "\r\n"); line != NULL; line = strtok(NULL, "\r\n")) {
        char* bar = strrchr(line, '|');
        const bool on = bar == NULL || bar[1] != '0';
        if (bar != NULL) *bar = '\0';
        for (int i = placed; i < modCount; i++) {
            if (strcmp(mods[i].name, line) != 0) continue;
            const ModInfo tmp = mods[i];
            memmove(&mods[placed + 1], &mods[placed], (size_t)(i - placed) * sizeof(ModInfo));
            mods[placed++] = tmp;
            SetDisabled(tmp.name, !on);
            break;
        }
    }
    UnloadFileText(text);
}

static void WriteListFile(void)
{
    FILE* f = fopen(LIST_FILE, "wb");
    if (f == NULL)
        return;
    for (int i = 0; i < modCount; i++)
        fprintf(f, "%s|%d\n", mods[i].name, DisabledIndex(mods[i].name) < 0);
    fclose(f);
}

void ModList_Rescan(void)
{
    modCount = 0;
    scanned = true;
    if (!DirectoryExists("assets/mods"))
        return;

    if (DirectoryExists("assets/mods/images") || DirectoryExists("assets/mods/characters") ||
        DirectoryExists("assets/mods/songs") || DirectoryExists("assets/mods/weeks"))
        Add(DIRECT_NAME, "assets/mods");

    FilePathList list = LoadDirectoryFiles("assets/mods");
    for (unsigned int i = 0; i < list.count; i++) {
        const char* p = list.paths[i];
        if (!DirectoryExists(p))
            continue;
        const char* b = ModList_NameOfRoot(p);
        if (b[0] == '\0' || ModPath_IsLayoutFolder(b))
            continue;
        char root[256];
        snprintf(root, sizeof(root), "assets/mods/%s", b);
        Add(b, root);
    }
    UnloadDirectoryFiles(list);
    ApplyListFile();
}

static void EnsureScanned(void)
{
    if (!scanned)
        ModList_Rescan();
}

int ModList_Count(void)
{
    EnsureScanned();
    return modCount;
}

static bool Valid(int index)
{
    EnsureScanned();
    return index >= 0 && index < modCount;
}

const char* ModList_Root(int index) { return Valid(index) ? mods[index].root : ""; }
const char* ModList_Name(int index) { return Valid(index) ? mods[index].name : ""; }
bool ModList_Enabled(int index) { return Valid(index) && DisabledIndex(mods[index].name) < 0; }
bool ModList_Global(int index) { return Valid(index) && mods[index].global; }

void ModList_SetEnabled(int index, bool enabled)
{
    if (!Valid(index))
        return;
    SetDisabled(mods[index].name, !enabled);
    WriteListFile();
}

void ModList_Move(int from, int to)
{
    if (!Valid(from) || !Valid(to) || from == to)
        return;
    const ModInfo tmp = mods[from];
    if (from < to) memmove(&mods[from], &mods[from + 1], (size_t)(to - from) * sizeof(ModInfo));
    else           memmove(&mods[to + 1], &mods[to], (size_t)(from - to) * sizeof(ModInfo));
    mods[to] = tmp;
    WriteListFile();
}

const char* ModList_NameOfRoot(const char* root)
{
    if (root == NULL)
        return "";
    size_t n = strlen(root);
    while (n > 0 && (root[n - 1] == '/' || root[n - 1] == '\\'))
        n--;
    if (n == 11 && memcmp(root, "assets/mods", 11) == 0)
        return DIRECT_NAME;
    const char* b = root;
    for (const char* p = root; *p; p++)
        if (*p == '/' || *p == '\\') b = p + 1;
    return b;
}

bool ModList_RootEnabled(const char* root)
{
    EnsureScanned();
    return DisabledIndex(ModList_NameOfRoot(root)) < 0;
}


static bool Exists(const char* root, const char* fmt, const char* name)
{
    char rel[300];
    char full[600];
    snprintf(rel, sizeof(rel), fmt, name);
    return ModPath_FindIn(root, rel, full, sizeof(full));
}

bool ModList_FindCharacterRoot(const char* name, char* out, size_t capacity)
{
    if (out == NULL || capacity == 0u)
        return false;
    out[0] = '\0';
    if (name == NULL || name[0] == '\0')
        return false;

    EnsureScanned();
    for (int i = 0; i < modCount; i++) {
        if (DisabledIndex(mods[i].name) >= 0)
            continue;
        const char* root = mods[i].root;
        if (Exists(root, "images/characters/%s.animset", name) ||
            Exists(root, "images/characters/%s.xml", name) ||
            Exists(root, "characters/%s.json", name)) {
            if (strlen(root) >= capacity)
                return false;
            strcpy(out, root);
            return true;
        }
    }
    return false;
}

bool ModList_FindGlobal(const char* skipRoot, const char* relative, char* out, size_t capacity)
{
    EnsureScanned();
    for (int i = 0; i < modCount; i++) {
        if (!mods[i].global || DisabledIndex(mods[i].name) >= 0)
            continue;
        if (skipRoot != NULL && strcmp(mods[i].root, skipRoot) == 0)
            continue;
        if (ModPath_FindIn(mods[i].root, relative, out, capacity))
            return true;
    }
    return false;
}
