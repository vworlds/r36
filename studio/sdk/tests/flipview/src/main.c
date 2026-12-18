// Flip view: the tile assets/flip.png (red top-left, green top-right, blue bottom-left, yellow bottom-right, a white
// nub on the left) in the 8 orientations Tiled can make. Row 1 (left to right): none, H, V, H+V, D, D+H, D+V, D+H+V.
// Row 3: the same tile unturned, for reference. Compare with the same map open in Tiled (assets/flip.tmj).
#include "r36.h"

#include <stddef.h>

static void Create(void) {
    R36Tilemap *map = R36LoadTilemap("assets/flip.tmj");
    R36AddTileLayer(map, "flips");
    R36MainCamera()->zoom = 4;
    R36MainCamera()->x = -384;
    R36MainCamera()->y = -360;
    R36MainCamera()->background = DARKGRAY;
}

static const R36Scene scene = {"flip", Create, NULL};
static void Init(void) { R36StartScene(&scene, NULL); }

int main(void) {
    return R36Run((R36Game){.title = "Flip test", .pixelArt = true, .init = Init});
}
