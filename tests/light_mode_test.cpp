#include <mod/amlmod.h>
#include <aml-psdk/game_sa/Events.h>
#include <aml-psdk/game_sa/entity/PlayerPed.h>
#include <aml-psdk/game_sa/entity/Vehicle.h>
#include <aml-psdk/game_sa/engine/PointLights.h>
#include <aml-psdk/game_sa/engine/Shadows.h>
#include <aml-psdk/game_sa/engine/RsGlobal.h>
#include <aml-psdk/game_sa/engine/Sprite2d.h>
#include <aml-psdk/game_sa/utils/TextureUtils.h>
#include <aml-psdk/gta_base/Rect.h>
#include <aml-psdk/gta_base/RGBA.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <chrono>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <cstdint>

// Modos de luz (copia integrada: main.cpp ya no depende de LightMode.h).
enum class LightMode : std::uint8_t {
    Low = 0,
    Off = 1,
    High = 2,
    Fog = 3,
    Wide = 4
};

constexpr LightMode NextLightMode(LightMode current) noexcept {
    switch (current) {
        case LightMode::Low:  return LightMode::Off;
        case LightMode::Off:  return LightMode::High;
        case LightMode::High: return LightMode::Fog;
        case LightMode::Fog:  return LightMode::Wide;
        case LightMode::Wide: return LightMode::Low;
    }
    return LightMode::Low;
}

constexpr const char* LightModeLabel(LightMode mode) noexcept {
    switch (mode) {
        case LightMode::Low:  return "LOW";
        case LightMode::Off:  return "OFF";
        case LightMode::High: return "HIGH";
        case LightMode::Fog:  return "FOG";
        case LightMode::Wide: return "WIDE";
    }
    return "UNKNOWN";
}

#define VL_VERSION "0.2.0"

MYMOD(net.jhonny.vehiclelights, Vehicle Lights Controller, 0.2.0, Jhonny)

namespace {
    // El log se escribe en varias carpetas a la vez; la que exista, queda.
    const char* kLogPaths[] = {
        "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/VehicleLights.log",
        "/storage/emulated/0/Android/data/com.rockstargames.gtasa/VehicleLights.log",
        "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/VehicleLights.log",
    };

    __attribute__((format(printf, 1, 2)))
    void Log(const char* fmt, ...) {
        char buf[512];
        va_list args;
        va_start(args, fmt);
        std::vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        for (const char* path : kLogPaths) {
            FILE* f = std::fopen(path, "a");
            if (!f) continue;
            std::fprintf(f, "%s\n", buf);
            std::fclose(f);
        }
    }

    LightMode g_mode = LightMode::Low;
    CVehicle* g_lastVehicle = nullptr;

    unsigned g_hudCalls = 0;
    unsigned g_procCalls = 0;
    unsigned g_touchCalls = 0;

    constexpr int kButtonCount = 6;
    struct ButtonLayout { float x, y, size; };
    ButtonLayout g_buttons[kButtonCount] = {};
    bool g_layoutLoaded = false, g_editMode = false, g_dragging = false;
    int g_pressedButton = -1;
    float g_dragOffsetX = 0.0f, g_dragOffsetY = 0.0f;
    std::chrono::steady_clock::time_point g_pressStarted;
    std::chrono::steady_clock::time_point g_flashUntil;
    bool g_flashActive = false;
    std::chrono::steady_clock::time_point g_modeChangeTime;
    char g_configPath[640] = {};
    RwTexture* g_buttonTextures[kButtonCount] = {};
    CSprite2d g_buttonSprites[kButtonCount];
    bool g_buttonTextureAttempted[kButtonCount] = {};
    const char* g_buttonFiles[kButtonCount] = {"boton_bajas.png","boton_apagado.png","boton_altas.png","boton_niebla.png","boton_amplia.png","boton_saludo.png"};
    const char* g_buttonLabels[kButtonCount] = {"LOW","OFF","HIGH","FOG","AMPLIA","SALUDO"};

    constexpr float kButtonSize = 43.0f;
    constexpr float kGap = 7.0f;
    constexpr float kBottomMargin = 10.0f;

    // ---- Ajustes del haz proyectado en el piso (puedes cambiar estos números) ----
    constexpr float kBeamFlip = 1.0f;        // pon -1.0f si el haz sale hacia atrás
    constexpr float kBeamStart = 1.7f;       // dónde empieza el haz, delante del centro del carro
    constexpr float kHighHalfLength = 9.0f;  // HIGH: largo (mitad)
    constexpr float kHighHalfWidth = 2.2f;   // HIGH: ancho (mitad)
    constexpr float kFogHalfLength = 5.0f;   // FOG: más corto
    constexpr float kFogHalfWidth = 3.2f;   // FOG: más ancho
    constexpr float kWideHalfLength = 6.5f;  // AMPLIA: largo medio, muy ancho
    constexpr float kWideHalfWidth = 4.2f;   // AMPLIA: ancho (mitad)
    constexpr float kReflectionStrength = 0.35f; // intensidad del reflejo_suelo (0..1)
    constexpr unsigned char kLowR = 95, kLowG = 92, kLowB = 82;        // color/brillo LOW (blanco calido)
    constexpr unsigned char kHighR = 120, kHighG = 117, kHighB = 106;  // color/brillo HIGH
    constexpr unsigned char kWideR = 105, kWideG = 102, kWideB = 92;   // color/brillo AMPLIA (blanco calido)
    constexpr unsigned char kFogR = 110, kFogG = 92, kFogB = 55;       // color/brillo FOG (amarillo suave)

    CPlayerPed* GetPlayerInVehicle() {
        CPlayerPed* player = FindPlayerPed(-1);
        if (!player || !player->bInVehicle || !player->m_pVehicle) return nullptr;
        return player;
    }

    // Textura de faros del propio juego (la misma del haz nativo).
    RwTexture* GetHeadlightTexture() {
        static bool tried = false;
        static RwTexture** holder = nullptr;
        if (!tried) {
            tried = true;
            holder = GetMainLibrarySymbol<RwTexture**>("gpShadowHeadLightsTex");
            Log("textura de faros: simbolo gpShadowHeadLightsTex=%p", static_cast<void*>(holder));
        }
        return holder ? *holder : nullptr;
    }


    enum class BeamTextureMode { Low = 0, High = 1, Fog = 2, Wide = 3 };
    struct BeamTextureState {
        const char* fileName;
        const char* label;
        RwTexture* texture;
        bool attempted;
    };
    // Indices 0-3 = carro (baja, alta, niebla, amplia); 4-7 = moto; 8 = reflejo.
    BeamTextureState g_beamTextures[9] = {
        {"haz_carro_baja.png", "LOW carro", nullptr, false},
        {"haz_carro_alta.png", "HIGH carro", nullptr, false},
        {"haz_carro_niebla.png", "FOG carro", nullptr, false},
        {"haz_carro_amplia.png", "AMPLIA carro", nullptr, false},
        {"haz_moto_baja.png", "LOW moto", nullptr, false},
        {"haz_moto_alta.png", "HIGH moto", nullptr, false},
        {"haz_moto_niebla.png", "FOG moto", nullptr, false},
        {"haz_moto_amplia.png", "AMPLIA moto", nullptr, false},
        {"reflejo_suelo.png", "reflejo suelo", nullptr, false}
    };
    constexpr int kTexReflection = 8;
    char g_textureDirectory[512] = {};
    char g_baseDirectory[512] = {};
    bool g_textureDirectoryReady = false;

    bool FileExists(const char* path) {
        struct stat info {};
        return stat(path, &info) == 0 && S_ISREG(info.st_mode);
    }

    // Busca el PNG primero en la carpeta especial (iconos_botones o efectos_luces_suelo)
    // y despues en configs/VehicleLights/textures. Devuelve true si lo encontro.
    bool FindTextureFile(const char* specialFolder, const char* fileName, char* out, size_t outSize) {
        if (g_baseDirectory[0]) {
            std::snprintf(out, outSize, "%s/%s/%s", g_baseDirectory, specialFolder, fileName);
            Log("texturas: buscando %s", out);
            if (FileExists(out)) return true;
        }
        if (g_textureDirectory[0]) {
            std::snprintf(out, outSize, "%s/%s", g_textureDirectory, fileName);
            Log("texturas: buscando %s", out);
            if (FileExists(out)) return true;
        }
        out[0] = '\0';
        return false;
    }

    bool EnsureDirectory(const char* path) {
        if (!path || !*path) return false;
        struct stat info {};
        if (stat(path, &info) == 0) return S_ISDIR(info.st_mode);
        if (mkdir(path, 0775) == 0) return true;
        return errno == EEXIST && stat(path, &info) == 0 && S_ISDIR(info.st_mode);
    }

    void PrepareTextureDirectory() {
        if (g_textureDirectoryReady) return;
        g_textureDirectoryReady = true;
        const char* config = (aml != nullptr) ? aml->GetConfigPath() : nullptr;
        if (!config || !*config) {
            Log("texturas: ERROR GetConfigPath() no disponible; se usara textura original");
            return;
        }
        // Carpeta base = la carpeta que contiene a "configs" (sin la barra final).
        {
            char tmp[512];
            std::snprintf(tmp, sizeof(tmp), "%s", config);
            size_t n = std::strlen(tmp);
            while (n > 1 && tmp[n - 1] == '/') tmp[--n] = '\0';
            char* slash = std::strrchr(tmp, '/');
            if (slash && slash != tmp) *slash = '\0';
            std::snprintf(g_baseDirectory, sizeof(g_baseDirectory), "%s", tmp);
            const char* specials[] = {"iconos_botones", "efectos_luces_suelo"};
            for (const char* name : specials) {
                char dir[560];
                std::snprintf(dir, sizeof(dir), "%s/%s", g_baseDirectory, name);
                Log("texturas: carpeta %s estado=%s", dir, EnsureDirectory(dir) ? "lista" : "error");
            }
        }
        char root[512];
        std::snprintf(root, sizeof(root), "%s%sVehicleLights",
            config, (config[std::strlen(config) - 1] == '/') ? "" : "/");
        if (!EnsureDirectory(root)) {
            Log("texturas: ERROR creando/verificando carpeta %s (errno=%d)", root, errno);
            return;
        }
        std::snprintf(g_textureDirectory, sizeof(g_textureDirectory), "%s/textures", root);
        struct stat st {};
        const bool existed = (stat(g_textureDirectory, &st) == 0 && S_ISDIR(st.st_mode));
        if (!EnsureDirectory(g_textureDirectory)) {
            Log("texturas: ERROR creando/verificando carpeta %s (errno=%d)", g_textureDirectory, errno);
            g_textureDirectory[0] = '\0';
            return;
        }
        Log("texturas: carpeta final=%s estado=%s", g_textureDirectory, existed ? "ya_existia" : "creada");
        std::snprintf(g_configPath,sizeof(g_configPath),"%s/config.ini",root);
        char readme[600];
        std::snprintf(readme, sizeof(readme), "%s/LEEME.txt", root);
        FILE* f = std::fopen(readme, "w");
        if (f) {
            std::fprintf(f,
                "Vehicle Lights v" VL_VERSION " - texturas PNG RGBA, 128x128, 256x256 o 512x512.\n"
                "Coloca un solo haz centrado en cada archivo:\n"
                "haz_carro_baja.png / haz_moto_baja.png = LOW\n"
                "haz_carro_alta.png / haz_moto_alta.png = HIGH\n"
                "haz_carro_niebla.png / haz_moto_niebla.png = FOG\n"
                "haz_carro_amplia.png / haz_moto_amplia.png = AMPLIA\n"
                "reflejo_suelo.png = reflejo alargado sobre el pavimento (opcional)\n"
                "OFF no utiliza textura.\n");
            std::fclose(f);
            Log("texturas: LEEME escrito en %s", readme);
        } else {
            Log("texturas: no se pudo escribir LEEME en %s (errno=%d)", readme, errno);
        }
    }

    // El juego SUMA la luz de la textura sin mirar la transparencia. Por eso todo lo que no
    // es haz (zonas transparentes, fondo tenue y borde) debe quedar negro.
    void PrepareBeamPixels(stbi_uc* pixels, int width, int height) {
        const int count = width * height;
        for (int i = 0; i < count; ++i) {
            stbi_uc* p = pixels + i * 4;
            const float a = p[3] / 255.0f;
            for (int c = 0; c < 3; ++c) {
                float v = p[c] * a;
                v = (v - 6.0f) * (255.0f / 249.0f);
                p[c] = static_cast<stbi_uc>(std::max(0.0f, std::min(255.0f, v)));
            }
        }
        for (int x = 0; x < width; ++x)
            for (int k = 0; k < 2; ++k) {
                std::memset(pixels + (k * width + x) * 4, 0, 3);
                std::memset(pixels + ((height - 1 - k) * width + x) * 4, 0, 3);
            }
        for (int y = 0; y < height; ++y)
            for (int k = 0; k < 2; ++k) {
                std::memset(pixels + (y * width + k) * 4, 0, 3);
                std::memset(pixels + (y * width + (width - 1 - k)) * 4, 0, 3);
            }
    }

    // Carga (una sola vez) un PNG de efectos. Si falla, usa la textura de faros del juego
    // (haces) o devuelve nullptr (efectos opcionales como el reflejo).
    RwTexture* LoadEffectTexture(BeamTextureState& state, bool headlightFallback) {
        auto fallback = [headlightFallback]() -> RwTexture* {
            return headlightFallback ? GetHeadlightTexture() : nullptr;
        };
        if (state.attempted) return state.texture ? state.texture : fallback();
        state.attempted = true;
        PrepareTextureDirectory();
        char path[640];
        if (!FindTextureFile("efectos_luces_suelo", state.fileName, path, sizeof(path))) {
            Log("PNG %s: no encontrado en ninguna carpeta; usando textura original", state.fileName);
            return fallback();
        }
        int width = 0, height = 0, sourceChannels = 0;
        stbi_uc* pixels = stbi_load(path, &width, &height, &sourceChannels, 4);
        if (!pixels) {
            Log("PNG %s: encontrado=no/decode=fallo motivo=%s; usando textura original",
                state.fileName, stbi_failure_reason() ? stbi_failure_reason() : "desconocido");
            return fallback();
        }
        const bool validDimensions = (width == 128 || width == 256 || width == 512) && (height == 128 || height == 256 || height == 512);
        if (!validDimensions) {
            Log("PNG %s: encontrado=si dimensiones=%dx%d canales_origen=%d; invalido (se exige 128, 256 o 512 por lado); usando textura original",
                state.fileName, width, height, sourceChannels);
            stbi_image_free(pixels);
            return fallback();
        }
        PrepareBeamPixels(pixels, width, height);
        RwImage* image = RwImageCreate(width, height, 32);
        if (!image || !RwImageAllocatePixels(image) || !image->cpPixels || image->stride < width * 4) {
            Log("PNG %s: dimensiones=%dx%d; RwImageCreate/AllocatePixels fallo; usando textura original",
                state.fileName, width, height);
            if (image) RwImageDestroy(image);
            stbi_image_free(pixels);
            return fallback();
        }
        // stb_image entrega RGBA; ese mismo orden se escribe en RwImage.
        for (int y = 0; y < height; ++y)
            std::memcpy(image->cpPixels + y * image->stride, pixels + y * width * 4, width * 4);
        stbi_image_free(pixels);
        state.texture = TextureUtils::CreateFromImage(image, state.fileName, rwFILTERLINEAR);
        RwImageDestroy(image);
        if (!state.texture || !state.texture->raster) {
            Log("PNG %s: encontrado=si dimensiones=%dx%d; creacion RwRaster/RwTexture=fallo; raster_format=no_disponible; orden_canales_escrito=RGBA; usando textura original",
                state.fileName, width, height);
            if (state.texture) { RwTextureDestroy(state.texture); state.texture = nullptr; }
            return fallback();
        }
        const int rasterFormat = RwRasterGetFormat(state.texture->raster);
        Log("PNG %s: encontrado=si dimensiones=%dx%d canales_origen=%d; textura=personalizada; raster_format=0x%X; orden_canales_escrito=RGBA",
            state.fileName, width, height, sourceChannels, rasterFormat);
        return state.texture;
    }

    RwTexture* GetModeBeamTexture(BeamTextureMode mode, bool bike) {
        return LoadEffectTexture(g_beamTextures[static_cast<int>(mode) + (bike ? 4 : 0)], true);
    }

    RwTexture* GetEffectTexture(int index) {
        return LoadEffectTexture(g_beamTextures[index], false);
    }

    // Haz con textura proyectado sobre la pista, uno por faro.
    void AddGroundBeams(CVehicle* vehicle) {
        if (!vehicle || !vehicle->GetMatrix()) return;
        const LightMode drawMode = g_flashActive ? LightMode::High : g_mode;
        if (drawMode == LightMode::Off) return;

        const bool high = (drawMode == LightMode::High);
        const bool fogMode = (drawMode == LightMode::Fog);
        const bool wideMode = (drawMode == LightMode::Wide);
        const BeamTextureMode textureMode = high ? BeamTextureMode::High :
            (fogMode ? BeamTextureMode::Fog : (wideMode ? BeamTextureMode::Wide : BeamTextureMode::Low));
        RwTexture* tex = GetModeBeamTexture(textureMode, vehicle->IsBike());
        if (!tex) return;

        const float halfLen = high ? kHighHalfLength : (fogMode ? kFogHalfLength : (wideMode ? kWideHalfLength : 5.5f));
        const float halfWid = high ? kHighHalfWidth : (fogMode ? kFogHalfWidth : (wideMode ? kWideHalfWidth : 1.5f));
        // La luz aparece poco a poco (250 ms) al cambiar de modo.
        const long sinceChange = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - g_modeChangeTime).count();
        const float fade = std::min(1.0f, 0.25f + 0.75f * static_cast<float>(sinceChange) / 250.0f);
        const unsigned char r = static_cast<unsigned char>((high ? kHighR : (fogMode ? kFogR : (wideMode ? kWideR : kLowR))) * fade);
        const unsigned char g = static_cast<unsigned char>((high ? kHighG : (fogMode ? kFogG : (wideMode ? kWideG : kLowG))) * fade);
        const unsigned char b = static_cast<unsigned char>((high ? kHighB : (fogMode ? kFogB : (wideMode ? kWideB : kLowB))) * fade);

        const CVector position = vehicle->GetPosition();
        const CVector right = vehicle->GetRight();
        const CVector forward = vehicle->GetForward();

        // Direcciones aplanadas al piso (X,Y).
        float fx = forward.x, fy = forward.y;
        float rx = right.x, ry = right.y;
        const float fl = std::sqrt(fx * fx + fy * fy);
        const float rl = std::sqrt(rx * rx + ry * ry);
        if (fl < 0.01f || rl < 0.01f) return;
        fx /= fl; fy /= fl; rx /= rl; ry /= rl;

        const bool bike = vehicle->IsBike();
        const float lateral = bike ? 0.25f : 0.60f;
        const float lampWid = bike ? halfWid : halfWid * 0.8f;
        const int firstSide = -1;
        const int lastSide = 1;
        for (int side = firstSide; side <= lastSide; side += 2) {
            CVector center;
            center.x = position.x + rx * (lateral * side) + fx * (kBeamStart + halfLen);
            center.y = position.y + ry * (lateral * side) + fy * (kBeamStart + halfLen);
            center.z = position.z;

            const int id = 0x4C4900 + (side > 0 ? 2 : 1);
            CShadows::StoreCarLightShadow(vehicle, id, tex, &center,
                fx * halfLen * kBeamFlip, fy * halfLen * kBeamFlip,
                rx * lampWid, ry * lampWid, r, g, b, 7.0f);
        }

        // Reflejo alargado sobre el pavimento (reflejo_suelo.png), uno por faro.
        if (RwTexture* reflexTex = GetEffectTexture(kTexReflection)) {
            const float rHalfLen = halfLen * 1.1f;
            const float rHalfWid = lampWid * 0.35f;
            const unsigned char rr = static_cast<unsigned char>(r * kReflectionStrength);
            const unsigned char rg = static_cast<unsigned char>(g * kReflectionStrength);
            const unsigned char rb = static_cast<unsigned char>(b * kReflectionStrength);
            for (int side = firstSide; side <= lastSide; side += 2) {
                CVector center;
                center.x = position.x + rx * (lateral * side) + fx * (kBeamStart + rHalfLen * 0.9f);
                center.y = position.y + ry * (lateral * side) + fy * (kBeamStart + rHalfLen * 0.9f);
                center.z = position.z;
                const int id = 0x4C4900 + (side > 0 ? 4 : 3);
                CShadows::StoreCarLightShadow(vehicle, id, reflexTex, &center,
                    fx * rHalfLen * kBeamFlip, fy * rHalfLen * kBeamFlip,
                    rx * rHalfWid, ry * rHalfWid, rr, rg, rb, 7.0f);
            }
        }

        static bool logged = false;
        if (!logged) {
            logged = true;
            Log("haz en el piso: primera llamada (textura=%p)", static_cast<void*>(tex));
        }
    }

    void AddAuxiliaryHeadlights(CVehicle* vehicle) {
        if (!vehicle || !vehicle->GetMatrix()) return;
        if (!g_flashActive && g_mode != LightMode::Low && g_mode != LightMode::High && g_mode != LightMode::Fog && g_mode != LightMode::Wide) return;
        const LightMode lightMode = g_flashActive ? LightMode::High : g_mode;

        const CVector position = vehicle->GetPosition();
        const CVector right = vehicle->GetRight();
        const CVector forward = vehicle->GetForward();
        const CVector up = vehicle->GetUp();
        const float lateral = 0.42f;
        const float forwardOffset = 1.55f;
        const float height = 0.48f;
        const float range = (lightMode == LightMode::High) ? 72.0f : (lightMode == LightMode::Fog ? 27.0f : (lightMode == LightMode::Wide ? 32.0f : 25.0f));
        const float intensity = (lightMode == LightMode::High) ? 1.15f : (lightMode == LightMode::Fog ? 0.72f : (lightMode == LightMode::Wide ? 0.80f : 0.55f));
        const CVector direction = forward;

        const CVector leftLamp = position - right * lateral + forward * forwardOffset + up * height;
        const CVector rightLamp = position + right * lateral + forward * forwardOffset + up * height;

        const u8 fog = (lightMode == LightMode::Fog) ? FOGEFF_ON : FOGEFF_OFF;
        const float spread = (lightMode == LightMode::Fog) ? 0.20f : (lightMode == LightMode::Wide ? 0.35f : 0.0f);
        CPointLights::AddLight(PLTYPE_SPOTLIGHT, leftLamp, direction + right * spread, range,
            intensity, intensity, intensity, fog, false, vehicle);
        CPointLights::AddLight(PLTYPE_SPOTLIGHT, rightLamp, direction - right * spread, range,
            intensity, intensity, intensity, fog, false, vehicle);
        if (lightMode == LightMode::Fog) {
            const CVector centerLamp = position + forward * forwardOffset + up * height;
            CPointLights::AddLight(PLTYPE_SPOTLIGHT, centerLamp, direction, range,
                intensity * 0.75f, intensity * 0.75f, intensity * 0.75f, fog, false, vehicle);
        }
    }

    void ApplyMode(CVehicle* vehicle) {
        if (!vehicle) return;

        if (g_mode == LightMode::Off && !g_flashActive) {
            vehicle->m_nOverrideLights = 1;
            vehicle->bLightsOn = false;
        } else {
            vehicle->m_nOverrideLights = 2;
            vehicle->bLightsOn = true;
        }
    }

    bool IsSupportedVehicle(CVehicle* v);

    void SetMode(LightMode mode) {
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player || !IsSupportedVehicle(player->m_pVehicle)) return;
        g_mode = mode;
        g_lastVehicle = player->m_pVehicle;
        Log("SetMode -> %s", LightModeLabel(mode));
        ApplyMode(g_lastVehicle);
    }

    bool Hit(float x, float y, float left, float top, float size) {
        return x >= left && x <= left + size && y >= top && y <= top + size;
    }


    RwTexture* LoadButtonTexture(int index) {
        if(index<0||index>=kButtonCount) return nullptr;
        if(g_buttonTextureAttempted[index]) return g_buttonTextures[index];
        g_buttonTextureAttempted[index]=true;
        PrepareTextureDirectory();
        char path[640];
        if(!FindTextureFile("iconos_botones",g_buttonFiles[index],path,sizeof(path))) {
            Log("boton %s: archivo=%s no encontrado; respaldo_solido=si",g_buttonLabels[index],g_buttonFiles[index]); return nullptr;
        }
        int w=0,h=0,c=0;
        stbi_uc* pixels=stbi_load(path,&w,&h,&c,4);
        if(!pixels) {
            Log("boton %s: archivo=%s decode=fallo motivo=%s respaldo_solido=si",g_buttonLabels[index],g_buttonFiles[index],stbi_failure_reason()?stbi_failure_reason():"desconocido");
            return nullptr;
        }
        if(!((w==256||w==512)&&(h==256||h==512))) {
            Log("boton %s: archivo=%s dimensiones=%dx%d invalidas respaldo_solido=si",g_buttonLabels[index],g_buttonFiles[index],w,h);
            stbi_image_free(pixels); return nullptr;
        }
        RwImage* image=RwImageCreate(w,h,32);
        if(!image||!RwImageAllocatePixels(image)||!image->cpPixels||image->stride<w*4) {
            Log("boton %s: RwImage fallo respaldo_solido=si",g_buttonLabels[index]);
            if(image) RwImageDestroy(image); stbi_image_free(pixels); return nullptr;
        }
        for(int y=0;y<h;++y) std::memcpy(image->cpPixels+y*image->stride,pixels+y*w*4,w*4);
        stbi_image_free(pixels);
        g_buttonTextures[index]=TextureUtils::CreateFromImage(image,g_buttonFiles[index],rwFILTERLINEAR);
        RwImageDestroy(image);
        if(!g_buttonTextures[index]||!g_buttonTextures[index]->raster) {
            Log("boton %s: textura=fallo respaldo_solido=si",g_buttonLabels[index]);
            if(g_buttonTextures[index]) RwTextureDestroy(g_buttonTextures[index]);
            g_buttonTextures[index]=nullptr; return nullptr;
        }
        Log("boton %s: archivo=%s encontrado=si dimensiones=%dx%d textura=personalizada",g_buttonLabels[index],g_buttonFiles[index],w,h);
        return g_buttonTextures[index];
    }

    void SetDefaultLayout(float sw,float sh) {
        const float scale=sh/448.0f, size=43.0f*scale, gap=7.0f*scale;
        const float total=kButtonCount*size+(kButtonCount-1)*gap;
        const float start=(sw-total)*0.5f, y=sh-10.0f*scale-size;
        for(int i=0;i<kButtonCount;++i) g_buttons[i]={start+i*(size+gap),y,size};
    }

    void LoadLayout(float sw,float sh) {
        if(g_layoutLoaded) return;
        g_layoutLoaded=true; SetDefaultLayout(sw,sh);
        FILE* f=g_configPath[0]?std::fopen(g_configPath,"r"):nullptr;
        if(!f) { Log("configuracion: no encontrada; valores por defecto"); return; }
        const float scale=sh/448.0f; int loaded=0;
        for(int i=0;i<kButtonCount;++i) {
            float x,y,z;
            if(std::fscanf(f,"%f %f %f",&x,&y,&z)==3&&z>=24.0f&&z<=100.0f) {
                g_buttons[i]={x*scale,y*scale,z*scale}; ++loaded;
            }
        }
        std::fclose(f); Log("configuracion: cargada=%d/%d archivo=%s",loaded,kButtonCount,g_configPath);
        if(loaded<kButtonCount) Log("configuracion: formato no valido o incompleto (se esperan %d lineas 'x y tamano'); los botones faltantes usan la posicion por defecto",kButtonCount);
    }

    void SaveLayout(float sh) {
        if(!g_configPath[0]) { Log("configuracion: ruta no disponible; no guardada"); return; }
        FILE* f=std::fopen(g_configPath,"w");
        if(!f) { Log("configuracion: error guardando errno=%d",errno); return; }
        const float scale=sh/448.0f;
        for(int i=0;i<kButtonCount;++i) std::fprintf(f,"%.2f %.2f %.2f\n",g_buttons[i].x/scale,g_buttons[i].y/scale,g_buttons[i].size/scale);
        std::fclose(f); Log("configuracion: guardada archivo=%s",g_configPath);
    }

    bool IsSupportedVehicle(CVehicle* v) {
        return v&&(v->IsAutomobile()||v->IsMonsterTruck()||v->IsQuad()||v->IsBike());
    }

    void DrawButton(float x,float y,float size,int index,const CRGBA& color,bool selected) {
        const CRGBA border(15,20,25,210);
        const CRGBA fill=selected?color:CRGBA((unsigned char)(color.r*0.48f),(unsigned char)(color.g*0.48f),(unsigned char)(color.b*0.48f),210);
        CRect outer(x-2,y+size+2,x+size+2,y-2),inner(x,y+size,x+size,y);
        CSprite2d::DrawRect(outer,selected?CRGBA(255,235,80,255):border);
        RwTexture* texture=index<kButtonCount?LoadButtonTexture(index):nullptr;
        if(texture) {
            g_buttonSprites[index].m_pTexture=texture;
            g_buttonSprites[index].Draw(x,y,size,size,CRGBA(255,255,255,selected?255:210));
        } else {
            CSprite2d::DrawRect(inner,fill);
            const CRGBA glyph(245,248,250,245);
            CRect housing(x+size*0.56f,y+size*0.80f,x+size*0.86f,y+size*0.30f);
            CSprite2d::DrawRect(housing,glyph);
            for(int i=0;i<3;++i) {
                float yy=y+size*0.32f+i*size*0.13f;
                CRect beam(x+size*0.18f,yy+size*0.04f,x+size*0.48f,yy);
                CSprite2d::DrawRect(beam,glyph);
            }
        }
    }


    void DrawControls() {
        CPlayerPed* player=GetPlayerInVehicle();
        if(!player||!IsSupportedVehicle(player->m_pVehicle)) return;
        const float sw=(float)RsGlobal.maximumWidth,sh=(float)RsGlobal.maximumHeight;
        if(sw<=0||sh<=0) return;
        LoadLayout(sw,sh);
        static bool layoutLogged=false;
        if(!layoutLogged) {
            layoutLogged=true;
            Log("pantalla: %.0fx%.0f boton0 x=%.0f y=%.0f tam=%.0f boton4 x=%.0f",sw,sh,g_buttons[0].x,g_buttons[0].y,g_buttons[0].size,g_buttons[4].x);
        }
        const CRGBA colors[kButtonCount]={CRGBA(20,220,75,235),CRGBA(205,210,215,235),CRGBA(20,145,245,235),CRGBA(35,190,210,235),CRGBA(235,130,45,235),CRGBA(245,180,35,235)};
        for(int i=0;i<kButtonCount;++i)
            DrawButton(g_buttons[i].x,g_buttons[i].y,g_buttons[i].size,i,colors[i],
                (i==0&&g_mode==LightMode::Low)||(i==1&&g_mode==LightMode::Off)||(i==2&&g_mode==LightMode::High)||(i==3&&g_mode==LightMode::Fog)||(i==4&&g_mode==LightMode::Wide));
        if(g_editMode) CSprite2d::DrawRect(CRect(10,70,110,35),CRGBA(245,180,35,235));
    }

    // Codigos de toque medidos en el telefono (log 0.1.7): 2 = tocar, 3 = mover, 1 = soltar.
    constexpr int kTouchDown = 2, kTouchMove = 3, kTouchUp = 1;
    int g_pressedFinger = -1;
    bool g_dragMoved = false;
    float g_pressX = 0.0f, g_pressY = 0.0f;
    unsigned g_touchLogged = 0;

    void PerformButton(int index, std::chrono::steady_clock::time_point now) {
        g_modeChangeTime = now;
        switch(index) {
            case 0:SetMode(LightMode::Low);break;
            case 1:SetMode(LightMode::Off);break;
            case 2:SetMode(LightMode::High);break;
            case 3:SetMode(LightMode::Fog);break;
            case 4:SetMode(LightMode::Wide);break;
            case 5:g_flashActive=true;g_flashUntil=now+std::chrono::milliseconds(200);Log("saludo: destello iniciado duracion_ms=200 modo_anterior=%s",LightModeLabel(g_mode));break;
            default:break;
        }
    }

    void HandleTouch(int actionType,int trackNum,int x,int y) {
        ++g_touchCalls;
        if(g_touchLogged<20) { ++g_touchLogged; Log("toque: tipo=%d dedo=%d x=%d y=%d",actionType,trackNum,x,y); }
        CPlayerPed* player=GetPlayerInVehicle();
        if(!player||!IsSupportedVehicle(player->m_pVehicle)) { g_pressedButton=-1; g_pressedFinger=-1; return; }
        const float sw=(float)RsGlobal.maximumWidth,sh=(float)RsGlobal.maximumHeight;
        if(sw<=0||sh<=0) return;
        LoadLayout(sw,sh);
        const float tx=(float)x,ty=(float)y;
        const auto now=std::chrono::steady_clock::now();
        const float scale=sh/448.0f;

        if(actionType==kTouchDown) {
            if(g_editMode&&tx>=10&&tx<=110&&ty>=35&&ty<=70) {
                SetDefaultLayout(sw,sh); SaveLayout(sh); g_editMode=false; g_pressedButton=-1; g_pressedFinger=-1;
                Log("configuracion: restablecida; edicion finalizada"); return;
            }
            for(int i=0;i<kButtonCount;++i) if(Hit(tx,ty,g_buttons[i].x,g_buttons[i].y,g_buttons[i].size)) {
                g_pressedButton=i; g_pressedFinger=trackNum; g_pressStarted=now; g_dragMoved=false;
                g_pressX=tx; g_pressY=ty;
                g_dragOffsetX=tx-g_buttons[i].x; g_dragOffsetY=ty-g_buttons[i].y; g_dragging=g_editMode; break;
            }
            return;
        }

        // Los demas dedos (volante, acelerador) no deben afectar al boton presionado.
        if(g_pressedButton<0||trackNum!=g_pressedFinger) return;

        if(actionType==kTouchMove) {
            const float dx=tx-g_pressX, dy=ty-g_pressY;
            if(dx*dx+dy*dy>(10.0f*scale)*(10.0f*scale)) g_dragMoved=true;
            if(g_editMode&&g_dragging&&g_dragMoved) {
                ButtonLayout& b=g_buttons[g_pressedButton];
                b.x=std::max(0.0f,std::min(sw-b.size,tx-g_dragOffsetX));
                b.y=std::max(0.0f,std::min(sh-b.size,ty-g_dragOffsetY));
            }
            return;
        }

        if(actionType==kTouchUp) {
            const long held=std::chrono::duration_cast<std::chrono::milliseconds>(now-g_pressStarted).count();
            ButtonLayout& b=g_buttons[g_pressedButton];
            if(g_dragMoved) {
                if(g_editMode) { SaveLayout(sh); Log("edicion: boton=%d movido",g_pressedButton); }
            } else if(held>=500) {
                g_editMode=!g_editMode;
                if(!g_editMode) SaveLayout(sh);
                Log("edicion: %s boton=%d",g_editMode?"iniciada":"terminada",g_pressedButton);
            } else if(g_editMode) {
                const float localX=tx-b.x, localY=ty-b.y;
                const float edge=b.size*0.22f;
                const float delta=5.0f*scale;
                if(localX<edge||localY<edge||localX>b.size-edge||localY>b.size-edge)
                    b.size=std::max(24.0f*scale,b.size-delta);
                else
                    b.size=std::min(100.0f*scale,b.size+delta);
                Log("edicion: tamano boton=%d nuevo=%.1f",g_pressedButton,b.size);
                SaveLayout(sh);
            } else {
                PerformButton(g_pressedButton,now);
            }
            g_pressedButton=-1; g_pressedFinger=-1; g_dragging=false; g_dragMoved=false;
        }
    }
}

ON_MOD_LOAD() {
    Log("==== VehicleLights %s: ON_MOD_LOAD ejecutado (puntero=%zu bytes) ====", VL_VERSION, sizeof(void*));
    PrepareTextureDirectory();

    Events::drawHudEvent += []() {
        ++g_hudCalls;
        if (g_hudCalls == 1) Log("drawHudEvent: primera llamada (el dibujo funciona)");
        DrawControls();
    };

    Events::touchScreenEvent += [](int actionType, int trackNum, int x, int y) {
        HandleTouch(actionType, trackNum, x, y);
    };

    Events::gameProcessEvent += []() {
        ++g_procCalls;
        if (g_procCalls == 1) Log("gameProcessEvent: primera llamada");

        const bool logNow = (g_procCalls % 300 == 1);
        if (logNow) {
            CPlayerPed* raw = FindPlayerPed(-1);
            Log("estado: cuadro=%u hud=%u touch=%u jugador=%p", g_procCalls, g_hudCalls,
                g_touchCalls, static_cast<void*>(raw));
            if (raw) {
                Log("  bInVehicle=%d m_pVehicle=%p", static_cast<int>(raw->bInVehicle),
                    static_cast<void*>(raw->m_pVehicle));
            }
        }

        CPlayerPed* player = GetPlayerInVehicle();
        if (!player || !IsSupportedVehicle(player->m_pVehicle)) {
            g_lastVehicle = nullptr; g_flashActive = false; return;
        }
        const auto now=std::chrono::steady_clock::now();
        if(g_flashActive&&now>=g_flashUntil) { g_flashActive=false; Log("saludo: modo anterior restaurado=%s",LightModeLabel(g_mode)); }
        CVehicle* current = player->m_pVehicle;
        if (current != g_lastVehicle) {
            g_lastVehicle = current;
            g_mode = current->bLightsOn ? LightMode::Low : LightMode::Off;
            Log("nuevo vehiculo %p, modo inicial %s", static_cast<void*>(current),
                LightModeLabel(g_mode));
        }
        ApplyMode(current);
        AddAuxiliaryHeadlights(current);
        AddGroundBeams(current);

        if (logNow) {
            Log("vehiculo: permitido=si tipo_auto=%d tipo_moto=%d",current->IsAutomobile()||current->IsMonsterTruck()||current->IsQuad(),current->IsBike());
            Log("  en %s: modo=%s override=%d lucesOn=%d", current->IsBike() ? "moto" : "carro", LightModeLabel(g_mode),
                static_cast<int>(current->m_nOverrideLights), static_cast<int>(current->bLightsOn));
        }
    };
}
