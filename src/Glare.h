#pragma once

// Destello de faros (corona nativa del juego) y niveles de intensidad.
// - Destello: corona FLARETYPE_HEADLIGHTS en cada faro; solo aparece cuando el faro
//   mira hacia la camara. El motor oculta la corona si hay obstaculo (LOSCheck).
// - Niveles: normal / media / intensa. Multiplican haz del piso, foco auxiliar y destello.
// - Valores en destello.ini (junto a ajustes.ini); se recarga al guardarlo.

#include <aml-psdk/game_sa/entity/Vehicle.h>
#include <aml-psdk/game_sa/entity/Camera.h>
#include <aml-psdk/game_sa/other/Coronas.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

#include "LightMode.h"
#include "Settings.h"

namespace vl {
namespace glare {

struct Level {
    float beam;
    float spot;
    float glare;
};

struct Config {
    int   enabled = 1;
    float size = 0.55f;
    float range = 40.0f;
    float minFacing = 0.35f;
    float brightness = 1.0f;
    // indices: 0 baja, 1 alta, 2 niebla, 3 amplia
    float modeGlare[4] = {0.40f, 0.75f, 0.35f, 0.55f};
    int   modeColor[4][3] = {{255, 245, 225}, {235, 245, 255}, {255, 215, 140}, {255, 240, 215}};
    // indices: 0 normal, 1 media, 2 intensa
    Level level[3] = {{1.00f, 1.00f, 1.00f}, {1.12f, 1.20f, 1.30f}, {1.25f, 1.40f, 1.60f}};
};

namespace detail {

inline Config& Cfg() { static Config c; return c; }
inline int& LevelIdx() { static int v = 0; return v; }
inline char* PathBuf() { static char p[640] = {}; return p; }
inline long long& Stamp() { static long long s = -2; return s; }
inline unsigned& Tick() { static unsigned t = 0; return t; }
inline RwTexture*& CustomTexture() { static RwTexture* t = nullptr; return t; }
inline bool& CustomTextureAttempted() { static bool v = false; return v; }

inline RwTexture* LoadCustomTexture(const char* path) {
    if (CustomTextureAttempted()) return CustomTexture();
    CustomTextureAttempted() = true;
    if (!path || !path[0]) return nullptr;
    int width = 0, height = 0, channels = 0;
    stbi_uc* pixels = stbi_load(path, &width, &height, &channels, 4);
    if (!pixels) return nullptr;
    if (width != 512 || height != 512) {
        stbi_image_free(pixels);
        return nullptr;
    }
    RwImage* image = RwImageCreate(width, height, 32);
    if (!image || !RwImageAllocatePixels(image) || !image->cpPixels || image->stride < width * 4) {
        if (image) RwImageDestroy(image);
        stbi_image_free(pixels);
        return nullptr;
    }
    for (int y = 0; y < height; ++y)
        std::memcpy(image->cpPixels + y * image->stride, pixels + y * width * 4, width * 4);
    stbi_image_free(pixels);
    CustomTexture() = TextureUtils::CreateFromImage(image, "destello_faro.png", rwFILTERLINEAR);
    RwImageDestroy(image);
    if (!CustomTexture() || !CustomTexture()->raster) {
        if (CustomTexture()) RwTextureDestroy(CustomTexture());
        CustomTexture() = nullptr;
    }
    return CustomTexture();
}

inline long long StampOf(const char* path) {
    struct stat st {};
    if (!path || !path[0] || stat(path, &st) != 0) return -1;
    return static_cast<long long>(st.st_mtime) * 1000003LL + static_cast<long long>(st.st_size);
}

inline void BuildPath(const char* settingsPath) {
    char* out = PathBuf();
    if (out[0] || !settingsPath || !settingsPath[0]) return;
    std::snprintf(out, 640, "%s", settingsPath);
    char* slash = std::strrchr(out, '/');
    if (slash) *(slash + 1) = '\0'; else out[0] = '\0';
    std::strncat(out, "destello.ini", 640 - std::strlen(out) - 1);
}

inline bool Apply(Config& c, const char* key, const char* val) {
    float f = 0.0f;
    if (!std::strcmp(key, "destello_color_baja") || !std::strcmp(key, "destello_color_alta") ||
        !std::strcmp(key, "destello_color_niebla") || !std::strcmp(key, "destello_color_amplia")) {
        static const char* const names[4] = {"baja", "alta", "niebla", "amplia"};
        for (int i = 0; i < 4; ++i) {
            char k[48];
            std::snprintf(k, sizeof(k), "destello_color_%s", names[i]);
            if (!std::strcmp(key, k)) return ParseColor(val, c.modeColor[i]);
        }
        return false;
    }
    if (!ParseFloat(val, f)) return false;
    if (!std::strcmp(key, "destello_activo"))  { c.enabled = (f >= 0.5f) ? 1 : 0; return true; }
    if (!std::strcmp(key, "destello_tamano"))  { c.size = Clamp(f, 0.05f, 3.0f); return true; }
    if (!std::strcmp(key, "destello_alcance")) { c.range = Clamp(f, 5.0f, 150.0f); return true; }
    if (!std::strcmp(key, "destello_angulo"))  { c.minFacing = Clamp(f, 0.0f, 0.95f); return true; }
    if (!std::strcmp(key, "destello_brillo"))  { c.brightness = Clamp(f, 0.0f, 4.0f); return true; }

    static const char* const modes[4] = {"baja", "alta", "niebla", "amplia"};
    for (int i = 0; i < 4; ++i) {
        char k[48];
        std::snprintf(k, sizeof(k), "%s_destello", modes[i]);
        if (!std::strcmp(key, k)) { c.modeGlare[i] = Clamp(f, 0.0f, 3.0f); return true; }
    }
    static const char* const levels[3] = {"normal", "media", "intensa"};
    for (int i = 0; i < 3; ++i) {
        char k[48];
        std::snprintf(k, sizeof(k), "nivel_%s_haz", levels[i]);
        if (!std::strcmp(key, k)) { c.level[i].beam = Clamp(f, 0.0f, 4.0f); return true; }
        std::snprintf(k, sizeof(k), "nivel_%s_foco", levels[i]);
        if (!std::strcmp(key, k)) { c.level[i].spot = Clamp(f, 0.0f, 4.0f); return true; }
        std::snprintf(k, sizeof(k), "nivel_%s_destello", levels[i]);
        if (!std::strcmp(key, k)) { c.level[i].glare = Clamp(f, 0.0f, 4.0f); return true; }
    }
    return false;
}

inline bool WriteDefault(const char* path, const Config& c) {
    FILE* f = std::fopen(path, "w");
    if (!f) return false;
    std::fprintf(f,
        "# DESTELLO DE FAROS Y NIVELES DE INTENSIDAD\n"
        "# Guarda el archivo y se aplica solo en el juego. Si algo queda mal, borralo y el mod\n"
        "# crea uno nuevo con los valores originales. Puedes usar 0.5 o 0,5.\n\n"
        "# ---------------- DESTELLO (resplandor al mirar los faros de frente) ----------------\n"
        "destello_activo = %d        # 0 = sin destello\n"
        "destello_tamano = %.2f      # tamano base del resplandor\n"
        "destello_alcance = %.0f      # distancia maxima en metros\n"
        "destello_angulo = %.2f      # 0.35 = visible hasta ~70 grados; sube el numero para que solo se vea de frente\n"
        "destello_brillo = %.2f      # multiplicador general (0 a 4)\n\n"
        "# Fuerza del destello en cada modo (0 = sin destello)\n"
        "baja_destello = %.2f\n"
        "alta_destello = %.2f\n"
        "niebla_destello = %.2f\n"
        "amplia_destello = %.2f\n\n"
        "# Color del destello (RGB 0 a 255)\n"
        "destello_color_baja = %d %d %d\n"
        "destello_color_alta = %d %d %d\n"
        "destello_color_niebla = %d %d %d\n"
        "destello_color_amplia = %d %d %d\n\n",
        c.enabled, c.size, c.range, c.minFacing, c.brightness,
        c.modeGlare[0], c.modeGlare[1], c.modeGlare[2], c.modeGlare[3],
        c.modeColor[0][0], c.modeColor[0][1], c.modeColor[0][2],
        c.modeColor[1][0], c.modeColor[1][1], c.modeColor[1][2],
        c.modeColor[2][0], c.modeColor[2][1], c.modeColor[2][2],
        c.modeColor[3][0], c.modeColor[3][1], c.modeColor[3][2]);
    std::fprintf(f,
        "# ---------------- NIVELES (toca otra vez el boton del modo activo para cambiar) ----------------\n"
        "# Orden: normal -> media -> intensa -> normal. Cada nivel multiplica:\n"
        "#   _haz = brillo del haz en el piso, _foco = foco que ilumina el entorno, _destello = resplandor\n");
    static const char* const levels[3] = {"normal", "media", "intensa"};
    for (int i = 0; i < 3; ++i)
        std::fprintf(f, "nivel_%s_haz = %.2f\nnivel_%s_foco = %.2f\nnivel_%s_destello = %.2f\n\n",
            levels[i], c.level[i].beam, levels[i], c.level[i].spot, levels[i], c.level[i].glare);
    std::fclose(f);
    return true;
}

inline void LoadFile(const char* path) {
    Config fresh;
    FILE* f = std::fopen(path, "r");
    if (!f) return;
    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '#' || *p == ';' || *p == '\0' || *p == '\n' || *p == '\r') continue;
        char* eq = std::strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        char* key = p;
        char* val = eq + 1;
        if (char* hash = std::strchr(val, '#')) *hash = '\0';
        while (*val == ' ' || *val == '\t') ++val;
        TrimRight(key);
        TrimRight(val);
        for (char* ch = key; *ch; ++ch)
            if (*ch >= 'A' && *ch <= 'Z') *ch = static_cast<char>(*ch - 'A' + 'a');
        Apply(fresh, key, val);
    }
    std::fclose(f);
    Cfg() = fresh;
}

inline void Reload(const char* settingsPath) {
    BuildPath(settingsPath);
    const char* path = PathBuf();
    if (!path[0]) return;
    unsigned& t = Tick();
    if (Stamp() != -2 && (++t % 60) != 0) return;
    long long stamp = StampOf(path);
    if (stamp == -1) {
        if (!WriteDefault(path, Config())) { Stamp() = -3; return; }
        stamp = StampOf(path);
    }
    if (stamp != Stamp()) { LoadFile(path); Stamp() = stamp; }
}

inline int ModeIdx(LightMode m) {
    if (m == LightMode::High) return 1;
    if (m == LightMode::Fog) return 2;
    if (m == LightMode::Wide) return 3;
    return 0;
}

} // namespace detail

inline float BeamMult() { return detail::Cfg().level[detail::LevelIdx()].beam; }
inline float SpotMult() { return detail::Cfg().level[detail::LevelIdx()].spot; }
inline int   CurrentLevel() { return detail::LevelIdx(); }

// Si se toca el boton del modo que ya esta activo, cambia el nivel. Devuelve el nivel nuevo o -1.
inline int OnButton(int buttonIndex, LightMode current) {
    LightMode target;
    switch (buttonIndex) {
        case 0: target = LightMode::Low;  break;
        case 2: target = LightMode::High; break;
        case 3: target = LightMode::Fog;  break;
        case 4: target = LightMode::Wide; break;
        default: return -1;
    }
    if (target != current) return -1;
    int& lv = detail::LevelIdx();
    lv = (lv + 1) % 3;
    return lv;
}

// Una vez por cuadro para el vehiculo del jugador.
inline void Process(CVehicle* v, LightMode mode, bool flashActive, const char* settingsPath,
                    float lateral, float forwardOff, float height, const char* texturePath) {
    if (!v || !v->GetMatrix()) return;
    detail::Reload(settingsPath);
    const Config& c = detail::Cfg();
    if (!c.enabled) return;
    if (!flashActive && mode == LightMode::Off) return;

    const LightMode m = flashActive ? LightMode::High : mode;
    const int mi = detail::ModeIdx(m);
    const Level& lv = c.level[detail::LevelIdx()];
    const float base = c.modeGlare[mi] * lv.glare * c.brightness;
    if (base <= 0.01f) return;

    const CVector pos = v->GetPosition();
    const CVector right = v->GetRight();
    const CVector forward = v->GetForward();
    const CVector up = v->GetUp();
    const CVector cam = TheCamera.GetPosition();
    const float range2 = c.range * c.range;
    const float sizeMul = std::sqrt(lv.glare);

    RwTexture* customFlare = detail::LoadCustomTexture(texturePath);
    if (!customFlare) return;

    const bool bike = v->IsBike();
    for (int side = bike ? 0 : -1; side <= (bike ? 0 : 1); side += 2) {
        const CVector lamp = pos + right * (lateral * static_cast<float>(side)) + forward * forwardOff + up * height;
        const float dx = cam.x - lamp.x, dy = cam.y - lamp.y, dz = cam.z - lamp.z;
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > range2 || d2 < 0.25f) continue;

        const float facing = (forward.x * dx + forward.y * dy + forward.z * dz) / std::sqrt(d2);
        if (facing <= c.minFacing) continue;
        float g = (facing - c.minFacing) / (1.0f - c.minFacing);
        g *= g;

        const float inten = std::min(255.0f, base * g * 255.0f);
        if (inten < 6.0f) continue;
        const float size = c.size * (0.7f + 0.6f * g) * sizeMul;

        CCoronas::RegisterCorona(
            reinterpret_cast<uintptr_t>(v) + 0x4C4A00 + static_cast<uintptr_t>(side + 1), v,
            static_cast<u8>(c.modeColor[mi][0]), static_cast<u8>(c.modeColor[mi][1]),
            static_cast<u8>(c.modeColor[mi][2]), static_cast<u8>(inten),
            lamp, size, c.range, customFlare, FLARETYPE_NONE,
            0, 1, 0, 0.0f, false, 0.0f, false, 1.0f, false, false);
    }
}

} // namespace glare
} // namespace vl
