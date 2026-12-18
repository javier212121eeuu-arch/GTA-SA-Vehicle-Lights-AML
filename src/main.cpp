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

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "LightMode.h"

MYMOD(net.jhonny.vehiclelights, Vehicle Lights Controller, 0.1.4, Jhonny)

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
    constexpr unsigned char kHighR = 110, kHighG = 115, kHighB = 140;  // color/brillo HIGH
    constexpr unsigned char kFogR = 120, kFogG = 100, kFogB = 60;      // color/brillo FOG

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


    enum class BeamTextureMode { Low = 0, High = 1, Fog = 2 };
    struct BeamTextureState {
        const char* fileName;
        const char* label;
        RwTexture* texture;
        bool attempted;
    };
    BeamTextureState g_beamTextures[3] = {
        {"haz_baja.png", "LOW", nullptr, false},
        {"haz_alta.png", "HIGH", nullptr, false},
        {"haz_niebla.png", "FOG", nullptr, false}
    };
    char g_textureDirectory[512] = {};
    bool g_textureDirectoryReady = false;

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
        char readme[600];
        std::snprintf(readme, sizeof(readme), "%s/LEEME.txt", root);
        FILE* f = std::fopen(readme, "w");
        if (f) {
            std::fprintf(f,
                "Vehicle Lights v0.1.4 - texturas PNG RGBA, 256x256 o 512x512.\n"
                "Coloca un solo haz centrado en cada archivo:\n"
                "haz_baja.png = LOW\n"
                "haz_alta.png = HIGH\n"
                "haz_niebla.png = FOG\n"
                "OFF no utiliza textura.\n");
            std::fclose(f);
            Log("texturas: LEEME escrito en %s", readme);
        } else {
            Log("texturas: no se pudo escribir LEEME en %s (errno=%d)", readme, errno);
        }
    }

    RwTexture* GetModeBeamTexture(BeamTextureMode mode) {
        BeamTextureState& state = g_beamTextures[static_cast<int>(mode)];
        if (state.attempted) return state.texture ? state.texture : GetHeadlightTexture();
        state.attempted = true;
        PrepareTextureDirectory();
        if (!g_textureDirectory[0]) {
            Log("PNG %s: ruta no disponible; usando textura original", state.fileName);
            return GetHeadlightTexture();
        }
        char path[640];
        std::snprintf(path, sizeof(path), "%s/%s", g_textureDirectory, state.fileName);
        int width = 0, height = 0, sourceChannels = 0;
        stbi_uc* pixels = stbi_load(path, &width, &height, &sourceChannels, 4);
        if (!pixels) {
            Log("PNG %s: encontrado=no/decode=fallo motivo=%s; usando textura original",
                state.fileName, stbi_failure_reason() ? stbi_failure_reason() : "desconocido");
            return GetHeadlightTexture();
        }
        const bool validDimensions = (width == 256 || width == 512) && (height == 256 || height == 512);
        if (!validDimensions) {
            Log("PNG %s: encontrado=si dimensiones=%dx%d canales_origen=%d; invalido (se exige 256x256 o 512x512); usando textura original",
                state.fileName, width, height, sourceChannels);
            stbi_image_free(pixels);
            return GetHeadlightTexture();
        }
        RwImage* image = RwImageCreate(width, height, 32);
        if (!image || !RwImageAllocatePixels(image) || !image->cpPixels || image->stride < width * 4) {
            Log("PNG %s: dimensiones=%dx%d; RwImageCreate/AllocatePixels fallo; usando textura original",
                state.fileName, width, height);
            if (image) RwImageDestroy(image);
            stbi_image_free(pixels);
            return GetHeadlightTexture();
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
            return GetHeadlightTexture();
        }
        const int rasterFormat = RwRasterGetFormat(state.texture->raster);
        Log("PNG %s: encontrado=si dimensiones=%dx%d canales_origen=%d; textura=personalizada; raster_format=0x%X; orden_canales_escrito=RGBA",
            state.fileName, width, height, sourceChannels, rasterFormat);
        return state.texture;
    }

    // Haz con textura proyectado sobre la pista, uno por faro.
    void AddGroundBeams(CVehicle* vehicle) {
        if (!vehicle || !vehicle->GetMatrix()) return;
        if (g_mode == LightMode::Off) return;

        const bool high = (g_mode == LightMode::High);
        const bool fogMode = (g_mode == LightMode::Fog);
        const BeamTextureMode textureMode = high ? BeamTextureMode::High :
            (fogMode ? BeamTextureMode::Fog : BeamTextureMode::Low);
        RwTexture* tex = GetModeBeamTexture(textureMode);
        if (!tex) return;

        const float halfLen = high ? kHighHalfLength : (fogMode ? kFogHalfLength : 5.5f);
        const float halfWid = high ? kHighHalfWidth : (fogMode ? kFogHalfWidth : 1.5f);
        const unsigned char r = high ? kHighR : (fogMode ? kFogR : 110);
        const unsigned char g = high ? kHighG : (fogMode ? kFogG : 115);
        const unsigned char b = high ? kHighB : (fogMode ? kFogB : 140);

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

        const float lateral = 0.42f;
        const bool singleLamp = vehicle->IsBike() || vehicle->IsBMX();
        const int firstSide = singleLamp ? 0 : -1;
        const int lastSide = singleLamp ? 0 : 1;
        for (int side = firstSide; side <= lastSide; side += 2) {
            CVector center;
            center.x = position.x + rx * (lateral * side) + fx * (kBeamStart + halfLen);
            center.y = position.y + ry * (lateral * side) + fy * (kBeamStart + halfLen);
            center.z = position.z;

            const int id = 0x4C4900 + (side > 0 ? 2 : 1);
            CShadows::StoreCarLightShadow(vehicle, id, tex, &center,
                fx * halfLen * kBeamFlip, fy * halfLen * kBeamFlip,
                rx * halfWid, ry * halfWid, r, g, b, 7.0f);
        }

        static bool logged = false;
        if (!logged) {
            logged = true;
            Log("haz en el piso: primera llamada (textura=%p)", static_cast<void*>(tex));
        }
    }

    void AddAuxiliaryHeadlights(CVehicle* vehicle) {
        if (!vehicle || !vehicle->GetMatrix()) return;
        if (g_mode != LightMode::High && g_mode != LightMode::Fog) return;

        const CVector position = vehicle->GetPosition();
        const CVector right = vehicle->GetRight();
        const CVector forward = vehicle->GetForward();
        const CVector up = vehicle->GetUp();
        const float lateral = 0.42f;
        const float forwardOffset = 1.55f;
        const float height = 0.48f;
        const float range = (g_mode == LightMode::High) ? 72.0f : 27.0f;
        const float intensity = (g_mode == LightMode::High) ? 1.15f : 0.72f;
        const CVector direction = forward;

        const CVector leftLamp = position - right * lateral + forward * forwardOffset + up * height;
        const CVector rightLamp = position + right * lateral + forward * forwardOffset + up * height;

        const u8 fog = (g_mode == LightMode::Fog) ? FOGEFF_ON : FOGEFF_OFF;
        CPointLights::AddLight(PLTYPE_SPOTLIGHT, leftLamp, direction, range,
            intensity, intensity, intensity, fog, false, vehicle);
        CPointLights::AddLight(PLTYPE_SPOTLIGHT, rightLamp, direction, range,
            intensity, intensity, intensity, fog, false, vehicle);
    }

    void ApplyMode(CVehicle* vehicle) {
        if (!vehicle) return;

        if (g_mode == LightMode::Off) {
            vehicle->m_nOverrideLights = 1;
            vehicle->bLightsOn = false;
        } else {
            vehicle->m_nOverrideLights = 2;
            vehicle->bLightsOn = true;
        }
    }

    void SetMode(LightMode mode) {
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) return;
        g_mode = mode;
        g_lastVehicle = player->m_pVehicle;
        Log("SetMode -> %s", LightModeLabel(mode));
        ApplyMode(g_lastVehicle);
    }

    bool Hit(float x, float y, float left, float top, float size) {
        return x >= left && x <= left + size && y >= top && y <= top + size;
    }

    void DrawButton(float x, float y, const CRGBA& color, bool selected) {
        const CRGBA border(15, 20, 25, 210);
        const CRGBA fill = selected ? color : CRGBA(
            static_cast<unsigned char>(color.r * 0.48f),
            static_cast<unsigned char>(color.g * 0.48f),
            static_cast<unsigned char>(color.b * 0.48f), 210);
        CRect outer(x - 2.0f, y + kButtonSize + 2.0f, x + kButtonSize + 2.0f, y - 2.0f);
        CRect inner(x, y + kButtonSize, x + kButtonSize, y);
        CSprite2d::DrawRect(outer, border);
        CSprite2d::DrawRect(inner, fill);

        const CRGBA glyph(245, 248, 250, 245);
        CRect housing(x + 24.0f, y + 35.0f, x + 37.0f, y + 13.0f);
        CSprite2d::DrawRect(housing, glyph);
        for (int i = 0; i < 4; ++i) {
            float yy = y + 14.0f + i * 6.0f;
            CRect beam(x + 8.0f, yy + 2.0f, x + 20.0f, yy);
            CSprite2d::DrawRect(beam, glyph);
        }
    }

    void DrawControls() {
        // Cuadro rojo de prueba (se ve siempre).
        CRect test(10.0f, 70.0f, 60.0f, 20.0f);
        CSprite2d::DrawRect(test, CRGBA(255, 0, 0, 255));

        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) return;

        const float sw = static_cast<float>(RsGlobal.maximumWidth);
        const float sh = static_cast<float>(RsGlobal.maximumHeight);
        if (sw <= 0.0f || sh <= 0.0f) return;

        const float scale = sh / 448.0f;
        const float size = kButtonSize * scale;
        const float gap = kGap * scale;
        const float totalWidth = (size * 4.0f) + (gap * 3.0f);
        const float x1 = (sw - totalWidth) * 0.5f;
        const float x2 = x1 + size + gap;
        const float x3 = x2 + size + gap;
        const float x4 = x3 + size + gap;
        const float y = sh - (kBottomMargin * scale) - size;

        DrawButton(x1, y, CRGBA(20, 220, 75, 235), g_mode == LightMode::Low);
        DrawButton(x2, y, CRGBA(205, 210, 215, 235), g_mode == LightMode::Off);
        DrawButton(x3, y, CRGBA(20, 145, 245, 235), g_mode == LightMode::High);
        DrawButton(x4, y, CRGBA(35, 190, 210, 235), g_mode == LightMode::Fog);
    }

    void HandleTouch(int actionType, int trackNum, int x, int y) {
        (void)trackNum;
        ++g_touchCalls;
        if (g_touchCalls <= 30) {
            Log("touch #%u action=%d x=%d y=%d pantalla=%dx%d", g_touchCalls, actionType, x, y,
                static_cast<int>(RsGlobal.maximumWidth), static_cast<int>(RsGlobal.maximumHeight));
        }
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) return;

        const float sw = static_cast<float>(RsGlobal.maximumWidth);
        const float sh = static_cast<float>(RsGlobal.maximumHeight);
        if (sw <= 0.0f || sh <= 0.0f) return;

        const float scale = sh / 448.0f;
        const float size = kButtonSize * scale;
        const float gap = kGap * scale;
        const float totalWidth = (size * 4.0f) + (gap * 3.0f);
        const float x1 = (sw - totalWidth) * 0.5f;
        const float x2 = x1 + size + gap;
        const float x3 = x2 + size + gap;
        const float x4 = x3 + size + gap;
        const float top = sh - (kBottomMargin * scale) - size;

        const float tx = static_cast<float>(x);
        const float ty = static_cast<float>(y);
        if (Hit(tx, ty, x1, top, size)) SetMode(LightMode::Low);
        else if (Hit(tx, ty, x2, top, size)) SetMode(LightMode::Off);
        else if (Hit(tx, ty, x3, top, size)) SetMode(LightMode::High);
        else if (Hit(tx, ty, x4, top, size)) SetMode(LightMode::Fog);
    }
}

ON_MOD_LOAD() {
    Log("==== VehicleLights 0.1.4: ON_MOD_LOAD ejecutado (puntero=%zu bytes) ====", sizeof(void*));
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
        if (!player) {
            g_lastVehicle = nullptr;
            return;
        }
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
            Log("  en carro: modo=%s override=%d lucesOn=%d", LightModeLabel(g_mode),
                static_cast<int>(current->m_nOverrideLights), static_cast<int>(current->bLightsOn));
        }
    };
}