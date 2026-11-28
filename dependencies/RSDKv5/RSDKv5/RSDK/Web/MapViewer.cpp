// sonicmania-mobile: level map viewer support for the web build (web/map.html).
// Everything is rendered in the user's browser from their own Data.rsdk.
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <string>

using namespace RSDK;

static char webLayerNames[LAYER_COUNT][0x40];
static char webClassNames[OBJECT_COUNT][0x40];

void WebMap_SetLayerName(int32 layer, const char *name)
{
    if (layer >= 0 && layer < LAYER_COUNT)
        snprintf(webLayerNames[layer], sizeof(webLayerNames[layer]), "%s", name);
}

void WebMap_SetClassName(int32 classID, const char *name)
{
    if (classID >= 0 && classID < OBJECT_COUNT)
        snprintf(webClassNames[classID], sizeof(webClassNames[classID]), "%s", name);
}

static std::string webJson;

static void JsonStr(std::string &s, const char *v)
{
    s += '"';
    for (const char *c = v; *c; ++c) {
        if (*c == '"' || *c == '\\')
            s += '\\';
        if ((uint8)*c >= 0x20)
            s += *c;
    }
    s += '"';
}

extern "C" {

// engine booted and scene list available
EMSCRIPTEN_KEEPALIVE int web_map_ready() { return engine.initialized && sceneInfo.listData && sceneInfo.categoryCount > 0; }

// silence music/sfx in the viewer
EMSCRIPTEN_KEEPALIVE void web_map_mute()
{
    engine.streamVolume  = 0;
    engine.soundFXVolume = 0;
}

EMSCRIPTEN_KEEPALIVE const char *web_map_scenes()
{
    webJson = "[";
    for (int32 c = 0; c < sceneInfo.categoryCount; ++c) {
        SceneListInfo *cat = &sceneInfo.listCategory[c];
        if (c)
            webJson += ',';
        webJson += "{\"name\":";
        JsonStr(webJson, cat->name);
        webJson += ",\"scenes\":[";
        for (int32 s = cat->sceneOffsetStart; s < cat->sceneOffsetEnd; ++s) {
            SceneListEntry *e = &sceneInfo.listData[s];
            if (s != cat->sceneOffsetStart)
                webJson += ',';
            webJson += "{\"name\":";
            JsonStr(webJson, e->name);
            webJson += ",\"folder\":";
            JsonStr(webJson, e->folder);
            webJson += ",\"id\":";
            JsonStr(webJson, e->id);
            webJson += ",\"pos\":" + std::to_string(s - cat->sceneOffsetStart);
#if RETRO_REV02
            webJson += ",\"filter\":" + std::to_string(e->filter);
#endif
            webJson += '}';
        }
        webJson += "]}";
    }
    webJson += ']';
    return webJson.c_str();
}

static int32 webLoading = 0;

EMSCRIPTEN_KEEPALIVE void web_map_load(int32 category, int32 pos)
{
    if (category < 0 || category >= sceneInfo.categoryCount)
        return;
    SceneListInfo *cat = &sceneInfo.listCategory[category];
    if (pos < 0 || cat->sceneOffsetStart + pos >= cat->sceneOffsetEnd)
        return;
    sceneInfo.activeCategory = category;
    sceneInfo.listPos        = cat->sceneOffsetStart + pos;
    for (int32 l = 0; l < LAYER_COUNT; ++l) webLayerNames[l][0] = 0;
    webLoading = 1;
    LoadScene(); // sets ENGINESTATE_LOAD; the main loop does the work
}

// 0 = loading, 1 = loaded (scene is then frozen so objects stop moving)
EMSCRIPTEN_KEEPALIVE int web_map_status()
{
    if (!webLoading)
        return 1;
    if ((sceneInfo.state & 0x3) == ENGINESTATE_LOAD)
        return 0;
    if (webLoading++ < 3) // let a couple of frames run so StageLoad palettes settle
        return 0;
    sceneInfo.state = ENGINESTATE_FROZEN;
    webLoading      = 0;
    return 1;
}

EMSCRIPTEN_KEEPALIVE const char *web_map_info()
{
    webJson = "{\"layers\":[";
    bool first = true;
    for (int32 l = 0; l < LAYER_COUNT; ++l) {
        TileLayer *layer = &tileLayers[l];
        if (!layer->layout || !layer->xsize || !layer->ysize)
            continue;
        if (!first)
            webJson += ',';
        first = false;
        webJson += "{\"index\":" + std::to_string(l) + ",\"name\":";
        JsonStr(webJson, webLayerNames[l]);
        webJson += ",\"type\":" + std::to_string(layer->type) + ",\"drawGroup\":" + std::to_string(layer->drawGroup[0])
                   + ",\"w\":" + std::to_string(layer->xsize) + ",\"h\":" + std::to_string(layer->ysize) + '}';
    }
    webJson += "],\"objects\":[";
    first = true;
    for (int32 e = RESERVE_ENTITY_COUNT; e < RESERVE_ENTITY_COUNT + SCENEENTITY_COUNT; ++e) {
        EntityBase *ent = &objectEntityList[e];
        if (!ent->classID)
            continue;
        int32 global = stageObjectIDs[ent->classID];
        const char *name = (global >= 0 && global < OBJECT_COUNT) ? webClassNames[global] : "";
        if (!first)
            webJson += ',';
        first = false;
        webJson += "[";
        JsonStr(webJson, name);
        webJson += "," + std::to_string(ent->position.x >> 16) + "," + std::to_string(ent->position.y >> 16) + "]";
    }
    webJson += "]}";
    return webJson.c_str();
}

// Render a w x h pixel region of a tile layer (pixel coords) into out (RGBA8888).
// Transparent pixels are written as 0.
EMSCRIPTEN_KEEPALIVE void web_map_render(int32 layerID, int32 px, int32 py, int32 w, int32 h, uint32 *out)
{
    memset(out, 0, sizeof(uint32) * w * h);
    if (layerID < 0 || layerID >= LAYER_COUNT)
        return;
    TileLayer *layer = &tileLayers[layerID];
    if (!layer->layout)
        return;

    uint32 pal[PALETTE_BANK_SIZE];
    for (int32 i = 0; i < PALETTE_BANK_SIZE; ++i) {
        uint16 c = fullPalette[0][i];
        uint32 r = ((c >> 11) & 0x1F) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
        pal[i] = 0xFF000000u | (b << 16) | (g << 8) | r; // little-endian RGBA bytes
    }

    for (int32 y = 0; y < h; ++y) {
        int32 wy = py + y;
        if (wy < 0 || wy >= layer->ysize * TILE_SIZE)
            continue;
        int32 ty = wy >> 4, iy = wy & 0xF;
        for (int32 x = 0; x < w; ++x) {
            int32 wx = px + x;
            if (wx < 0 || wx >= layer->xsize * TILE_SIZE)
                continue;
            uint16 tile = layer->layout[(wx >> 4) + (ty << layer->widthShift)];
            if (tile == 0xFFFF)
                continue;
            int32 flip = (tile >> 10) & 3;
            uint8 idx  = tilesetPixels[TILE_DATASIZE * (tile & 0x3FF) + (TILE_COUNT * TILE_DATASIZE) * flip + (iy << 4) + (wx & 0xF)];
            if (idx)
                out[x + y * w] = pal[idx];
        }
    }
}

} // extern "C"
#endif
