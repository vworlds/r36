// world2d_internal.h - shared between world2d.c (objects, update, drawing) and tilemap.c (Tiled maps).
#ifndef R36_WORLD2D_INTERNAL_H
#define R36_WORLD2D_INTERNAL_H

#include "r36_internal.h"

#include <stdbool.h>
#include <stddef.h>

enum { K_SPRITE = 1, K_TEXT, K_LAYER, K_DRAWING, K_TILELAYER, K_EMITTER, K_GROUP };

typedef struct R36Object {
    R36_OBJECT_FIELDS;
} R36Object;

// Every object is allocated with this header in front of it (the public struct follows).
typedef struct ObjHeader {
    size_t size;        // of the public struct plus its private part
    long seq;           // order added (equal depths keep it)
    bool destroyed;
} ObjHeader;

#define HEADER(o) ((ObjHeader *)((char *)(o) - sizeof(ObjHeader)))

void *World2DNewObject(int kind, size_t size);   // zeroed, with the common defaults, added to the world

// Tilemaps (tilemap.c)
typedef struct Tileset {
    int firstGid, count, columns, tileW, tileH, margin, spacing;
    Texture2D texture;          // premultiplied alpha
    unsigned char *opaque;      // per tile: every pixel opaque (drawn in the solid pass)
    unsigned char *collides;    // per tile: custom property collides = true
    const void **shapes;           // per tile: its collision shapes (Tiled's objectgroup objects), or NULL
} Tileset;

typedef struct TileLayerData {
    char name[64];
    int *gids;                  // width * height, with Tiled's flip bits
    float offsetX, offsetY, opacity;
    bool visible;
} TileLayerData;

typedef struct ObjectLayerData {
    char name[64];
    R36MapObject *objects;
    int count;
} ObjectLayerData;

typedef struct TilemapImpl {
    R36Tilemap pub;
    bool dead;                  // freed by a scene start; the empty shell stays so stale uses can be told
    Tileset *tilesets;
    int tilesetCount;
    TileLayerData *layers;
    int layerCount;
    ObjectLayerData *objectLayers;
    int objectLayerCount;
} TilemapImpl;

// Painted scenery (layers and tile layers) is cached in 256x256 pieces of 4x4 cells (world2d.c).
#define LAYER_TILE 256
#define LAYER_CELL 64
#define CELLS_PER_TILE (LAYER_TILE / LAYER_CELL)

typedef struct LayerTile {
    int slot;                   // where it is in the atlas pages (-1: none)
    unsigned char cell[CELLS_PER_TILE * CELLS_PER_TILE];   // 0 empty, 1 see-through, 2 solid, 3 background colour
    Color bg;                   // the camera's background when painted (cells of kind 3 are that colour)
    bool painted;
    long usedFrame;
} LayerTile;

typedef struct LayerCache {
    LayerTile *tiles;
    int nx, ny;
} LayerCache;

typedef struct TileLayerImpl {
    R36TileLayer pub;
    int *gids;                  // its own copy (R36SetTile changes it)
    bool collideAll;
    LayerCache cache;
} TileLayerImpl;

void World2DTileLayerCreated(TileLayerImpl *layer);
void World2DTileChanged(TileLayerImpl *layer, int col, int row);

#define GID_FLIP_H 0x80000000u
#define GID_FLIP_V 0x40000000u
#define GID_FLIP_D 0x20000000u
#define GID_MASK 0x1fffffffu

const Tileset *TilesetFor(const TilemapImpl *map, int gid, int *local);
bool TileCollides(const TileLayerImpl *layer, int gid);
void TilemapFree(TilemapImpl *map);
void TilemapsClear(void);

#endif
