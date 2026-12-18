// tilemap.c - maps made with the Tiled editor, saved as JSON (.tmj / .json; tilesets embedded or as .tsj).
// Tile layers become R36TileLayer objects (drawn and collided in objects2d.c and scenery2d.c); object layers and custom
// properties are read with R36MapObjects and R36Prop*.
#include "world2d_internal.h"
#include "cJSON.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct MapEntry {
    TilemapImpl *map;
    cJSON *json;            // kept: custom properties point into it
    cJSON **extra;          // external tilesets
    int extraCount;
} MapEntry;

static MapEntry *maps;
static int mapCount;

static const char *Str(const cJSON *o, const char *key, const char *fallback) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : fallback;
}

static double Num(const cJSON *o, const char *key, double fallback) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : fallback;
}

static void Folder(const char *path, char *out, size_t size) {
    snprintf(out, size, "%s", path);
    char *slash = strrchr(out, '/');
    if (slash) slash[1] = 0;
    else out[0] = 0;
}

static cJSON *LoadJson(const char *path) {
    char *text = LoadFileText(path);
    if (!text) return NULL;
    cJSON *j = cJSON_Parse(text);
    UnloadFileText(text);
    return j;
}

// Custom properties are an array of {name, type, value}.
static const cJSON *Prop(const void *props, const char *name) {
    const cJSON *arr = props;
    const cJSON *p;
    if (!cJSON_IsArray(arr)) return NULL;
    cJSON_ArrayForEach(p, arr) {
        if (strcmp(Str(p, "name", ""), name) == 0) return cJSON_GetObjectItemCaseSensitive(p, "value");
    }
    return NULL;
}

const char *R36PropName(const void *props, int index) {
    const cJSON *p = cJSON_IsArray((const cJSON *)props) ? cJSON_GetArrayItem((const cJSON *)props, index) : NULL;
    return p ? Str(p, "name", NULL) : NULL;
}

const char *R36PropType(const void *props, const char *name) {
    const cJSON *arr = props, *p;
    if (!cJSON_IsArray(arr)) return NULL;
    cJSON_ArrayForEach(p, arr) {
        if (strcmp(Str(p, "name", ""), name) == 0) return Str(p, "type", "string");
    }
    return NULL;
}

const char *R36PropString(const void *props, const char *name, const char *fallback) {
    const cJSON *v = Prop(props, name);
    return cJSON_IsString(v) ? v->valuestring : fallback;
}

int R36PropInt(const void *props, const char *name, int fallback) {
    const cJSON *v = Prop(props, name);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : cJSON_IsBool(v) ? cJSON_IsTrue(v) : fallback;
}

float R36PropFloat(const void *props, const char *name, float fallback) {
    const cJSON *v = Prop(props, name);
    return cJSON_IsNumber(v) ? (float)v->valuedouble : fallback;
}

bool R36PropBool(const void *props, const char *name, bool fallback) {
    const cJSON *v = Prop(props, name);
    if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
    if (cJSON_IsNumber(v)) return v->valuedouble != 0;
    if (cJSON_IsString(v)) return strcmp(v->valuestring, "true") == 0;
    return fallback;
}

static bool LoadTileset(Tileset *ts, const cJSON *j, const char *folder) {
    ts->tileW = (int)Num(j, "tilewidth", 0);
    ts->tileH = (int)Num(j, "tileheight", 0);
    ts->count = (int)Num(j, "tilecount", 0);
    ts->columns = (int)Num(j, "columns", 0);
    ts->margin = (int)Num(j, "margin", 0);
    ts->spacing = (int)Num(j, "spacing", 0);
    if (ts->tileW <= 0 || ts->tileH <= 0) {   // (the sizes divide below)
        R36Log("2d: tileset '%s' has no tile size (tilewidth, tileheight)", Str(j, "name", "?"));
        return false;
    }
    const char *image = Str(j, "image", NULL);
    if (!image) {
        R36Log("2d: tileset '%s' has no single image (image collections are not supported)", Str(j, "name", "?"));
        return false;
    }
    char path[512];
    snprintf(path, sizeof path, "%s%s", folder, image);
    Image img = LoadImage(path);
    if (!img.data) {
        R36Log("2d: cannot load tileset image %s", path);
        return false;
    }
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (ts->columns <= 0) ts->columns = (img.width - 2 * ts->margin + ts->spacing) / (ts->tileW + ts->spacing);
    if (ts->columns < 1) ts->columns = 1;
    if (ts->count <= 0) ts->count = ts->columns * ((img.height - 2 * ts->margin + ts->spacing) / (ts->tileH + ts->spacing));
    ts->opaque = calloc((size_t)ts->count, 1);
    ts->collides = calloc((size_t)ts->count, 1);
    ts->shapes = calloc((size_t)ts->count, sizeof(void *));
    const unsigned char *px = img.data;
    for (int t = 0; t < ts->count; t++) {   // a tile is opaque when every pixel is
        int sx = ts->margin + (t % ts->columns) * (ts->tileW + ts->spacing);
        int sy = ts->margin + (t / ts->columns) * (ts->tileH + ts->spacing);
        bool opaque = sx + ts->tileW <= img.width && sy + ts->tileH <= img.height;
        for (int y = 0; y < ts->tileH && opaque; y++)
            for (int x = 0; x < ts->tileW && opaque; x++) opaque = px[((sy + y) * img.width + sx + x) * 4 + 3] == 255;
        ts->opaque[t] = opaque;
    }
    const cJSON *tiles = cJSON_GetObjectItemCaseSensitive(j, "tiles"), *tile;
    cJSON_ArrayForEach(tile, tiles) {
        int id = (int)Num(tile, "id", -1);
        if (id < 0 || id >= ts->count) continue;
        ts->collides[id] = R36PropBool(cJSON_GetObjectItemCaseSensitive(tile, "properties"), "collides", false);
        // Shapes drawn in Tiled's tile collision editor (the map's JSON stays loaded: they point into it).
        const cJSON *group = cJSON_GetObjectItemCaseSensitive(tile, "objectgroup");
        const cJSON *objects = cJSON_GetObjectItemCaseSensitive(group, "objects");
        if (cJSON_GetArraySize(objects) > 0) ts->shapes[id] = objects;
    }
    if (IsWindowReady()) {
        ImageAlphaPremultiply(&img);
        ts->texture = LoadTextureFromImage(img);
        SetTextureFilter(ts->texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    } else {   // no window (tests): collisions only
        ts->texture = (Texture2D){0, img.width, img.height, 1, img.format};
    }
    UnloadImage(img);
    return true;
}

// Tile data: a plain array, or base64 (uncompressed or zlib).
static int *ReadTileData(const cJSON *layer, int count) {
    int *gids = calloc((size_t)count, sizeof(int));
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(layer, "data");
    if (cJSON_IsArray(data)) {
        int i = 0;
        const cJSON *v;
        cJSON_ArrayForEach(v, data) {
            if (i < count) gids[i++] = (int)(unsigned int)v->valuedouble;
        }
        return gids;
    }
    if (cJSON_IsString(data)) {
        int len = 0;
        unsigned char *raw = DecodeDataBase64(data->valuestring, &len);
        unsigned char *bytes = raw;
        const char *comp = Str(layer, "compression", "");
        if (strcmp(comp, "zlib") == 0 && raw && len > 6) {
            int outLen = 0;
            bytes = DecompressData(raw + 2, len - 6, &outLen);   // zlib = 2-byte header + deflate + 4-byte checksum
            len = outLen;
        } else if (comp[0]) {
            R36Log("2d: tile layer '%s': compression '%s' is not supported (use CSV or zlib)", Str(layer, "name", "?"), comp);
            len = 0;
        }
        for (int i = 0; i < count && (i + 1) * 4 <= len; i++)
            gids[i] = (int)((unsigned)bytes[i * 4] | (unsigned)bytes[i * 4 + 1] << 8 | (unsigned)bytes[i * 4 + 2] << 16 | (unsigned)bytes[i * 4 + 3] << 24);
        if (bytes != raw) MemFree(bytes);
        MemFree(raw);
    }
    return gids;
}

static void ReadLayers(TilemapImpl *m, const cJSON *layers, float ox, float oy) {
    const cJSON *l;
    cJSON_ArrayForEach(l, layers) {
        const char *type = Str(l, "type", "");
        float lx = ox + (float)Num(l, "offsetx", 0), ly = oy + (float)Num(l, "offsety", 0);
        if (strcmp(type, "group") == 0) {
            ReadLayers(m, cJSON_GetObjectItemCaseSensitive(l, "layers"), lx, ly);
        } else if (strcmp(type, "tilelayer") == 0) {
            if (cJSON_GetObjectItemCaseSensitive(l, "chunks")) {
                R36Log("2d: tile layer '%s' is from an infinite map: turn off Map > Infinite in Tiled", Str(l, "name", "?"));
                continue;
            }
            m->layers = realloc(m->layers, sizeof(TileLayerData) * (size_t)(m->layerCount + 1));
            TileLayerData *d = &m->layers[m->layerCount++];
            memset(d, 0, sizeof *d);
            snprintf(d->name, sizeof d->name, "%s", Str(l, "name", ""));
            d->gids = ReadTileData(l, m->pub.width * m->pub.height);
            d->offsetX = lx;
            d->offsetY = ly;
            d->opacity = (float)Num(l, "opacity", 1);
            d->visible = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(l, "visible"));
        } else if (strcmp(type, "objectgroup") == 0) {
            m->objectLayers = realloc(m->objectLayers, sizeof(ObjectLayerData) * (size_t)(m->objectLayerCount + 1));
            ObjectLayerData *d = &m->objectLayers[m->objectLayerCount++];
            memset(d, 0, sizeof *d);
            snprintf(d->name, sizeof d->name, "%s", Str(l, "name", ""));
            const cJSON *objects = cJSON_GetObjectItemCaseSensitive(l, "objects"), *o;
            d->objects = calloc((size_t)cJSON_GetArraySize(objects) + 1, sizeof(R36MapObject));
            cJSON_ArrayForEach(o, objects) {
                R36MapObject *mo = &d->objects[d->count++];
                snprintf(mo->name, sizeof mo->name, "%s", Str(o, "name", ""));
                const char *cls = Str(o, "class", "");
                snprintf(mo->className, sizeof mo->className, "%s", cls[0] ? cls : Str(o, "type", ""));
                mo->x = lx + (float)Num(o, "x", 0);
                mo->y = ly + (float)Num(o, "y", 0);
                mo->width = (float)Num(o, "width", 0);
                mo->height = (float)Num(o, "height", 0);
                mo->id = (int)Num(o, "id", 0);
                mo->props = cJSON_GetObjectItemCaseSensitive(o, "properties");
                if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "point"))) mo->shape = R36_SHAPE_POINT;
                else if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ellipse"))) mo->shape = R36_SHAPE_ELLIPSE;
                else if (cJSON_GetObjectItemCaseSensitive(o, "polygon") || cJSON_GetObjectItemCaseSensitive(o, "polyline"))
                    mo->shape = R36_SHAPE_POLYGON;
                // Tiled turns an object around its origin: the top-left, or the bottom-left for tile objects
                // (gid). Keep the box around the turned object's centre, so x + width/2 is the centre either way.
                mo->rotation = (float)Num(o, "rotation", 0);
                if (mo->shape == R36_SHAPE_RECT || mo->shape == R36_SHAPE_ELLIPSE) {
                    float a = mo->rotation * DEG2RAD, c = cosf(a), s = sinf(a);
                    float hx = mo->width / 2, hy = Num(o, "gid", 0) > 0 ? -mo->height / 2 : mo->height / 2;
                    float cx = mo->x + hx * c - hy * s, cy = mo->y + hx * s + hy * c;
                    mo->x = cx - mo->width / 2;
                    mo->y = cy - mo->height / 2;
                }
            }
        }
    }
}

R36Tilemap *R36LoadTilemap(const char *path) {
    cJSON *j = LoadJson(path);
    if (!j) {
        R36Log("2d: cannot load the map %s (save it from Tiled as JSON: .tmj)", path);
        return NULL;
    }
    if (strcmp(Str(j, "orientation", "orthogonal"), "orthogonal") != 0)
        R36Log("2d: %s: only orthogonal maps are supported", path);
    char folder[512];
    Folder(path, folder, sizeof folder);
    TilemapImpl *m = calloc(1, sizeof *m);
    m->pub.width = (int)Num(j, "width", 0);
    m->pub.height = (int)Num(j, "height", 0);
    m->pub.tileWidth = (int)Num(j, "tilewidth", 32);
    m->pub.tileHeight = (int)Num(j, "tileheight", 32);
    m->pub.widthPixels = (float)(m->pub.width * m->pub.tileWidth);
    m->pub.heightPixels = (float)(m->pub.height * m->pub.tileHeight);
    maps = realloc(maps, sizeof(MapEntry) * (size_t)(mapCount + 1));
    MapEntry *e = &maps[mapCount++];
    memset(e, 0, sizeof *e);
    e->map = m;
    e->json = j;
    const cJSON *tilesets = cJSON_GetObjectItemCaseSensitive(j, "tilesets"), *t;
    m->tilesets = calloc((size_t)cJSON_GetArraySize(tilesets) + 1, sizeof(Tileset));
    cJSON_ArrayForEach(t, tilesets) {
        Tileset *ts = &m->tilesets[m->tilesetCount];
        ts->firstGid = (int)Num(t, "firstgid", 1);
        const char *source = Str(t, "source", NULL);
        bool ok;
        if (source) {
            char tpath[512], tfolder[512];
            snprintf(tpath, sizeof tpath, "%s%s", folder, source);
            if (strstr(source, ".tsx")) {
                R36Log("2d: tileset %s is XML: in Tiled, export it as JSON (.tsj) or embed it in the map", source);
                continue;
            }
            cJSON *tj = LoadJson(tpath);
            if (!tj) {
                R36Log("2d: cannot load tileset %s", tpath);
                continue;
            }
            e->extra = realloc(e->extra, sizeof(cJSON *) * (size_t)(e->extraCount + 1));
            e->extra[e->extraCount++] = tj;
            Folder(tpath, tfolder, sizeof tfolder);
            ok = LoadTileset(ts, tj, tfolder);
        } else {
            ok = LoadTileset(ts, t, folder);
        }
        if (ok) m->tilesetCount++;
    }
    ReadLayers(m, cJSON_GetObjectItemCaseSensitive(j, "layers"), 0, 0);
    R36Log("2d: map %s: %dx%d tiles, %d tile layers, %d object layers", path, m->pub.width, m->pub.height, m->layerCount,
           m->objectLayerCount);
    return &m->pub;
}

const Tileset *TilesetFor(const TilemapImpl *m, int gid, int *local) {
    const Tileset *best = NULL;
    for (int i = 0; i < m->tilesetCount; i++)
        if (m->tilesets[i].firstGid <= gid && (!best || m->tilesets[i].firstGid > best->firstGid)) best = &m->tilesets[i];
    if (!best) return NULL;
    *local = gid - best->firstGid;
    return *local < best->count ? best : NULL;
}

bool TileCollides(const TileLayerImpl *l, int gid) {
    gid = (int)((unsigned)gid & GID_MASK);
    if (gid == 0) return false;
    if (l->collideAll) return true;
    int local;
    const Tileset *ts = TilesetFor((const TilemapImpl *)l->pub.map, gid, &local);
    return ts && ts->collides[local];
}

// A map freed by a scene start leaves its empty shell behind (a few bytes), so a game that kept the pointer gets one
// clear line instead of reading freed memory. The shells are NEVER freed (not even by TilemapsReset), on purpose:
// freeing them would turn that check into a use after free. (LeakSanitizer would list them if leak checks are on.)
static bool Stale(const R36Tilemap *mp, const char *fn) {
    if (!mp || !((const TilemapImpl *)mp)->dead) return false;
    R36Log("2d: %s: this map was loaded before the scene started: load it in the scene's create", fn);
    return true;
}

R36TileLayer *R36AddTileLayer(R36Tilemap *mp, const char *name) {
    TilemapImpl *m = (TilemapImpl *)mp;
    if (!m || Stale(mp, "R36AddTileLayer")) return NULL;
    if (!name) {
        R36Log("2d: R36AddTileLayer: no layer name");
        return NULL;
    }
    for (int i = 0; i < m->layerCount; i++) {
        TileLayerData *d = &m->layers[i];
        if (strcmp(d->name, name) != 0) continue;
        TileLayerImpl *l = World2DNewObject(K_TILELAYER, sizeof(TileLayerImpl));
        l->pub.map = mp;
        l->pub.x = d->offsetX;
        l->pub.y = d->offsetY;
        l->pub.alpha = d->opacity;
        l->pub.visible = d->visible;
        size_t n = (size_t)(mp->width * mp->height);
        l->gids = malloc(n * sizeof(int));
        memcpy(l->gids, d->gids, n * sizeof(int));
        World2DTileLayerCreated(l);
        return &l->pub;
    }
    R36Log("2d: R36AddTileLayer: the map has no tile layer '%s'", name);
    return NULL;
}

bool R36TileSolid(const R36TileLayer *lp, int col, int row) {
    const TileLayerImpl *l = (const TileLayerImpl *)lp;
    if (!l || col < 0 || row < 0 || col >= lp->map->width || row >= lp->map->height) return false;
    return TileCollides(l, l->gids[row * lp->map->width + col]);
}

// A point of a tile shape, with the tile's flips (diagonal first, as Tiled applies them).
static Vector2 FlipPoint(float x, float y, unsigned gid, float w, float h) {
    if (gid & GID_FLIP_D) {
        float t = x;
        x = y;
        y = t;
    }
    if (gid & GID_FLIP_H) x = w - x;
    if (gid & GID_FLIP_V) y = h - y;
    return (Vector2){x, y};
}

int R36TileShapes(const R36TileLayer *lp, int col, int row, R36TileShape *out, int max) {
    const TileLayerImpl *l = (const TileLayerImpl *)lp;
    if (!l || col < 0 || row < 0 || col >= lp->map->width || row >= lp->map->height) return 0;
    const unsigned gid = (unsigned)l->gids[row * lp->map->width + col];
    int local;
    const Tileset *ts = TilesetFor((const TilemapImpl *)lp->map, (int)(gid & GID_MASK), &local);
    if (!ts || !ts->shapes || !ts->shapes[local]) return 0;
    const float w = (float)ts->tileW, h = (float)ts->tileH;
    int n = 0;
    const cJSON *o;
    cJSON_ArrayForEach(o, (const cJSON *)ts->shapes[local]) {
        if (n >= max) break;
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "point"))) continue;
        if (Num(o, "rotation", 0) != 0) R36Log("2d: a rotated tile collision shape is used unrotated (tile %d)", local);
        R36TileShape *s = &out[n];
        memset(s, 0, sizeof *s);
        const float x = (float)Num(o, "x", 0), y = (float)Num(o, "y", 0);
        const cJSON *poly = cJSON_GetObjectItemCaseSensitive(o, "polygon"), *p;
        if (cJSON_IsArray(poly)) {
            s->shape = R36_SHAPE_POLYGON;
            cJSON_ArrayForEach(p, poly) {
                if (s->pointCount >= R36_TILE_SHAPE_POINTS) break;
                s->points[s->pointCount++] = FlipPoint(x + (float)Num(p, "x", 0), y + (float)Num(p, "y", 0), gid, w, h);
            }
            if (s->pointCount < 3) continue;
        } else {
            s->shape = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ellipse")) ? R36_SHAPE_ELLIPSE : R36_SHAPE_RECT;
            const float ow = (float)Num(o, "width", 0), oh = (float)Num(o, "height", 0);
            if (ow <= 0 || oh <= 0) continue;
            s->pointCount = 4;
            s->points[0] = FlipPoint(x, y, gid, w, h);
            s->points[1] = FlipPoint(x + ow, y, gid, w, h);
            s->points[2] = FlipPoint(x + ow, y + oh, gid, w, h);
            s->points[3] = FlipPoint(x, y + oh, gid, w, h);
        }
        float x0 = s->points[0].x, y0 = s->points[0].y, x1 = x0, y1 = y0;
        for (int i = 1; i < s->pointCount; i++) {
            x0 = fminf(x0, s->points[i].x), x1 = fmaxf(x1, s->points[i].x);
            y0 = fminf(y0, s->points[i].y), y1 = fmaxf(y1, s->points[i].y);
        }
        s->x = x0, s->y = y0, s->width = x1 - x0, s->height = y1 - y0;
        if (s->shape != R36_SHAPE_POLYGON) s->pointCount = 0;
        n++;
    }
    return n;
}

void R36SetTileCollision(R36TileLayer *l, bool all) { if (l) ((TileLayerImpl *)l)->collideAll = all; }

int R36GetTile(const R36TileLayer *lp, int col, int row) {
    const TileLayerImpl *l = (const TileLayerImpl *)lp;
    if (!l || col < 0 || row < 0 || col >= lp->map->width || row >= lp->map->height) return 0;
    return (int)((unsigned)l->gids[row * lp->map->width + col] & GID_MASK);
}

void R36SetTile(R36TileLayer *lp, int col, int row, int tile) {
    TileLayerImpl *l = (TileLayerImpl *)lp;
    if (!l || col < 0 || row < 0 || col >= lp->map->width || row >= lp->map->height) return;
    l->gids[row * lp->map->width + col] = tile;
    World2DTileChanged(l, col, row);
}

int R36TileAt(const R36TileLayer *lp, float x, float y) {
    if (!lp) return 0;
    return R36GetTile(lp, (int)floorf((x - lp->x) / lp->map->tileWidth), (int)floorf((y - lp->y) / lp->map->tileHeight));
}

int R36MapObjects(const R36Tilemap *mp, const char *layerName, R36MapObject *out, int max) {
    const TilemapImpl *m = (const TilemapImpl *)mp;
    if (!m || Stale(mp, "R36MapObjects")) return 0;
    if (!layerName) {
        R36Log("2d: R36MapObjects: no layer name");
        return 0;
    }
    for (int i = 0; i < m->objectLayerCount; i++) {
        if (strcmp(m->objectLayers[i].name, layerName) != 0) continue;
        int n = m->objectLayers[i].count < max ? m->objectLayers[i].count : max;
        if (out) memcpy(out, m->objectLayers[i].objects, sizeof(R36MapObject) * (size_t)n);
        return n;
    }
    R36Log("2d: R36MapObjects: the map has no object layer '%s'", layerName);
    return 0;
}

bool R36FindMapObject(const R36Tilemap *mp, const char *name, R36MapObject *out) {
    const TilemapImpl *m = (const TilemapImpl *)mp;
    if (Stale(mp, "R36FindMapObject")) return false;
    for (int i = 0; m && i < m->objectLayerCount; i++)
        for (int k = 0; k < m->objectLayers[i].count; k++)
            if (strcmp(m->objectLayers[i].objects[k].name, name) == 0) {
                if (out) *out = m->objectLayers[i].objects[k];
                return true;
            }
    return false;
}

const void *R36MapProps(const R36Tilemap *mp) {
    if (Stale(mp, "R36MapProps")) return NULL;
    for (int i = 0; i < mapCount; i++)
        if (&maps[i].map->pub == mp) return cJSON_GetObjectItemCaseSensitive(maps[i].json, "properties");
    return NULL;
}

void TilemapFree(TilemapImpl *m) {
    for (int i = 0; i < m->tilesetCount; i++) {
        if (m->tilesets[i].texture.id) UnloadTexture(m->tilesets[i].texture);
        free(m->tilesets[i].opaque);
        free(m->tilesets[i].collides);
        free(m->tilesets[i].shapes);
    }
    for (int i = 0; i < m->layerCount; i++) free(m->layers[i].gids);
    for (int i = 0; i < m->objectLayerCount; i++) free(m->objectLayers[i].objects);
    free(m->tilesets);
    free(m->layers);
    free(m->objectLayers);
}

// Maps belong to the scene that loaded them. Only their contents are freed: the shell stays, marked dead.
void TilemapsClear(void) {
    for (int i = 0; i < mapCount; i++) {
        TilemapFree(maps[i].map);
        memset(maps[i].map, 0, sizeof *maps[i].map);
        maps[i].map->dead = true;
        cJSON_Delete(maps[i].json);
        for (int k = 0; k < maps[i].extraCount; k++) cJSON_Delete(maps[i].extra[k]);
        free(maps[i].extra);
    }
    mapCount = 0;
}

void TilemapsReset(void) {
    TilemapsClear();
    free(maps);
    maps = NULL;
}
