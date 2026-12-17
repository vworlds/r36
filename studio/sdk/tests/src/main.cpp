// Not a game: r36_game() needs one to build the SDK's tests (worlds_test.cpp).
#include "r36.h"

int main() {
    R36Run({.title = "SDK tests"});
    return 0;
}
