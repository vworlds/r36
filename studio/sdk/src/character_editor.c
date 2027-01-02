// character_editor.c - the character editor (r36_character.h): a full-screen page over any game, driven by the buttons.
// The d-pad does the moving: left/right along the menu of categories, down into one (its colours, then its parts) and up
// back to the menu. Moving only moves the cursor: A puts the thing on, X takes the category's part off, B goes back to the
// menu, L1 turns the character round. With a mouse (mouse.c), a click puts the thing on, and the hints are buttons. It works like the on-screen keyboard: r36.c updates it before the game (which then sees no buttons) and draws it on top.
#include "character.h"

#include <stdio.h>
#include <stdlib.h>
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
#define COLOR_STEP 52
#define MY_COLORS 20     // kept colours, in rows of MY_COLS
#define MY_COLS 10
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
    bool asking;                 // the window is being closed with changes: keep them?
    R36Character start;          // as it was opened
    // Mixing a colour of one's own (PickerOpen), over the parts:
    bool picking, typingCode;
    Color before;                // to go back to
    Vector3 hsv;
    int pickRow, pickCol;        // the cursor: 0, 1: the kept colours; from PICK_SLIDERS: hue, strength, brightness
    int dragging;                // the slider the mouse holds, or -1
    Color mine[MY_COLORS];
    int mineCount;
    // What the game offers (R36EditorOptions): labels to show and to hide, and the parts the player has
    char show[256], hide[256];
    char *owned;                 // NULL: everything
    bool shown[PAGES];           // the pages with something to choose
    short list[512];             // the page's parts on offer: indices for R36PartName(Page(), i)
    int listCount;
} E;

#define T(text) R36InternalText(text)
static const char *const PAGE_LABELS[2] = {"skin", "name"};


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
    else R36InternalNameText("move", R36AnimationName(E.move), E.moveLabel, sizeof E.moveLabel);
}

static int Page(void) { return ORDER[E.page]; }

static const char *PageLabel(int page) { return page < R36_SLOT_COUNT ? R36SlotName(page) : PAGE_LABELS[page - PAGE_SKIN]; }

// Does the game offer something with these labels on this page? (The page's own label counts as one of them.)
static bool Pass(const char *labels, int page) {
    const char *own = PageLabel(page);
    char word[64];
    for (int pass = 0; pass < 2; pass++) {   // 0: the hidden ones, 1: the shown ones
        const char *list = pass == 0 ? E.hide : E.show;
        bool found = false;
        for (const char *p = list; *p && !found;) {
            p += strspn(p, " ,");
            size_t n = strcspn(p, " ,");
            snprintf(word, sizeof word, "%.*s", (int)n, p);
            found = n > 0 && (strcmp(word, own) == 0 || R36InternalHasWord(labels, word));
            p += n;
        }
        if (pass == 0 && found) return false;
        if (pass == 1 && E.show[0] && !found) return false;
    }
    return true;
}

static bool Offered(int page, const char *part) { return Pass(R36PartLabels(part), page); }

// A part the player does not have yet: it can be tried on, and comes off at the end. What it wore at the start is its own.
static bool Locked(int slot, const char *part) {
    if (!E.owned || !part || R36InternalHasWord(E.owned, part)) return false;
    const char *had = R36Equipped(&E.start, slot);
    return !had || strcmp(had, part) != 0;
}

static bool PageShown(int page) { return E.shown[page]; }

static void FindPages(void) {   // once, when it opens
    for (int page = 0; page < PAGES; page++) {
        E.shown[page] = page >= R36_SLOT_COUNT && Pass("", page);
        for (int i = 0; page < R36_SLOT_COUNT && !E.shown[page] && i < R36PartCount(page); i++)
            E.shown[page] = Offered(page, R36PartName(page, i));
    }
}

static void ListParts(void) {   // of the page, after every change of page
    E.listCount = 0;
    if (Page() >= R36_SLOT_COUNT) return;
    for (int i = 0; i < R36PartCount(Page()) && E.listCount < (int)(sizeof E.list / sizeof E.list[0]); i++)
        if (Offered(Page(), R36PartName(Page(), i))) E.list[E.listCount++] = (short)i;
}

static const char *CellPart(int cell) {   // the part in a cell of the page (cell 0 is "nothing")
    return cell > 0 && cell <= E.listCount ? R36PartName(Page(), E.list[cell - 1]) : NULL;
}

// Cells: the skin's colours and "mix one"; "nothing" and then the slot's parts; on the name's page, "type it" and "surprise me".
static int CellCount(void) {
    return Page() == PAGE_SKIN ? R36_CHAR_COLORS + 1 : Page() == PAGE_NAME ? 2 : E.listCount + 1;
}

static bool Same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

static int Cols(void) { return Page() == PAGE_NAME ? 1 : COLS; }

// The colours of the page's part (hair, beard, eyes) or the skin's, or NULL.
static const Color *PageColors(Color **current) {
    int p = Page();
    if (p == R36_SLOT_HAIR || p == R36_SLOT_BEARD) return *current = &E.edited.hair, R36_CHAR_HAIRS;
    if (p == R36_SLOT_EYES) return *current = &E.edited.eyes, R36_CHAR_EYES;
    *current = &E.edited.skin;
    return p == PAGE_SKIN ? R36_CHAR_SKINS : NULL;
}

static int ColorIndex(void) {   // of the page's current colour (R36_CHAR_COLORS: one of the player's own)
    Color *current;
    const Color *list = PageColors(&current);
    if (!list || current->a == 0) return 0;
    for (int i = 0; i < R36_CHAR_COLORS; i++)
        if (Same(list[i], *current)) return i;
    return R36_CHAR_COLORS;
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
    for (int i = 1; worn && i <= E.listCount; i++)
        if (strcmp(CellPart(i), worn) == 0) return i;
    return worn ? -1 : 0;   // (-1: something the game does not offer here)
}

static void GoToPage(int by) {
    do E.page = (E.page + by + PAGES) % PAGES;
    while (!PageShown(Page()));
    ListParts();
    E.firstRow = 0;
    E.cell = WornCell() > 0 ? WornCell() : 0;   // on what it wears
    E.color = ColorIndex();
    KeepCellInView();
}

// ------------------------------------------------------------------------------------------ a colour of one's own
// The + at the end of the colours opens a panel: the colours kept before, and three sliders to mix one. The character wears
// it while it is mixed. The kept ones are shared by every character: a line "#rrggbb" each, newest first, in $R36_COLORS or
// else in saves/colors.txt.
#define PICK_SLIDERS 2
static const Rectangle PICKER = {GRID_X - 12, GRID_Y - 8, 6 * STEP + 16, 452};

static Rectangle MineRect(int i) { return (Rectangle){GRID_X + 4 + (float)(i % MY_COLS) * 56, GRID_Y + 40 + (float)(i / MY_COLS) * 54, 44, 44}; }
static Rectangle ForgetRect(int i) { return (Rectangle){MineRect(i).x + 26, MineRect(i).y - 6, 24, 24}; }
static Rectangle SliderRect(int i) { return (Rectangle){GRID_X + 184, GRID_Y + 176 + i * 52.0f, 376, 28}; }

static const char *ColorsFile(void) {
    const char *file = getenv("R36_COLORS");
    return file && *file ? file : "saves/colors.txt";
}

static bool ParseColor(const char *text, Color *out) {   // "#c8642c", with or without the #
    unsigned v;
    char end;
    if (*text == '#') text++;
    if (strlen(text) != 6 || strspn(text, "0123456789abcdefABCDEF") != 6 || sscanf(text, "%6x%c", &v, &end) != 1) return false;
    *out = (Color){(unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v, 255};
    return true;
}

static void LoadMine(void) {
    E.mineCount = 0;
    char *text = R36InternalLoadText(ColorsFile());
    for (char *line = text; line && *line && E.mineCount < MY_COLORS;) {
        size_t n = strcspn(line, "\r\n");
        char one[16];
        snprintf(one, sizeof one, "%.*s", n < 15 ? (int)n : 15, line);
        if (ParseColor(one, &E.mine[E.mineCount])) E.mineCount++;
        line += n + (line[n] != 0);
    }
    free(text);
}

static void SaveMine(void) {
    char text[MY_COLORS * 8 + 1] = "";
    for (int i = 0; i < E.mineCount; i++) snprintf(text + i * 8, 9, "#%02x%02x%02x\n", E.mine[i].r, E.mine[i].g, E.mine[i].b);
    R36InternalSaveText(ColorsFile(), text);
}

static void Forget(int i) {
    memmove(&E.mine[i], &E.mine[i + 1], (size_t)(E.mineCount - i - 1) * sizeof E.mine[0]);
    E.mineCount--;
    SaveMine();
    if (E.pickRow < PICK_SLIDERS && E.pickRow * MY_COLS + E.pickCol >= E.mineCount) {   // the cursor stays on one
        if (E.mineCount == 0) E.pickRow = PICK_SLIDERS;
        else E.pickRow = (E.mineCount - 1) / MY_COLS, E.pickCol = (E.mineCount - 1) % MY_COLS;
    }
    R36PlaySfxPitch(R36_SFX_BLIP, 0.7f);
}

static Color *Picked(void) {
    Color *current;
    PageColors(&current);
    return current;
}

static void Keep(void) {   // first in the list; the oldest goes when it is full
    Color c = *Picked();
    c.a = 255;
    int at = 0;
    while (at < E.mineCount && !Same(E.mine[at], c)) at++;
    if (at == E.mineCount && E.mineCount < MY_COLORS) E.mineCount++;
    if (at == MY_COLORS) at--;
    memmove(&E.mine[1], &E.mine[0], (size_t)at * sizeof E.mine[0]);
    E.mine[0] = c;
    SaveMine();
    R36PlaySfx(R36_SFX_COIN);
}

static void PickerOpen(void) {
    Color *current;
    const Color *list = PageColors(&current);
    E.before = *current;
    if (current->a == 0) *current = list[0];
    E.hsv = ColorToHSV(*current);
    LoadMine();
    E.picking = true;
    E.dragging = -1;
    E.pickRow = E.mineCount ? 0 : PICK_SLIDERS;
    E.pickCol = 0;
    R36PlaySfx(R36_SFX_BLIP);
}

static void PickerClose(bool keep) {
    if (!keep) *Picked() = E.before;
    E.picking = false;
    E.color = ColorIndex();
    if (Page() == PAGE_SKIN) E.cell = ColorIndex();
    R36PlaySfxPitch(keep ? R36_SFX_COIN : R36_SFX_BLIP, keep ? 1 : 0.9f);
}

static float *Part(int slider) { return slider == 0 ? &E.hsv.x : slider == 1 ? &E.hsv.y : &E.hsv.z; }

static void Slide(int slider, float to) {   // to: 0 to 1
    *Part(slider) = fmaxf(0, fminf(1, to)) * (slider == 0 ? 359.9f : 1);
    *Picked() = ColorFromHSV(E.hsv.x, E.hsv.y, E.hsv.z);
}

static void PickerMove(int dir) {   // 0 up, 1 down, 2 left, 3 right
    if (E.pickRow >= PICK_SLIDERS) {
        int slider = E.pickRow - PICK_SLIDERS;
        if (dir >= 2) Slide(slider, *Part(slider) / (slider == 0 ? 359.9f : 1) + (dir == 2 ? -0.02f : 0.02f));
        else if (dir == 1 && slider < 2) E.pickRow++;
        else if (dir == 0 && slider > 0) E.pickRow--;
        else if (dir == 0 && E.mineCount) {
            E.pickRow = (E.mineCount - 1) / MY_COLS;
            int last = E.mineCount - 1 - E.pickRow * MY_COLS;
            if (E.pickCol > last) E.pickCol = last;
        }
        return;
    }
    int to = E.pickRow * MY_COLS + E.pickCol + (dir == 0 ? -MY_COLS : dir == 1 ? MY_COLS : dir == 2 ? -1 : 1);
    if (dir == 1 && to >= E.mineCount) {
        if (E.pickRow < (E.mineCount - 1) / MY_COLS) to = E.mineCount - 1;
        else {
            E.pickRow = PICK_SLIDERS;
            return;
        }
    }
    if (to < 0 || to >= E.mineCount) return;
    E.pickRow = to / MY_COLS;
    E.pickCol = to % MY_COLS;
}

static void TakeMine(int i) {
    *Picked() = E.mine[i];
    PickerClose(true);
}

static void TypeCode(void) {
    snprintf(E.typed, sizeof E.typed, "#");
    R36KeyboardOpen(E.typed, 8, GRID_X + 80, 300, 0);
    E.typing = E.typingCode = true;
}

static void PickerMouse(void) {
    const R36Mouse *m = R36InternalMouse();
    if (!m->down) E.dragging = -1;
    if (m->pressed) {
        if (!R36InternalMouseOver(PICKER)) {   // as with any list that drops down: the click also does what it does there
            PickerClose(true);
            return;
        }
        for (int i = 0; i < E.mineCount; i++) {
            if (R36InternalMouseOver(ForgetRect(i))) Forget(i);
            else if (R36InternalMouseOver(MineRect(i))) TakeMine(i);
            else continue;
            return;
        }
        for (int i = 0; i < 3; i++) {
            Rectangle r = SliderRect(i);
            if (!R36InternalMouseOver((Rectangle){r.x - 12, r.y - 8, r.width + 24, r.height + 16})) continue;
            E.dragging = i;
            E.pickRow = PICK_SLIDERS + i;
        }
    }
    if (E.dragging >= 0) Slide(E.dragging, (m->x - SliderRect(E.dragging).x) / SliderRect(E.dragging).width);
}

static void PutOn(void) {   // what the cursor is on
    if (E.focus == ON_COLORS ? E.color == R36_CHAR_COLORS : Page() == PAGE_SKIN && E.cell == R36_CHAR_COLORS) {
        PickerOpen();
        return;
    }
    if (E.focus == ON_COLORS) {
        Color *current;
        const Color *list = PageColors(&current);
        if (list) *current = list[E.color];
    } else if (Page() == PAGE_SKIN) E.edited.skin = R36_CHAR_SKINS[E.cell];
    else if (E.cell == 0) R36Unequip(&E.edited, Page());
    else R36EquipIn(&E.edited, Page(), CellPart(E.cell));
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
    for (int s = 0; s < R36_SLOT_COUNT; s++) {   // and only what the game offers and the player has
        const char *part = R36Equipped(&r, s);
        if (PageShown(s) && (!part || (Offered(s, part) && !Locked(s, part)))) E.edited.parts[s] = r.parts[s];
    }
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
        if (to < 0 || to > R36_CHAR_COLORS) return false;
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
    if (E.asking) R36Quit();   // after the game has seen the result
    for (int s = 0; result == R36_EDITOR_DONE && s < R36_SLOT_COUNT; s++)   // what it only tried on comes off
        if (Locked(s, R36Equipped(&E.edited, s))) E.edited.parts[s] = E.start.parts[s];
    if (result == R36_EDITOR_DONE && E.target) *E.target = E.edited;
    E.open = false;
    E.result = result;
    R36PlaySfx(result == R36_EDITOR_DONE ? R36_SFX_POWERUP : R36_SFX_BLIP);
}

// Where things are, for drawing and for the mouse.
static Rectangle CellRect(int cell) {   // of the cells in view
    if (Page() == PAGE_NAME) return (Rectangle){GRID_X, GRID_Y + cell * 110.0f, 6 * STEP - 8, 94};
    return (Rectangle){GRID_X + (float)(cell % COLS) * STEP, GRID_Y + (float)(cell / COLS - E.firstRow) * STEP, CELL, CELL};
}

static Rectangle ColorRect(int color) { return (Rectangle){GRID_X + (float)color * COLOR_STEP, COLORS_Y, 44, 44}; }

static Rectangle TabRect(int tab) {   // tab: an index of ORDER that is shown
    int shown = 0, before = 0;
    for (int p = 0; p < PAGES; p++) {
        shown += PageShown(ORDER[p]);
        before += p < tab && PageShown(ORDER[p]);
    }
    return (Rectangle){GRID_X + (6 * STEP - 8 - shown * TAB_STEP) / 2.0f + TAB_STEP * before, 134, 38, 40};
}

static int MouseCell(void) {   // the cell in view under the mouse, or -1
    int first = E.firstRow * COLS, n = CellCount();
    for (int i = first; i < n && i < first + ROWS * COLS; i++)
        if (R36InternalMouseOver(CellRect(i))) return i;
    return -1;
}

static void Choose(void) {   // A on a cell or a colour
    if (Page() != PAGE_NAME) PutOn();
    else if (E.cell == 0) {
        snprintf(E.typed, sizeof E.typed, "%s", E.edited.name);
        R36KeyboardOpen(E.typed, sizeof E.typed, GRID_X + 80, 300, 0);
        E.typing = true;
    } else {
        Surprise();
        R36PlaySfx(R36_SFX_COIN);
    }
}

static void Mouse(void) {
    const R36Mouse *m = R36InternalMouse();
    if (E.picking) {
        PickerMouse();
        if (E.picking || R36InternalMouseOver(PICKER)) return;
    }
    if (m->wheel != 0 && Page() != PAGE_NAME) {
        int last = (CellCount() + COLS - 1) / COLS - ROWS, to = E.firstRow + (m->wheel > 0 ? -1 : 1);
        E.firstRow = to > last ? (last > 0 ? last : 0) : to < 0 ? 0 : to;
    }
    if (!m->pressed) return;
    if (MouseCell() >= 0) {
        E.cell = MouseCell();
        E.focus = ON_CELLS;
        Choose();
        return;
    }
    for (int i = 0; HasColorRow() && i <= R36_CHAR_COLORS; i++)
        if (R36InternalMouseOver(ColorRect(i))) {
            E.focus = ON_COLORS;
            E.color = i;
            PutOn();
            return;
        }
    for (int p = 0; p < PAGES; p++)
        if (PageShown(ORDER[p]) && R36InternalMouseOver(TabRect(p))) {
            E.page = p;
            ListParts();
            E.focus = ON_MENU;
            GoToPage(0);
            R36PlaySfxPitch(R36_SFX_BLIP, 1.2f);
            return;
        }
}

// The player closes the window of a tool: with changes, ask first.
static bool MayClose(void) {
    if (!E.open || memcmp(&E.edited, &E.start, sizeof E.edited) == 0) return true;
    R36InternalKeyboardCancel();
    E.asking = true;
    return false;
}

bool R36InternalCharacterEditorUpdate(const bool *down, const bool *prev, Vector2 stick, float dt) {
    if (!E.open) return false;
#define PRESSED(b) (down[b] && !prev[b])
    E.moveTime += dt;
    const Clip *shown = R36InternalClipData(E.move);
    if (!shown->loop && E.moveTime > shown->seconds + 0.6f) E.moveTime = 0;   // again after a moment

    if (E.typing) {   // the keyboard was on top until now
        if (R36KeyboardIsOpen()) return true;
        bool done = R36KeyboardResult() == R36_KEYBOARD_DONE;
        Color c;
        if (E.typingCode) {
            if (done && ParseColor(E.typed, &c)) {
                *Picked() = c;
                E.hsv = ColorToHSV(c);
            } else if (done) R36PlaySfx(R36_SFX_HIT);
        } else if (done && E.typed[0]) snprintf(E.edited.name, sizeof E.edited.name, "%s", E.typed);
        E.typing = E.typingCode = false;
        return true;
    }

    if (E.asking) {
        if (PRESSED(R36_START) || PRESSED(R36_A)) Close(R36_EDITOR_DONE);
        else if (PRESSED(R36_Y)) Close(R36_EDITOR_CANCELLED);
        else if (PRESSED(R36_B)) E.asking = false;
        return true;
    }
    Mouse();

    int dir = down[R36_UP] || stick.y < -0.6f ? 0 : down[R36_DOWN] || stick.y > 0.6f ? 1
            : down[R36_LEFT] || stick.x < -0.6f ? 2 : down[R36_RIGHT] || stick.x > 0.6f ? 3 : -1;
    if (dir != E.heldDir) {
        E.heldDir = dir;
        E.repeatIn = 0.35f;
        if (dir >= 0 && E.picking) PickerMove(dir);
        else if (dir >= 0) Move(dir);
    } else if (dir >= 0 && (E.repeatIn -= dt) <= 0) {
        bool sliding = E.picking && E.pickRow >= PICK_SLIDERS && dir >= 2;
        E.repeatIn = sliding ? 0.04f : 0.1f;
        if (E.picking) PickerMove(dir);
        else Move(dir);
    }
    if (E.picking) {
        int mine = E.pickRow < PICK_SLIDERS ? E.pickRow * MY_COLS + E.pickCol : -1;
        if (PRESSED(R36_Y)) Keep();
        else if (PRESSED(R36_X)) {
            if (mine >= 0) Forget(mine);
            else TypeCode();
        } else if (PRESSED(R36_B)) PickerClose(false);
        else if (PRESSED(R36_A)) {
            if (mine >= 0) TakeMine(mine);
            else PickerClose(true);
        }
        if (E.typing) return true;
    } else {
        if (PRESSED(R36_X)) TakeOff();
        if (PRESSED(R36_Y)) NextMove();
        if (PRESSED(R36_B) && E.focus != ON_MENU) {
            E.focus = ON_MENU;
            R36PlaySfxPitch(R36_SFX_BLIP, 0.9f);
        } else if (PRESSED(R36_A)) {
            if (E.focus == ON_MENU) Move(1);
            else Choose();
        }
    }
    if (PRESSED(R36_L1) || PRESSED(R36_R1)) {
        E.turned = !E.turned;
        R36PlaySfx(R36_SFX_BLIP);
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

static void DrawHover(Rectangle r) {   // under the mouse
    if (R36InternalMouseOver(r) && !E.asking && !E.typing) DrawRectangleRoundedLinesEx(r, 0.16f, 6, 3, Fade(INK, 0.7f));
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
    for (int i = 0; worn && i < R36PartCount(slot); i++)   // (all of them: it may wear one the game does not offer)
        if (strcmp(R36PartName(slot, i), worn) == 0) return R36InternalPartIndex(slot, i);
    return -1;
}

static void DrawTabs(void) {   // what it wears on every page
    for (int p = 0; p < PAGES; p++) {
        int page = ORDER[p];
        if (!PageShown(page)) continue;
        Rectangle r = TabRect(p);
        Frame(r, p == E.page && E.focus == ON_MENU);
        DrawHover(r);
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
    const char *label = T(E.moveLabel);
    DrawText(label, (int)(x - MeasureText(label, 16) / 2.0f), 590, 16, DIM);
    const char *hint = T(E.picking ? "{L1} turn" : "{Y} move  {L1} turn");
    R36DrawHint(hint, x - R36MeasureHint(hint, 16) / 2.0f, 636, 16, INK);
}

static void DrawNamePage(void) {
    static const char *const LABELS[2] = {"Write a name", "Surprise me!"};
    for (int i = 0; i < 2; i++) {
        Rectangle r = CellRect(i);
        bool here = E.focus == ON_CELLS && i == E.cell;
        Frame(r, here);
        DrawHover(r);
        DrawText(T(LABELS[i]), (int)r.x + 32, (int)r.y + 35, R36FitText(T(LABELS[i]), 24, (int)r.width - 110), INK);
        if (here) R36DrawHint("{A}", r.x + r.width - 60, r.y + 39, 16, INK);
    }
    DrawText(T("A surprise changes all the clothes."), GRID_X + 4, GRID_Y + 226, 16, DIM);
}

static void DrawPlus(Rectangle r, Color c) {   // the + that mixes a colour; it shows the one in use when it is not in the list
    bool own = ColorIndex() == R36_CHAR_COLORS;
    DrawRectangleRounded(r, 0.3f, 6, own ? c : CELL_BG);
    float x = r.x + r.width / 2, y = r.y + r.height / 2;
    Color ink = own && c.r * 3 + c.g * 6 + c.b > 1400 ? BG : INK;
    DrawRectangleRec((Rectangle){x - 10, y - 2, 20, 4}, ink);
    DrawRectangleRec((Rectangle){x - 2, y - 10, 4, 20}, ink);
}

static void DrawLock(float x, float y) {   // a small padlock, centred on x, y
    DrawRing((Vector2){x, y - 3}, 4, 7, 180, 360, 12, INK);
    DrawRectangleRounded((Rectangle){x - 9, y - 3, 18, 14}, 0.3f, 4, GOLD);
    DrawRectangleRec((Rectangle){x - 1.5f, y + 1, 3, 6}, BG);
}

static bool TryingOn(void) {   // it wears something the player does not have
    for (int s = 0; s < R36_SLOT_COUNT; s++)
        if (Locked(s, R36Equipped(&E.edited, s))) return true;
    return false;
}

static void DrawParts(void) {
    int n = CellCount();
    for (int i = E.firstRow * COLS; i < n && i < (E.firstRow + ROWS) * COLS; i++) {
        Rectangle r = CellRect(i);
        Frame(r, E.focus == ON_CELLS && i == E.cell);
        DrawHover(r);
        float cx = r.x + CELL / 2.0f, cy = r.y + CELL / 2.0f;
        if (Page() == PAGE_SKIN && i == R36_CHAR_COLORS) DrawPlus((Rectangle){cx - 28, cy - 28, 56, 56}, E.edited.skin);
        else if (Page() == PAGE_SKIN) DrawCircleV((Vector2){cx, cy}, 28, R36_CHAR_SKINS[i]);
        else if (i == 0) DrawNothing(cx, cy, 14, DIM);
        else {
            bool locked = Locked(Page(), CellPart(i));
            R36InternalDrawPart(R36InternalPartIndex(Page(), E.list[i - 1]), cx, cy, Page() == R36_SLOT_EYES ? 5 : 4, 72, &E.edited,
                                locked ? Fade(WHITE, 0.45f) : WHITE);
            if (locked) DrawLock(r.x + r.width - 20, r.y + 20);
        }
        if (i == WornCell()) DrawWorn(r);
    }
    int rows = (n + COLS - 1) / COLS;
    if (rows > ROWS) {   // where the shown rows are
        float h = ROWS * STEP - 8;
        DrawRectangleRounded((Rectangle){GRID_X + COLS * STEP - 2, GRID_Y, 8, h}, 1, 4, PANEL);
        DrawRectangleRounded((Rectangle){GRID_X + COLS * STEP - 2, GRID_Y + h * E.firstRow / rows, 8, h * ROWS / rows}, 1, 4, DIM);
    }
    if (Page() != PAGE_SKIN) {   // the name of the part under the cursor, or of the one it wears
        char text[96];
        int cell = MouseCell() >= 0 ? MouseCell() : E.focus == ON_CELLS ? E.cell : WornCell();
        const char *part = cell < 0 ? R36Equipped(&E.edited, Page()) : CellPart(cell);
        if (part) R36InternalNameText("part", part, text, sizeof text);
        else snprintf(text, sizeof text, "%s", T("Nothing"));
        if (Locked(Page(), part)) snprintf(text + strlen(text), sizeof text - strlen(text), " (%s)", T("locked"));
        DrawText(text, GRID_X + 4, GRID_Y + ROWS * STEP + 12, R36FitText(text, 16, 560), INK);
        if (TryingOn()) {
            const char *note = T("Locked things come off at the end.");
            DrawText(note, GRID_X + 4, GRID_Y + ROWS * STEP + 38, R36FitText(note, 16, 580), GOLD);
        }
    }
}

static void DrawColorRow(void) {
    if (!HasColorRow()) return;
    Color *current;
    const Color *list = PageColors(&current);
    for (int i = 0; i <= R36_CHAR_COLORS; i++) {
        Rectangle r = ColorRect(i);
        if (i < R36_CHAR_COLORS) DrawRectangleRounded(r, 0.3f, 6, list[i]);
        else DrawPlus(r, *current);
        DrawHover(r);
        if (E.focus == ON_COLORS && i == E.color) DrawRectangleRoundedLinesEx(r, 0.3f, 6, 4, GOLD);
        if (i == ColorIndex()) DrawWorn(r);
    }
}

static void DrawPicker(void) {
    static const char *const LABELS[3] = {"Colour", "Strength", "Brightness"};
    DrawRectangleRounded(PICKER, 0.04f, 6, PANEL);
    DrawRectangleRoundedLinesEx(PICKER, 0.04f, 6, 3, CELL_BG);
    DrawText(T("My colours"), GRID_X + 4, GRID_Y + 10, 16, INK);
    for (int i = 0; i < MY_COLORS; i++) {
        Rectangle r = MineRect(i);
        if (i >= E.mineCount) {
            DrawRectangleRoundedLinesEx(r, 0.3f, 6, 2, CELL_BG);
            continue;
        }
        DrawRectangleRounded(r, 0.3f, 6, E.mine[i]);
        DrawHover(r);
        if (E.pickRow * MY_COLS + E.pickCol == i && E.pickRow < PICK_SLIDERS) DrawRectangleRoundedLinesEx(r, 0.3f, 6, 4, GOLD);
        if (R36InternalMouseOver(r) || R36InternalMouseOver(ForgetRect(i))) {   // its cross forgets it
            Rectangle f = ForgetRect(i);
            Vector2 c = {f.x + 12, f.y + 12};
            DrawCircleV(c, 12, (Color){190, 50, 60, 255});
            DrawLineEx((Vector2){c.x - 5, c.y - 5}, (Vector2){c.x + 5, c.y + 5}, 3, WHITE);
            DrawLineEx((Vector2){c.x - 5, c.y + 5}, (Vector2){c.x + 5, c.y - 5}, 3, WHITE);
        }
    }
    for (int i = 0; i < 3; i++) {
        Rectangle r = SliderRect(i);
        DrawText(T(LABELS[i]), GRID_X + 4, (int)r.y + 6, 16, E.pickRow == PICK_SLIDERS + i ? GOLD : INK);
        Vector3 c = E.hsv;
        int bands = i == 0 ? 6 : 1;
        for (int k = 0; k < bands; k++) {   // what each place of the slider gives
            Color from = i == 0 ? ColorFromHSV(k * 60.0f, 1, 1) : i == 1 ? ColorFromHSV(c.x, 0, c.z) : BLACK;
            Color to = i == 0 ? ColorFromHSV((k + 1) % 6 * 60.0f, 1, 1) : i == 1 ? ColorFromHSV(c.x, 1, c.z) : ColorFromHSV(c.x, c.y, 1);
            DrawRectangleGradientH((int)(r.x + r.width * k / bands), (int)r.y, (int)ceilf(r.width / bands), (int)r.height, from, to);
        }
        if (E.pickRow == PICK_SLIDERS + i) DrawRectangleLinesEx((Rectangle){r.x - 4, r.y - 4, r.width + 8, r.height + 8}, 3, GOLD);
        float x = r.x + r.width * *Part(i) / (i == 0 ? 359.9f : 1);
        DrawRectangleRounded((Rectangle){x - 7, r.y - 6, 14, r.height + 12}, 0.5f, 4, BG);
        DrawRectangleRounded((Rectangle){x - 4, r.y - 3, 8, r.height + 6}, 0.5f, 4, WHITE);
    }
    Color now = *Picked();
    DrawRectangleRounded((Rectangle){GRID_X + 4, GRID_Y + 340, 160, 72}, 0.2f, 6, now);
    DrawText(TextFormat("#%02x%02x%02x", now.r, now.g, now.b), GRID_X + 184, GRID_Y + 348, 16, INK);
    R36DrawHint(T("{Y} keep in my colours"), GRID_X + 184, GRID_Y + 388, 16, INK);
}

static void DrawEditor(void) {
    if (!E.open) return;
    R36InternalMousePage();
    DrawRectangle(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, BG);
    DrawPreview();
    const char *title = T(TITLES[Page()]);
    float middle = GRID_X + (6 * STEP - 8) / 2.0f;
    DrawText(title, (int)(middle - MeasureText(title, 32) / 2.0f), 52, 32, INK);
    DrawTabs();
    if (Page() == PAGE_NAME) DrawNamePage();
    else {
        DrawColorRow();
        if (E.picking) DrawPicker();
        else DrawParts();
    }
    DrawRectangle(0, R36_SCREEN_HEIGHT - 64, R36_SCREEN_WIDTH, 64, Fade(BLACK, 0.35f));
    const char *hint = E.picking ? (E.pickRow < PICK_SLIDERS ? "{DPAD} move  {A} use  {X} forget  {B} back  {START} done"
                                                            : "{DPAD} mix  {A} use  {X} write its code  {B} back")
                     : E.focus == ON_MENU ? "{DPAD} choose  {A} open  {X} clear  {START} done  {SELECT} cancel"
                     : Page() == PAGE_NAME ? "{DPAD} move  {A} choose  {B} back  {START} done"
                     : Page() == PAGE_SKIN || E.focus == ON_COLORS ? "{DPAD} move  {A} use  {B} back  {X} clear  {START} done"
                     : Locked(Page(), CellPart(E.cell)) ? "{DPAD} move  {A} try on  {B} back  {X} clear  {START} done"
                                                        : "{DPAD} move  {A} wear  {B} back  {X} clear  {START} done";
    hint = T(hint);
    R36DrawHint(hint, 32, R36_SCREEN_HEIGHT - 40, R36MeasureHint(hint, 16) > 960 ? 12 : 16, INK);
    if (!E.asking) return;
    R36InternalMousePage();
    DrawRectangle(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, Fade(BLACK, 0.6f));
    DrawRectangleRounded((Rectangle){192, 284, 640, 200}, 0.08f, 6, PANEL);
    const char *ask = T("Save the changes?"), *answers = T("{A} save  {Y} don't save  {B} go back");
    DrawText(ask, 512 - MeasureText(ask, 24) / 2, 332, 24, INK);
    R36DrawHint(answers, 512 - R36MeasureHint(answers, 16) / 2.0f, 416, 16, INK);
}

// --------------------------------------------------------------------------------------------------------------- API

void R36CharacterEditorOpenWith(R36Character *c, R36EditorOptions options) {
    free(E.owned);
    memset(&E, 0, sizeof E);
    E.open = true;
    E.target = c;
    E.edited = c ? *c : R36NewCharacter();
    E.start = E.edited;
    snprintf(E.show, sizeof E.show, "%s", options.show ? options.show : "");
    snprintf(E.hide, sizeof E.hide, "%s", options.hide ? options.hide : "");
    if (options.owned) E.owned = strcpy(malloc(strlen(options.owned) + 1), options.owned);
    FindPages();
    bool any = false;
    for (int p = 0; p < PAGES; p++) any = any || E.shown[p];
    if (!any) {
        R36Log("editor: the game offers nothing (show \"%s\", hide \"%s\"): everything is shown", E.show, E.hide);
        E.show[0] = E.hide[0] = 0;
        FindPages();
    }
    snprintf(E.moveLabel, sizeof E.moveLabel, "%s", MOVES[0].label);
    E.heldDir = 4;   // a direction held since before does not move until it is let go
    E.page = PAGES - 1;
    GoToPage(1);
    R36InternalSetOverlay(R36InternalCharacterEditorUpdate, DrawEditor);
    R36InternalOnCloseWindow(MayClose);
}

// The flags of before labels: each hides its pages.
void R36CharacterEditorOpen(R36Character *c, int flags) {
    char hide[96];
    snprintf(hide, sizeof hide, "%s%s%s%s%s", (flags & R36_EDITOR_NO_WEAPONS) ? "hand other_hand " : "",
             (flags & R36_EDITOR_NO_ARMOR) ? "armor helmet " : "", (flags & R36_EDITOR_NO_MOUNT) ? "mount " : "",
             (flags & R36_EDITOR_NO_NAME) ? "name " : "", (flags & R36_EDITOR_NO_BODY) ? "body " : "");
    R36CharacterEditorOpenWith(c, (R36EditorOptions){.hide = hide});
}

R36EditorState R36CharacterEditorResult(void) {
    R36EditorState r = E.result;
    E.result = R36_EDITOR_CLOSED;
    return E.open ? R36_EDITOR_OPEN : r;
}

bool R36CharacterEditorIsOpen(void) { return E.open; }
