// The character maker app: the characters made so far, and the SDK's character editor (r36_character.h) to make and
// change them. Each one is a JSON file that games load with R36LoadCharacter. They are kept in $R36_CHARACTERS, or else
// in /storage/r36/characters on the console and in saves/ on the laptop. `r36 characters` opens this app on a game's own
// characters or on one file ($R36_CHARACTER), and `r36 characters pull` brings the console's into a game. It also works with
// a mouse, and opens character files dropped on its window.
#include "r36.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CHARACTERS 100
#define COLS 4
#define ROWS 2

typedef struct Entry {
    R36Character character;
    char path[512];
} Entry;

bool R36InternalSaveText(const char *path, const char *text);   // the SDK's own writer (sdk/src/r36_internal.h)

static const Color BG = {24, 26, 40, 255}, CARD = {44, 48, 72, 255}, CARD_SEL = {70, 78, 114, 255},
                   INK = {236, 238, 245, 255}, DIM = {150, 156, 180, 255};

static Entry entries[MAX_CHARACTERS];
static int count;
static int selected;             // 0: "New", then the characters
static char folder[400];
static R36Character edited;      // in the editor
static int editing = -1;         // which entry (count: a new one), -1: none
static bool askDelete;
static char message[160];
static float messageTime;

static int FirstRow(void) { return selected / COLS >= ROWS ? selected / COLS - ROWS + 1 : 0; }

static void Say(const char *text) {
    snprintf(message, sizeof message, "%s", text);
    messageTime = 4;
}

static int ByName(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    int order = strcasecmp(x->character.name, y->character.name);
    return order ? order : strcmp(x->path, y->path);
}

static void Load(const char *select) {   // select: the path of the one to highlight, or NULL
    count = 0;
    if (DirectoryExists(folder)) {
        FilePathList files = LoadDirectoryFilesEx(folder, ".json", false);
        for (unsigned i = 0; i < files.count && count < MAX_CHARACTERS; i++) {
            if (strcmp(GetFileName(files.paths[i]), "animations.json") == 0) continue;   // the game's own moves
            Entry *e = &entries[count];
            if (!R36LoadCharacter(&e->character, files.paths[i])) continue;
            snprintf(e->path, sizeof e->path, "%s", files.paths[i]);
            count++;
        }
        UnloadDirectoryFiles(files);
    }
    qsort(entries, (size_t)count, sizeof entries[0], ByName);
    if (selected > count) selected = count;
    for (int i = 0; select && i < count; i++)
        if (strcmp(entries[i].path, select) == 0) selected = i + 1;
}

// "Captain Ana" -> <folder>/captain_ana.json, or captain_ana_2.json if that is taken.
static void NewPath(const char *name, char *out, size_t size) {
    char id[40];
    int n = 0;
    for (const char *p = name; *p && n < (int)sizeof id - 1; p++) {
        char c = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
        bool good = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (good) id[n++] = c;
        else if (n > 0 && id[n - 1] != '_') id[n++] = '_';
    }
    while (n > 0 && id[n - 1] == '_') n--;
    id[n] = 0;
    if (!n) snprintf(id, sizeof id, "hero");
    snprintf(out, size, "%s/%s.json", folder, id);
    for (int i = 2; FileExists(out); i++) snprintf(out, size, "%s/%s_%d.json", folder, id, i);
}

static void OpenFile(const char *path);

static void Init(void) {
#if !defined(__EMSCRIPTEN__)
    if (R36GetPlatform() == R36_PLATFORM_CONSOLE) setenv("R36_COLORS", "/storage/r36/colors.txt", 0);   // (updates replace this app's folder)
#endif
    const char *file = getenv("R36_CHARACTER");
    if (file && *file) {
        OpenFile(file);
        return;
    }
    const char *dir = getenv("R36_CHARACTERS");
    snprintf(folder, sizeof folder, "%s", dir && *dir ? dir : R36GetPlatform() == R36_PLATFORM_CONSOLE ? "/storage/r36/characters" : "saves");
    if (FileExists(TextFormat("%s/animations.json", folder))) R36LoadAnimations(TextFormat("%s/animations.json", folder));
    if (FileExists(TextFormat("%s/parts.txt", folder))) R36LoadParts(TextFormat("%s/parts.txt", folder));   // the game's own
    Load(NULL);
}

static void Edit(int entry) {
    editing = entry;
    edited = entry < count ? entries[entry].character : R36NewCharacter();
    R36CharacterEditorOpen(&edited, 0);
}

// One character file: its folder's characters are shown, and that one is opened.
static void OpenFile(const char *path) {
    snprintf(folder, sizeof folder, "%s", GetDirectoryPath(path));
    if (FileExists(TextFormat("%s/animations.json", folder))) R36LoadAnimations(TextFormat("%s/animations.json", folder));
    if (FileExists(TextFormat("%s/parts.txt", folder))) R36LoadParts(TextFormat("%s/parts.txt", folder));   // the game's own
    char wanted[512];
    snprintf(wanted, sizeof wanted, "%s/%s", folder, GetFileName(path));
    selected = 0;
    Load(wanted);
    if (selected > 0) Edit(selected - 1);
    else Say(TextFormat("%s is not a character this can change", GetFileName(path)));
}

static Rectangle Card(int i) {
    return (Rectangle){40 + (i % COLS) * 240.0f, 104 + (i / COLS - FirstRow()) * 284.0f, 224, 268};
}

static void Update(float dt) {
    messageTime -= dt;
    R36EditorState state = R36CharacterEditorResult();
    if (state == R36_EDITOR_DONE) {
        char path[512];
        if (editing < count) snprintf(path, sizeof path, "%s", entries[editing].path);
        else NewPath(edited.name, path, sizeof path);
        char *json = R36CharacterToJson(&edited);   // (a file of the studio's own, in any folder: not a game's save)
        bool ok = json && R36InternalSaveText(path, json);
        free(json);
        Say(ok ? TextFormat("%s is saved", edited.name) : "It could not be saved: is the card full?");
        Load(path);
    }
    if (state == R36_EDITOR_OPEN) return;
    editing = -1;

    if (askDelete) {
        if (R36ButtonPressed(R36_Y)) {
            Say(remove(entries[selected - 1].path) == 0 ? "Deleted" : "It could not be deleted");
            Load(NULL);
            askDelete = false;
        } else if (R36ButtonPressed(R36_B) || R36ButtonPressed(R36_A)) {
            askDelete = false;
        }
        return;
    }
    if (IsFileDropped()) {
        FilePathList files = LoadDroppedFiles();
        char path[512] = "";
        if (files.count > 0) snprintf(path, sizeof path, "%s", files.paths[0]);
        UnloadDroppedFiles(files);
        if (path[0]) OpenFile(path);
        return;
    }
    int total = count + 1, before = selected;
    bool open = false;   // the first click chooses, the next one opens
    float wheel = R36GetMouse().wheel;
    if (wheel < 0 && selected / COLS < (total - 1) / COLS) selected = selected + COLS < total ? selected + COLS : total - 1;
    if (wheel > 0 && selected >= COLS) selected -= COLS;
    for (int i = FirstRow() * COLS, end = i + ROWS * COLS; i < total && i < end; i++)
        if (R36MouseClicked(Card(i))) {
            open = i == selected;
            selected = i;
            break;
        }
    if (R36ButtonPressed(R36_LEFT) && selected > 0) selected--;
    if (R36ButtonPressed(R36_RIGHT) && selected < total - 1) selected++;
    if (R36ButtonPressed(R36_UP) && selected >= COLS) selected -= COLS;
    if (R36ButtonPressed(R36_DOWN) && selected / COLS < (total - 1) / COLS) selected = selected + COLS < total ? selected + COLS : total - 1;
    if (selected != before) R36PlaySfx(R36_SFX_BLIP);
    if (open || R36ButtonPressed(R36_A) || R36ButtonPressed(R36_START)) {
        if (selected == 0 && count == MAX_CHARACTERS) Say("There is no room for more: delete one first");
        else Edit(selected == 0 ? count : selected - 1);
    }
    if (R36ButtonPressed(R36_Y) && selected > 0) askDelete = true;
    if (R36ButtonPressed(R36_B)) R36Quit();
}

static void Centered(const char *text, float x, float y, int size, int width, Color color) {
    size = R36FitText(text, size, width);
    DrawText(text, (int)(x - MeasureText(text, size) / 2.0f), (int)y, size, color);
}

static void Draw(void) {
    ClearBackground(BG);
    if (R36CharacterEditorIsOpen()) return;   // it covers the screen
    DrawText("My characters", 40, 36, 32, INK);
    int firstRow = FirstRow();
    for (int i = firstRow * COLS; i <= count && i < (firstRow + ROWS) * COLS; i++) {
        Rectangle r = Card(i);
        bool sel = i == selected;
        DrawRectangleRounded(r, 0.08f, 6, sel || (!askDelete && R36MouseOver(r)) ? CARD_SEL : CARD);
        if (sel) DrawRectangleRoundedLinesEx(r, 0.08f, 6, 4, GOLD);
        float cx = r.x + r.width / 2;
        if (i == 0) {
            DrawRectangleRounded((Rectangle){cx - 8, r.y + 72, 16, 96}, 0.5f, 4, INK);
            DrawRectangleRounded((Rectangle){cx - 48, r.y + 112, 96, 16}, 0.5f, 4, INK);
            Centered("New", cx, r.y + 224, 16, 200, INK);
            continue;
        }
        const R36Character *c = &entries[i - 1].character;
        DrawEllipse((int)cx, (int)r.y + 196, 44, 9, Fade(BLACK, 0.35f));
        R36DrawCharacter(c, sel ? "run" : "idle", (float)GetTime() + i * 0.13f, cx, r.y + 196, c->parts[R36_SLOT_MOUNT] ? 3 : 4, false);
        Centered(c->name, cx, r.y + 224, 16, 200, INK);
    }
    if (messageTime > 0) DrawText(message, 40, 676, R36FitText(message, 16, 940), GOLD);
    DrawRectangle(0, R36_SCREEN_HEIGHT - 64, R36_SCREEN_WIDTH, 64, Fade(BLACK, 0.35f));
    R36DrawHint(selected ? "{DPAD} choose  {A} change  {Y} delete  {B} back to the menu" : "{DPAD} choose  {A} new character  {B} back to the menu",
                32, R36_SCREEN_HEIGHT - 40, 16, INK);
    if (askDelete) {
        DrawRectangle(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, Fade(BLACK, 0.6f));
        Rectangle box = {212, 284, 600, 200};
        DrawRectangleRounded(box, 0.08f, 6, CARD);
        Centered(TextFormat("Delete %s for ever?", entries[selected - 1].character.name), 512, 332, 24, 540, INK);
        const char *hint = "{Y} delete   {B} keep";
        R36DrawHint(hint, 512 - R36MeasureHint(hint, 16) / 2.0f, 416, 16, DIM);
    }
}

int main(void) { return R36Run((R36Game){.title = "Character Maker", .init = Init, .update = Update, .draw = Draw, .mouse = true}); }
