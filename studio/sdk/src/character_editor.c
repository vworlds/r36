// character_editor.c - the character editor (r36_character.h): a full-screen page over any game, driven by the buttons.
// The d-pad does the moving: left/right along the menu of categories, down into one (its colours, then its parts) and up
// back to the menu. Moving only moves the cursor: A puts the thing on, X takes the category's part off, B goes back to the
// menu, L1 turns the character round. It works like the on-screen keyboard: r36.c updates it before the game (which then sees no buttons) and draws it on top.
#include "character.h"

#include <stdio.h>
#include <string.h>

// The pages: skin, one per slot, and the name.
enum { PAGE_SKIN = R36_SLOT_COUNT, PAGE_NAME, PAGES };
static const int ORDER[PAGES] = {R36_SLOT_BODY, PAGE_SKIN, R36_SLOT_EYES, R36_SLOT_HAIR, R36_SLOT_BEARD, R36_SLOT_SHIRT, R36_SLOT_PANTS,
                                 R36_SLOT_ARMOR, R36_SLOT_HELMET, R36_SLOT_BACK, R36_SLOT_HAND, R36_SLOT_OTHER_HAND,
                                 R36_SLOT_MOUNT, PAGE_NAME};
static const char *const TITLES[PAGES] = {"Eyes", "Hair", "Beard", "Shirt", "Trousers", "Armour", "Helmet", "Cape",
                                          "Weapon", "Other hand", "Horse", "Body", "Skin", "Name"};
// What Y shows: every animation there is, the ones to try first at the start. (Those of a weapon come with the weapon.)
static const struct { const char *anim, *label; } MOVES[] = {
    {"idle", "Standing"}, {"walk", "Walking"}, {"run", "Running"}, {"attack", "Attack"}, {"skill", "Super attack"},
    {"hurt", "Hurt"}, {"stun", "Dizzy"}, {"death", "Defeated"}, {"attack_bow", NULL}, {"attack_magic", NULL}, {"skill_bow", NULL}, {"skill_magic", NULL}};
#define MOVE_COUNT ((int)(sizeof MOVES / sizeof MOVES[0]))

#define COLS 6
#define ROWS 4
#define CELL 88
#define STEP 96
#define GRID_X 424
#define GRID_Y 244
#define COLORS_Y 188   // the row of colours, above the parts
#define COLOR_STEP 58
#define TAB_STEP 41   // the menu of categories

static const Color BG = {24, 26, 40, 255}, PANEL = {36, 40, 60, 255}, CELL_BG = {58, 64, 92, 255}, INK = {236, 238, 245, 255},
                   DIM = {150, 156, 180, 255}, WORN = {60, 170, 90, 255};

enum { ON_MENU, ON_COLORS, ON_CELLS };

static struct {
    bool open;
    R36EditorState result;
    R36Character *target, edited;
    int flags, page;             // page: an index of ORDER
    int focus;                   // where the cursor is: ON_MENU...
    int cell, color;             // the cursor's cell and colour of the page
    int firstRow;
    int move;                    // the animation shown
    char moveLabel[32];
    bool turned;                 // the preview looks left
    float moveTime;
    int heldDir;
    float repeatIn;
    char typed[sizeof ((R36Character *)0)->name];
    bool typing;
    bool startArmed, selectArmed, comboSeen;   // as in keyboard.c: START+SELECT together is not "done"
} E;

static void Pretty(const char *name, char *out, size_t size) {   // "fire_sword" -> "Fire sword"
    snprintf(out, size, "%s", name);
    for (char *p = out; *p; p++) if (*p == '_') *p = ' ';
    if (out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 32);
}

static int Listed(int move) {   // its place in MOVES, or -1
    for (int i = 0; i < MOVE_COUNT; i++)
        if (strcmp(MOVES[i].anim, R36AnimationName(move)) == 0) return i;
    return -1;
}

static void NextMove(void) {   // MOVES in order, then the others (the studio's and the game's)
    int listed = Listed(E.move) + 1, next = -1;
    if (listed > 0) {
        while (listed < MOVE_COUNT && !MOVES[listed].label) listed++;
        if (listed < MOVE_COUNT) next = R36InternalClip(MOVES[listed].anim);
    }
    for (int i = listed > 0 ? 0 : E.move + 1; next < 0 && i < R36AnimationCount(); i++)
        if (Listed(i) < 0) next = i;
    E.move = next < 0 ? 0 : next;   // (0 is "idle")
    E.moveTime = 0;
    if (Listed(E.move) >= 0) snprintf(E.moveLabel, sizeof E.moveLabel, "%s", MOVES[Listed(E.move)].label);
    else Pretty(R36AnimationName(E.move), E.moveLabel, sizeof E.moveLabel);
}

static int Page(void) { return ORDER[E.page]; }

static bool PageShown(int page) {
    if ((E.flags & R36_EDITOR_NO_WEAPONS) && (page == R36_SLOT_HAND || page == R36_SLOT_OTHER_HAND)) return false;
    if ((E.flags & R36_EDITOR_NO_ARMOR) && (page == R36_SLOT_ARMOR || page == R36_SLOT_HELMET)) return false;
    if ((E.flags & R36_EDITOR_NO_MOUNT) && page == R36_SLOT_MOUNT) return false;
    if ((E.flags & R36_EDITOR_NO_NAME) && page == PAGE_NAME) return false;
    if ((E.flags & R36_EDITOR_NO_BODY) && page == R36_SLOT_BODY) return false;
    return true;
}

// Cells: the skin's colours; "nothing" and then the slot's parts; on the name's page, "type it" and "surprise me".
static int CellCount(void) {
    return Page() == PAGE_SKIN ? R36_CHAR_COLORS : Page() == PAGE_NAME ? 2 : R36PartCount(Page()) + 1;
}

static bool Same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

static int Cols(void) { return Page() == PAGE_NAME ? 1 : COLS; }

// The colours of the page's part (hair, beard, eyes) or the skin's, or NULL.
static const Color *PageColors(Color **current) {
    int p = Page();
    if (p == R36_SLOT_HAIR || p == R36_SLOT_BEARD) return *current = &E.edited.hair, R36_CHAR_HAIRS;
    if (p == R36_SLOT_EYES) return *current = &E.edited.eyes, R36_CHAR_EYES;
    if (p == PAGE_SKIN) return *current = &E.edited.skin, R36_CHAR_SKINS;
    return NULL;
}

static int ColorIndex(void) {   // of the page's current colour (0: one of the character's own)
    Color *current;
    const Color *list = PageColors(&current);
    for (int i = 0; list && i < R36_CHAR_COLORS; i++)
        if (Same(list[i], *current)) return i;
    return 0;
}

static void KeepCellInView(void) {
    int row = E.cell / Cols();
    if (row < E.firstRow) E.firstRow = row;
    if (row >= E.firstRow + ROWS) E.firstRow = row - ROWS + 1;
}

static bool HasColorRow(void) {   // the skin's colours are its cells
    Color *current;
    return Page() != PAGE_SKIN && PageColors(&current);
}

static int WornCell(void) {   // the cell of what it wears (0: nothing), or -1 on the name's page
    if (Page() == PAGE_NAME) return -1;
    if (Page() == PAGE_SKIN) return ColorIndex();
    const char *worn = R36Equipped(&E.edited, Page());
    for (int i = 0; worn && i < R36PartCount(Page()); i++)
        if (strcmp(R36PartName(Page(), i), worn) == 0) return i + 1;
    return 0;
}

static void GoToPage(int by) {
    do E.page = (E.page + by + PAGES) % PAGES;
    while (!PageShown(Page()));
    E.firstRow = 0;
    E.cell = WornCell() > 0 ? WornCell() : 0;   // on what it wears
    E.color = ColorIndex();
    KeepCellInView();
}

static void PutOn(void) {   // what the cursor is on
    if (E.focus == ON_COLORS) {
        Color *current;
        const Color *list = PageColors(&current);
        if (list) *current = list[E.color];
    } else if (Page() == PAGE_SKIN) E.edited.skin = R36_CHAR_SKINS[E.cell];
    else if (E.cell == 0) R36Unequip(&E.edited, Page());
    else R36EquipIn(&E.edited, Page(), R36PartName(Page(), E.cell - 1));
    R36PlaySfx(R36_SFX_COIN);
}

static void TakeOff(void) {   // the category's part (or back to the first skin), from anywhere in it
    if (Page() == PAGE_NAME) return;
    if (Page() == PAGE_SKIN) E.edited.skin = R36_CHAR_SKINS[0];
    else R36Unequip(&E.edited, Page());
    R36PlaySfxPitch(R36_SFX_BLIP, 0.7f);
}

static void Surprise(void) {   // only what the player may change
    R36Character r = R36RandomCharacter();
    for (int s = 0; s < R36_SLOT_COUNT; s++)
        if (PageShown(s)) E.edited.parts[s] = r.parts[s];
    E.edited.skin = r.skin;
    E.edited.hair = r.hair;
    E.edited.eyes = r.eyes;
}

static bool MoveCursor(int dir) {   // 0 up, 1 down, 2 left, 3 right; false: there is nothing that way
    if (E.focus == ON_MENU) {
        if (dir == 0) return false;
        if (dir == 1) E.focus = HasColorRow() ? ON_COLORS : ON_CELLS;
        else GoToPage(dir == 2 ? -1 : 1);
        return true;
    }
    if (E.focus == ON_COLORS) {
        if (dir < 2) {
            E.focus = dir == 0 ? ON_MENU : ON_CELLS;
            return true;
        }
        int to = E.color + (dir == 2 ? -1 : 1);
        if (to < 0 || to >= R36_CHAR_COLORS) return false;
        E.color = to;
        return true;
    }
    int cols = Cols(), n = CellCount(), to = E.cell + (dir == 0 ? -cols : dir == 1 ? cols : dir == 2 ? -1 : 1);
    if (dir == 0 && to < 0) {
        E.focus = HasColorRow() ? ON_COLORS : ON_MENU;
        return true;
    }
    if (dir >= 2 && cols == 1) return false;
    if (dir == 1 && to >= n && E.cell / cols < (n - 1) / cols) to = n - 1;   // the last row is shorter
    if (to < 0 || to >= n) return false;
    E.cell = to;
    KeepCellInView();
    return true;
}

static void Move(int dir) {
    if (MoveCursor(dir)) R36PlaySfxPitch(R36_SFX_BLIP, 1.2f);
}

static void Close(R36EditorState result) {
    if (result == R36_EDITOR_DONE && E.target) *E.target = E.edited;
    E.open = false;
    E.result = result;
    R36PlaySfx(result == R36_EDITOR_DONE ? R36_SFX_POWERUP : R36_SFX_BLIP);
}

bool R36InternalCharacterEditorUpdate(const bool *down, const bool *prev, Vector2 stick, float dt) {
    if (!E.open) return false;
#define PRESSED(b) (down[b] && !prev[b])
    E.moveTime += dt;
    const Clip *shown = R36InternalClipData(E.move);
    if (!shown->loop && E.moveTime > shown->seconds + 0.6f) E.moveTime = 0;   // again after a moment

    if (E.typing) {   // the keyboard was on top until now
        if (R36KeyboardIsOpen()) return true;
        if (R36KeyboardResult() == R36_KEYBOARD_DONE && E.typed[0]) snprintf(E.edited.name, sizeof E.edited.name, "%s", E.typed);
        E.typing = false;
        return true;
    }

    int dir = down[R36_UP] || stick.y < -0.6f ? 0 : down[R36_DOWN] || stick.y > 0.6f ? 1
            : down[R36_LEFT] || stick.x < -0.6f ? 2 : down[R36_RIGHT] || stick.x > 0.6f ? 3 : -1;
    if (dir != E.heldDir) {
        E.heldDir = dir;
        E.repeatIn = 0.35f;
        if (dir >= 0) Move(dir);
    } else if (dir >= 0 && (E.repeatIn -= dt) <= 0) {
        E.repeatIn = 0.1f;
        Move(dir);
    }
    if (PRESSED(R36_X)) TakeOff();
    if (PRESSED(R36_Y)) NextMove();
    if (PRESSED(R36_L1) || PRESSED(R36_R1)) {
        E.turned = !E.turned;
        R36PlaySfx(R36_SFX_BLIP);
    }
    if (PRESSED(R36_B) && E.focus != ON_MENU) {
        E.focus = ON_MENU;
        R36PlaySfxPitch(R36_SFX_BLIP, 0.9f);
    } else if (PRESSED(R36_A)) {
        if (E.focus == ON_MENU) Move(1);
        else if (Page() != PAGE_NAME) PutOn();
        else if (E.cell == 0) {
            snprintf(E.typed, sizeof E.typed, "%s", E.edited.name);
            R36KeyboardOpen(E.typed, sizeof E.typed, GRID_X + 80, 300, 0);
            E.typing = true;
        } else {
            Surprise();
            R36PlaySfx(R36_SFX_COIN);
        }
    }
    if (PRESSED(R36_START)) E.startArmed = true;
    if (PRESSED(R36_SELECT)) E.selectArmed = true;
    if (down[R36_START] && down[R36_SELECT]) E.comboSeen = true;
    if (E.startArmed && !down[R36_START]) {
        E.startArmed = false;
        if (!E.comboSeen) Close(R36_EDITOR_DONE);
    } else if (E.selectArmed && !down[R36_SELECT]) {
        E.selectArmed = false;
        if (!E.comboSeen) Close(R36_EDITOR_CANCELLED);
    }
    if (!down[R36_START] && !down[R36_SELECT]) E.comboSeen = false;
    return true;   // also the frame it closes
#undef PRESSED
}

// ---------------------------------------------------------------------------------------------------------- drawing

static void Frame(Rectangle r, bool selected) {
    DrawRectangleRounded(r, 0.16f, 6, selected ? (Color){84, 92, 132, 255} : CELL_BG);
    if (selected) DrawRectangleRoundedLinesEx(r, 0.16f, 6, 4, GOLD);
}

static void DrawWorn(Rectangle r) {   // the tick on what it wears now
    float x = r.x + r.width - 9, y = r.y + 9;
    DrawCircleV((Vector2){x, y}, 13, WORN);
    DrawLineEx((Vector2){x - 6, y}, (Vector2){x - 1, y + 5}, 4, WHITE);
    DrawLineEx((Vector2){x - 2, y + 5}, (Vector2){x + 6, y - 5}, 4, WHITE);
}

static void DrawNothing(float x, float y, float size, Color c) {   // a cross
    DrawLineEx((Vector2){x - size, y - size}, (Vector2){x + size, y + size}, 5, c);
    DrawLineEx((Vector2){x - size, y + size}, (Vector2){x + size, y - size}, 5, c);
}

static int WornPart(int slot) {   // the index of what it wears in the slot, or -1
    const char *worn = R36Equipped(&E.edited, slot);
    for (int i = 0; worn && i < R36PartCount(slot); i++)
        if (strcmp(R36PartName(slot, i), worn) == 0) return R36InternalPartIndex(slot, i);
    return -1;
}

static void DrawTabs(void) {   // what it wears on every page
    int shown = 0, i = 0;
    for (int p = 0; p < PAGES; p++) shown += PageShown(ORDER[p]);
    float x = GRID_X + (6 * STEP - 8 - shown * TAB_STEP) / 2.0f;
    for (int p = 0; p < PAGES; p++) {
        int page = ORDER[p];
        if (!PageShown(page)) continue;
        Rectangle r = {x + TAB_STEP * i++, 134, 38, 40};
        Frame(r, p == E.page && E.focus == ON_MENU);
        if (p == E.page && E.focus != ON_MENU) DrawRectangleRoundedLinesEx(r, 0.16f, 6, 3, DIM);   // the open one
        float cx = r.x + 19, cy = r.y + 20;
        if (page == PAGE_SKIN) DrawCircleV((Vector2){cx, cy}, 11, E.edited.skin.a ? E.edited.skin : R36_CHAR_SKINS[0]);
        else if (page == PAGE_NAME) DrawText("Ab", (int)cx - 15, (int)cy - 7, 16, INK);
        else if (WornPart(page) >= 0) R36InternalDrawPart(WornPart(page), cx, cy, 2, 30, &E.edited, WHITE);
        else DrawNothing(cx, cy, 6, (Color){90, 96, 124, 255});
    }
}

static void DrawPreview(void) {
    Rectangle r = {24, 24, 376, 664};
    DrawRectangleRounded(r, 0.04f, 6, PANEL);
    DrawText(E.edited.name, (int)(r.x + r.width / 2 - MeasureText(E.edited.name, R36FitText(E.edited.name, 24, 340)) / 2.0f),
             52, R36FitText(E.edited.name, 24, 340), INK);
    bool mounted = E.edited.parts[R36_SLOT_MOUNT] > 0;
    float x = r.x + r.width / 2, y = 540, scale = mounted ? 6 : 8;
    DrawEllipse((int)x, (int)y, mounted ? 130 : 84, 18, Fade(BLACK, 0.35f));
    R36Character shown = E.edited;
    if (Page() == R36_SLOT_HAIR) R36Unequip(&shown, R36_SLOT_HELMET);   // to see the hair being chosen
    R36DrawCharacter(&shown, R36AnimationName(E.move), E.moveTime, x, y, scale, E.turned);
    const char *label = E.moveLabel;
    DrawText(label, (int)(x - MeasureText(label, 16) / 2.0f), 590, 16, DIM);
    const char *hint = "{Y} move  {L1} turn";
    R36DrawHint(hint, x - R36MeasureHint(hint, 16) / 2.0f, 636, 16, INK);
}

static void DrawNamePage(void) {
    static const char *const LABELS[2] = {"Write a name", "Surprise me!"};
    for (int i = 0; i < 2; i++) {
        Rectangle r = {GRID_X, GRID_Y + i * 110.0f, 6 * STEP - 8, 94};
        bool here = E.focus == ON_CELLS && i == E.cell;
        Frame(r, here);
        DrawText(LABELS[i], (int)r.x + 32, (int)r.y + 35, 24, INK);
        if (here) R36DrawHint("{A}", r.x + r.width - 60, r.y + 39, 16, INK);
    }
    DrawText("A surprise changes all the clothes.", GRID_X + 4, GRID_Y + 226, 16, DIM);
}

static void DrawParts(void) {
    int n = CellCount();
    for (int i = E.firstRow * COLS; i < n && i < (E.firstRow + ROWS) * COLS; i++) {
        Rectangle r = {GRID_X + (float)(i % COLS) * STEP, GRID_Y + (float)(i / COLS - E.firstRow) * STEP, CELL, CELL};
        Frame(r, E.focus == ON_CELLS && i == E.cell);
        float cx = r.x + CELL / 2.0f, cy = r.y + CELL / 2.0f;
        if (Page() == PAGE_SKIN) DrawCircleV((Vector2){cx, cy}, 28, R36_CHAR_SKINS[i]);
        else if (i == 0) DrawNothing(cx, cy, 14, DIM);
        else R36InternalDrawPart(R36InternalPartIndex(Page(), i - 1), cx, cy, Page() == R36_SLOT_EYES ? 5 : 4, 72, &E.edited, WHITE);
        if (i == WornCell()) DrawWorn(r);
    }
    int rows = (n + COLS - 1) / COLS;
    if (rows > ROWS) {   // where the shown rows are
        float h = ROWS * STEP - 8;
        DrawRectangleRounded((Rectangle){GRID_X + COLS * STEP - 2, GRID_Y, 8, h}, 1, 4, PANEL);
        DrawRectangleRounded((Rectangle){GRID_X + COLS * STEP - 2, GRID_Y + h * E.firstRow / rows, 8, h * ROWS / rows}, 1, 4, DIM);
    }
    if (Page() != PAGE_SKIN) {   // the name of the part under the cursor, or of the one it wears
        char text[64] = "Nothing";
        int cell = E.focus == ON_CELLS ? E.cell : WornCell();
        if (cell > 0) Pretty(R36PartName(Page(), cell - 1), text, sizeof text);
        DrawText(text, GRID_X + 4, GRID_Y + ROWS * STEP + 12, 16, INK);
    }
    if (!HasColorRow()) return;
    Color *current;
    const Color *list = PageColors(&current);
    for (int i = 0; i < R36_CHAR_COLORS; i++) {
        Rectangle r = {GRID_X + (float)i * COLOR_STEP, COLORS_Y, 44, 44};
        DrawRectangleRounded(r, 0.3f, 6, list[i]);
        if (E.focus == ON_COLORS && i == E.color) DrawRectangleRoundedLinesEx(r, 0.3f, 6, 4, GOLD);
        if (i == ColorIndex()) DrawWorn(r);
    }
}

static void DrawEditor(void) {
    if (!E.open) return;
    DrawRectangle(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, BG);
    DrawPreview();
    const char *title = TITLES[Page()];
    float middle = GRID_X + (6 * STEP - 8) / 2.0f;
    DrawText(title, (int)(middle - MeasureText(title, 32) / 2.0f), 52, 32, INK);
    DrawTabs();
    if (Page() == PAGE_NAME) DrawNamePage();
    else DrawParts();
    DrawRectangle(0, R36_SCREEN_HEIGHT - 64, R36_SCREEN_WIDTH, 64, Fade(BLACK, 0.35f));
    const char *hint = E.focus == ON_MENU ? "{DPAD} choose  {A} open  {X} clear  {START} done  {SELECT} cancel"
                     : Page() == PAGE_NAME ? "{DPAD} move  {A} choose  {B} back  {START} done"
                     : Page() == PAGE_SKIN || E.focus == ON_COLORS ? "{DPAD} move  {A} use  {B} back  {X} clear  {START} done"
                                                                : "{DPAD} move  {A} wear  {B} back  {X} clear  {START} done";
    R36DrawHint(hint, 32, R36_SCREEN_HEIGHT - 40, 16, INK);
}

// --------------------------------------------------------------------------------------------------------------- API

void R36CharacterEditorOpen(R36Character *c, int flags) {
    memset(&E, 0, sizeof E);
    E.open = true;
    E.target = c;
    E.edited = c ? *c : R36NewCharacter();
    E.flags = flags;
    snprintf(E.moveLabel, sizeof E.moveLabel, "%s", MOVES[0].label);
    E.heldDir = 4;   // a direction held since before does not move until it is let go
    E.page = PAGES - 1;
    GoToPage(1);
    R36InternalSetOverlay(R36InternalCharacterEditorUpdate, DrawEditor);
}

R36EditorState R36CharacterEditorResult(void) {
    R36EditorState r = E.result;
    E.result = R36_EDITOR_CLOSED;
    return E.open ? R36_EDITOR_OPEN : r;
}

bool R36CharacterEditorIsOpen(void) { return E.open; }
