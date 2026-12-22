// keyboard.c - the on-screen keyboard (R36KeyboardOpen): a small QWERTY grid driven by the d-pad or stick.
// While it is open the SDK updates it right after reading the buttons and hides them from the game (the game's
// R36ButtonPressed sees nothing), and draws it on top of everything, in screen coordinates.
#include "r36_internal.h"

#include <stdio.h>
#include <string.h>

#define COLS 10
#define ROWS 5
#define KEY 32      // key size (px)
#define GAP 4
#define PAD 10
#define FIELD 36    // the text field's height
#define TEXT 16     // text size
#define MAX_TEXT 256
#define HINT_LINE 32   // a line of button hints (the glyphs are 28 px at text size 16)
#define KB_SHOWN 4   // internal flag (kept in the same word as the public flags): a password is shown

// A key: what it types (a character) or does (a special), and how many columns it spans.
enum { K_CHAR, K_SHIFT, K_LAYER, K_SPACE, K_DELETE, K_OK };
typedef struct Key { int kind; char ch; int span; } Key;
typedef struct Row { Key keys[COLS]; int count; } Row;

#define C(c) {K_CHAR, c, 1}
static const Row LETTERS[ROWS] = {
    {{C('1'), C('2'), C('3'), C('4'), C('5'), C('6'), C('7'), C('8'), C('9'), C('0')}, 10},
    {{C('q'), C('w'), C('e'), C('r'), C('t'), C('y'), C('u'), C('i'), C('o'), C('p')}, 10},
    {{C('a'), C('s'), C('d'), C('f'), C('g'), C('h'), C('j'), C('k'), C('l'), C('@')}, 10},
    {{{K_SHIFT, 0, 1}, C('z'), C('x'), C('c'), C('v'), C('b'), C('n'), C('m'), {K_DELETE, 0, 2}}, 9},
    {{{K_LAYER, 0, 2}, {K_SPACE, ' ', 5}, C('.'), {K_OK, 0, 2}}, 4},
};
static const Row SYMBOLS[ROWS] = {
    {{C('1'), C('2'), C('3'), C('4'), C('5'), C('6'), C('7'), C('8'), C('9'), C('0')}, 10},
    {{C('!'), C('@'), C('#'), C('$'), C('%'), C('^'), C('&'), C('*'), C('('), C(')')}, 10},
    {{C('-'), C('_'), C('='), C('+'), C('['), C(']'), C('{'), C('}'), C('<'), C('>')}, 10},
    {{C('\''), C('"'), C(','), C('.'), C('/'), C('?'), C('\\'), C('|'), {K_DELETE, 0, 2}}, 9},
    {{{K_LAYER, 0, 2}, {K_SPACE, ' ', 2}, C(';'), C(':'), C('~'), C('`'), {K_OK, 0, 2}}, 7},
};

static struct {
    bool open;
    R36KeyboardState result;    // DONE/CANCELLED until read once
    char *target;               // the caller's buffer
    int capacity;
    char text[MAX_TEXT];
    int flags;
    float x, y;
    int row, col;               // the highlighted key: row, and the column under its left edge
    bool symbols, shift, caps;
    float repeatIn;             // seconds until a held direction moves again
    int heldDir;                // the direction held (-1: none)
    float revealFor;            // password: the character just typed shows for a moment
    int caret;                  // the text cursor: where typing goes (0..length)
    int view;                   // the first character shown in the field (it scrolls to keep the cursor in view)
    int caretHeld;              // right stick held left (-1) or right (1), 0: not
    float caretRepeatIn;
    float blink;
    bool startArmed, selectArmed;   // pressed while open (a button already down when it opened does nothing)
    bool comboSeen;                 // START+SELECT held together: that goes back to the menu, not OK/cancel
} K;

static const Row *Layer(void) { return K.symbols ? SYMBOLS : LETTERS; }

// The key in a row that covers a column.
static int KeyAt(const Row *r, int col) {
    int c = 0;
    for (int i = 0; i < r->count; i++) {
        if (col < c + r->keys[i].span) return i;
        c += r->keys[i].span;
    }
    return r->count - 1;
}
static int KeyColumn(const Row *r, int index) {
    int c = 0;
    for (int i = 0; i < index; i++) c += r->keys[i].span;
    return c;
}

int R36KeyboardWidth(void) { return COLS * KEY + (COLS - 1) * GAP + 2 * PAD; }
int R36KeyboardHeight(void) {
    int hints = (K.flags & R36_KEYBOARD_NO_HINTS) ? 0 : 3 * HINT_LINE + 4;
    return PAD + FIELD + GAP * 2 + ROWS * KEY + (ROWS - 1) * GAP + PAD + hints;
}

void R36KeyboardOpen(char *text, int capacity, float x, float y, int flags) {
    memset(&K, 0, sizeof K);
    K.open = true;
    K.target = text;
    K.capacity = capacity < MAX_TEXT ? capacity : MAX_TEXT;
    if (K.capacity < 1) {   // no room for any text (the sizes below would wrap around): nothing can be typed
        R36Log("keyboard: R36KeyboardOpen needs the size of the text buffer (got %d)", capacity);
        K.capacity = 1;
        K.target = NULL;
    } else if (text) {
        strncpy(K.text, text, (size_t)K.capacity - 1);
        K.text[K.capacity - 1] = 0;
    }
    K.flags = flags & (R36_KEYBOARD_PASSWORD | R36_KEYBOARD_NO_HINTS);
    K.x = x;
    K.y = y;
    K.row = 1;   // on "q"
    K.heldDir = -1;
    K.caret = (int)strlen(K.text);
}

bool R36KeyboardIsOpen(void) { return K.open; }

R36KeyboardState R36KeyboardResult(void) {
    R36KeyboardState r = K.result;
    if (r != R36_KEYBOARD_OPEN) K.result = R36_KEYBOARD_CLOSED;   // reported once
    return K.open ? R36_KEYBOARD_OPEN : r;
}

static void Close(R36KeyboardState result) {
    if (result == R36_KEYBOARD_DONE && K.target) {
        strncpy(K.target, K.text, (size_t)K.capacity - 1);
        K.target[K.capacity - 1] = 0;
    }
    K.open = false;
    K.result = result;
}

static void Type(char c) {   // at the cursor
    int n = (int)strlen(K.text);
    if (n >= K.capacity - 1) return;
    if (K.shift || K.caps) {
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        K.shift = false;
    }
    memmove(K.text + K.caret + 1, K.text + K.caret, (size_t)(n - K.caret + 1));
    K.text[K.caret++] = c;
    K.revealFor = 0.8f;
    K.blink = 0;
}

static void Delete(void) {   // the character before the cursor
    if (K.caret == 0) return;
    int n = (int)strlen(K.text);
    memmove(K.text + K.caret - 1, K.text + K.caret, (size_t)(n - K.caret + 1));
    K.caret--;
    K.revealFor = 0;
    K.blink = 0;
}

static void MoveCaret(int by) {
    int n = (int)strlen(K.text);
    K.caret = K.caret + by < 0 ? 0 : K.caret + by > n ? n : K.caret + by;
    K.revealFor = 0;
    K.blink = 0;
}

void R36InternalKeyboardCancel(void) {
    if (K.open) Close(R36_KEYBOARD_CANCELLED);
}

void R36InternalKeyboardTyped(int key) {   // as it is: the keyboard on the screen has its own shift
    bool shift = K.shift, caps = K.caps;
    K.shift = K.caps = false;
    if (key == '\b') Delete();
    else if (key >= ' ' && key < 127) Type((char)key);
    K.shift = shift;
    K.caps = caps;
}

static void Press(const Key *k) {
    switch (k->kind) {
        case K_CHAR: Type(k->ch); break;
        case K_SPACE: Type(' '); break;
        case K_DELETE: Delete(); break;
        case K_SHIFT:
            if (K.caps) K.caps = K.shift = false;
            else if (K.shift) K.caps = true, K.shift = false;   // twice: caps lock
            else K.shift = true;
            break;
        case K_LAYER: K.symbols = !K.symbols; break;
        case K_OK: Close(R36_KEYBOARD_DONE); break;
    }
}

static void Move(int dir) {   // 0 up, 1 down, 2 left, 3 right; wraps around
    const Row *rows = Layer();
    if (dir == 2 || dir == 3) {
        const Row *r = &rows[K.row];
        int i = KeyAt(r, K.col) + (dir == 3 ? 1 : -1);
        i = (i + r->count) % r->count;
        K.col = KeyColumn(r, i);
    } else {
        // keep the middle of the current key's column range when changing rows
        const Row *r = &rows[K.row];
        int i = KeyAt(r, K.col), mid = KeyColumn(r, i) + (r->keys[i].span - 1) / 2;
        K.row = (K.row + (dir == 1 ? 1 : ROWS - 1)) % ROWS;
        const Row *to = &rows[K.row];
        K.col = KeyColumn(to, KeyAt(to, mid));
    }
}

static Rectangle KeyRect(const Row *r, int row, int index) {
    int span = r->keys[index].span;
    return (Rectangle){K.x + PAD + KeyColumn(r, index) * (KEY + GAP), K.y + PAD + FIELD + 2 * GAP + row * (KEY + GAP),
                       (float)(span * KEY + (span - 1) * GAP), KEY};
}

static void Mouse(void) {   // the key under it is the highlighted one; a click presses it
    static Vector2 last;
    const R36Mouse *m = R36InternalMouse();
    bool moved = m->active && (m->x != last.x || m->y != last.y);
    last = (Vector2){m->x, m->y};
    if (!moved && !m->pressed) return;
    const Row *rows = Layer();
    for (int row = 0; row < ROWS; row++)
        for (int i = 0; i < rows[row].count; i++) {
            if (!R36InternalMouseOver(KeyRect(&rows[row], row, i))) continue;
            K.row = row;
            K.col = KeyColumn(&rows[row], i);
            if (m->pressed) Press(&rows[row].keys[i]);
            return;
        }
}

// Called by r36.c after the buttons are read. Returns true while the keyboard has the buttons (also the frame
// it closes, so the button that closed it does not reach the game).
bool R36InternalKeyboardUpdate(const bool *down, const bool *prev, Vector2 stick, Vector2 rightStick, float dt) {
    if (!K.open) return false;
#define PRESSED(b) (down[b] && !prev[b])
    K.blink += dt;
    if (K.revealFor > 0) K.revealFor -= dt;

    // direction: d-pad or stick, repeating while held
    int dir = down[R36_UP] || stick.y < -0.6f ? 0 : down[R36_DOWN] || stick.y > 0.6f ? 1
            : down[R36_LEFT] || stick.x < -0.6f ? 2 : down[R36_RIGHT] || stick.x > 0.6f ? 3 : -1;
    if (dir < 0) {
        K.heldDir = -1;
    } else if (dir != K.heldDir) {
        K.heldDir = dir;
        K.repeatIn = 0.35f;
        Move(dir);
        K.blink = 0;
    } else if ((K.repeatIn -= dt) <= 0) {
        K.repeatIn = 0.07f;
        Move(dir);
    }

    // the right stick moves the text cursor, repeating while held
    int caretDir = rightStick.x < -0.6f ? -1 : rightStick.x > 0.6f ? 1 : 0;
    if (caretDir == 0) {
        K.caretHeld = 0;
    } else if (caretDir != K.caretHeld) {
        K.caretHeld = caretDir;
        K.caretRepeatIn = 0.35f;
        MoveCaret(caretDir);
    } else if ((K.caretRepeatIn -= dt) <= 0) {
        K.caretRepeatIn = 0.06f;
        MoveCaret(caretDir);
    }

    Mouse();
    if (!K.open) return true;
    const Row *r = &Layer()[K.row];
    if (PRESSED(R36_A)) Press(&r->keys[KeyAt(r, K.col)]);
    if (PRESSED(R36_B)) Delete();
    if (PRESSED(R36_X)) { static const Key shift = {K_SHIFT, 0, 1}; Press(&shift); }
    if (PRESSED(R36_Y)) Type(' ');
    if (PRESSED(R36_L1) || PRESSED(R36_R1)) K.symbols = !K.symbols;
    if (PRESSED(R36_R3) || PRESSED(R36_L3)) K.flags ^= KB_SHOWN;   // show/hide a password

    // START: OK, SELECT: cancel, when released (not when both were held: that goes back to the menu)
    if (PRESSED(R36_START)) K.startArmed = true;
    if (PRESSED(R36_SELECT)) K.selectArmed = true;
    if (down[R36_START] && down[R36_SELECT]) K.comboSeen = true;
    if (prev[R36_START] && !down[R36_START]) {
        if (K.startArmed && !K.comboSeen && K.open) Close(R36_KEYBOARD_DONE);
        K.startArmed = false;
    }
    if (prev[R36_SELECT] && !down[R36_SELECT]) {
        if (K.selectArmed && !K.comboSeen && K.open) Close(R36_KEYBOARD_CANCELLED);
        K.selectArmed = false;
    }
    if (!down[R36_START] && !down[R36_SELECT]) K.comboSeen = false;
    return true;
#undef PRESSED
}

// --- drawing

static const Color PANEL = {24, 26, 38, 240}, EDGE = {90, 96, 124, 255}, KEYC = {52, 56, 76, 255},
                   KEY_SPECIAL = {38, 42, 60, 255}, LIT = {255, 214, 90, 255}, INK = {236, 238, 246, 255},
                   DIM = {150, 155, 178, 255}, FIELD_BG = {12, 13, 20, 255};

static void ShiftIcon(Vector2 c, float s, Color col, bool filled) {   // an outlined (or filled) up arrow
    Vector2 top = {c.x, c.y - s}, l = {c.x - s, c.y}, r = {c.x + s, c.y};
    Rectangle stem = {c.x - s * 0.45f, c.y, s * 0.9f, s * 0.8f};
    if (filled) {
        DrawTriangle(top, l, r, col);
        DrawRectangleRec(stem, col);
    } else {
        DrawTriangleLines(top, l, r, col);
        DrawRectangleLinesEx(stem, 1.5f, col);
    }
}

static void DeleteIcon(Vector2 c, float s, Color col) {   // a backspace key: a left-pointing tag with an x
    Vector2 tip = {c.x - s * 1.3f, c.y};
    Rectangle body = {c.x - s * 0.6f, c.y - s * 0.7f, s * 1.9f, s * 1.4f};
    DrawTriangle(tip, (Vector2){body.x, body.y + body.height}, (Vector2){body.x, body.y}, col);
    DrawRectangleRec(body, col);
    float m = s * 0.35f, cx = body.x + body.width * 0.5f;
    DrawLineEx((Vector2){cx - m, c.y - m}, (Vector2){cx + m, c.y + m}, 2.5f, KEY_SPECIAL);
    DrawLineEx((Vector2){cx - m, c.y + m}, (Vector2){cx + m, c.y - m}, 2.5f, KEY_SPECIAL);
}

static void Centered(const char *t, float cx, float cy, int size, Color col) {
    DrawText(t, (int)(cx - MeasureText(t, size) / 2.0f + 0.5f), (int)(cy - size / 2.0f + 0.5f), size, col);
}

void R36InternalKeyboardDraw(void) {
    if (!K.open) return;
    R36InternalMousePage();
    float w = (float)R36KeyboardWidth(), h = (float)R36KeyboardHeight();
    DrawRectangleRounded((Rectangle){K.x, K.y, w, h}, 0.06f, 8, PANEL);
    DrawRectangleRoundedLinesEx((Rectangle){K.x, K.y, w, h}, 0.06f, 8, 2, EDGE);

    // the text field (passwords as dots; the last character shows for a moment; L3/R3 shows it all)
    Rectangle f = {K.x + PAD, K.y + PAD, w - 2 * PAD, FIELD};
    DrawRectangleRounded(f, 0.25f, 6, FIELD_BG);
    char shown[MAX_TEXT];
    size_t n = strlen(K.text);
    bool hide = (K.flags & R36_KEYBOARD_PASSWORD) && !(K.flags & KB_SHOWN);
    for (size_t i = 0; i < n; i++) shown[i] = hide && !((int)i == K.caret - 1 && K.revealFor > 0) ? '*' : K.text[i];
    shown[n] = 0;
    int maxChars = (int)(f.width - 20) / TEXT;   // it scrolls to keep the cursor in view
    if (K.caret < K.view) K.view = K.caret;
    if (K.caret > K.view + maxChars) K.view = K.caret - maxChars;
    if (K.view > 0 && (int)n - K.view < maxChars) K.view = (int)n > maxChars ? (int)n - maxChars : 0;
    char visible[MAX_TEXT];
    snprintf(visible, sizeof visible, "%.*s", maxChars, shown + K.view);
    float tx = f.x + 8, ty = f.y + (FIELD - TEXT) / 2.0f;
    DrawText(visible, (int)tx, (int)ty, TEXT, INK);
    if (fmodf(K.blink, 1.0f) < 0.6f) DrawRectangle((int)tx + (K.caret - K.view) * TEXT - 1, (int)ty - 2, 3, TEXT + 4, LIT);

    // the keys
    const Row *rows = Layer();
    float top = f.y + FIELD + 2 * GAP;
    for (int ri = 0; ri < ROWS; ri++) {
        const Row *r = &rows[ri];
        int sel = ri == K.row ? KeyAt(r, K.col) : -1;
        for (int i = 0; i < r->count; i++) {
            const Key *k = &r->keys[i];
            Rectangle kr = KeyRect(r, ri, i);
            bool lit = i == sel;
            Color bg = lit ? LIT : k->kind == K_CHAR ? KEYC : KEY_SPECIAL, ink = lit ? (Color){30, 24, 10, 255} : INK;
            DrawRectangleRounded(kr, 0.25f, 6, bg);
            Vector2 c = {kr.x + kr.width / 2, kr.y + kr.height / 2};
            char label[2] = {k->ch, 0};
            switch (k->kind) {
                case K_CHAR:
                    if ((K.shift || K.caps) && label[0] >= 'a' && label[0] <= 'z') label[0] = (char)(label[0] - 32);
                    Centered(label, c.x, c.y, TEXT, ink);
                    break;
                case K_SHIFT: ShiftIcon((Vector2){c.x, c.y + 2}, 8, K.shift || K.caps ? (lit ? ink : LIT) : ink, K.caps); break;
                case K_DELETE: DeleteIcon(c, 8, ink); break;
                case K_LAYER: Centered(K.symbols ? "abc" : "#+=", c.x, c.y, TEXT, ink); break;
                case K_SPACE: Centered("space", c.x, c.y, k->span >= 4 ? TEXT : 8, ink); break;
                case K_OK: Centered("OK", c.x, c.y, TEXT, ink); break;
            }
        }
    }
    if (K.flags & R36_KEYBOARD_NO_HINTS) return;
    float hy = top + ROWS * (KEY + GAP) - GAP + PAD + 8;   // the glyphs stick out 6 px above the text
    R36DrawHint("{B} delete {X} shift", K.x + PAD, hy, TEXT, DIM);
    R36DrawHint("{Y} space {START} OK", K.x + PAD, hy + HINT_LINE, TEXT, DIM);
    R36DrawHint("{SELECT} cancel", K.x + PAD, hy + 2 * HINT_LINE, TEXT, DIM);
}
