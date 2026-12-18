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
#include <string>
#include <vector>
#include <sstream>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "LightMode.h"

MYMOD(net.jhonny.vehiclelights, Vehicle Lights Controller, 0.1.6-dev, Jhonny)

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

    constexpr int kButtonCount = 5;
    struct ButtonLayout { float x, y, size; };
    ButtonLayout g_buttons[kButtonCount] = {};
    bool g_layoutLoaded = false, g_editMode = false, g_dragging = false;
    int g_pressedButton = -1;
    float g_dragOffsetX = 0.0f, g_dragOffsetY = 0.0f;
    std::chrono::steady_clock::time_point g_pressStarted;
    std::chrono::steady_clock::time_point g_flashUntil;
    bool g_flashActive = false;
    char g_configPath[640] = {};
    RwTexture* g_buttonTextures[3] = {nullptr,nullptr,nullptr};
    CSprite2d g_buttonSprites[3];
    bool g_buttonTextureAttempted[3] = {false,false,false};
    const char* g_buttonFiles[3] = {"boton_bajas.png","boton_apagado.png","boton_altas.png"};
    const char* g_buttonLabels[3] = {"LOW","OFF","HIGH"};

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
        std::snprintf(g_configPath,sizeof(g_configPath),"%s/config.ini",root);
        char readme[600];
        std::snprintf(readme, sizeof(readme), "%s/LEEME.txt", root);
        FILE* f = std::fopen(readme, "w");
        if (f) {
            std::fprintf(f,
                "Vehicle Lights v0.1.6-dev - texturas PNG RGBA, 256x256 o 512x512.\n"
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
            Log("haz textura elegida: modo=%s ruta=no_disponible resultado=fallback_gpShadowHeadLightsTex",
                state.label);
            Log("PNG %s: ruta no disponible; usando textura original", state.fileName);
            return GetHeadlightTexture();
        }
        char path[640];
        std::snprintf(path, sizeof(path), "%s/%s", g_textureDirectory, state.fileName);
        int width = 0, height = 0, sourceChannels = 0;
        stbi_uc* pixels = stbi_load(path, &width, &height, &sourceChannels, 4);
        if (!pixels) {
            Log("haz textura elegida: modo=%s vehiculo=por_determinar ruta=%s resultado=fallback_gpShadowHeadLightsTex",
                state.label, path);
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
        Log("haz textura elegida: modo=%s ruta=%s resultado=personalizada", state.label, path);
        Log("PNG %s: encontrado=si dimensiones=%dx%d canales_origen=%d; textura=personalizada; raster_format=0x%X; orden_canales_escrito=RGBA",
            state.fileName, width, height, sourceChannels, rasterFormat);
        return state.texture;
    }

    // Haz con textura proyectado sobre la pista, uno por faro.
    void AddGroundBeams(CVehicle* vehicle) {
        if (!vehicle || !vehicle->GetMatrix()) return;
        const LightMode drawMode = g_flashActive ? LightMode::High : g_mode;
        if (drawMode == LightMode::Off) return;

        const bool high = (drawMode == LightMode::High);
        const bool fogMode = (drawMode == LightMode::Fog);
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
        const bool singleLamp = !vehicle->IsBike();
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
        if (!g_flashActive && g_mode != LightMode::Low && g_mode != LightMode::High && g_mode != LightMode::Fog) return;
        const LightMode lightMode = g_flashActive ? LightMode::High : g_mode;

        const CVector position = vehicle->GetPosition();
        const CVector right = vehicle->GetRight();
        const CVector forward = vehicle->GetForward();
        const CVector up = vehicle->GetUp();
        const float lateral = 0.42f;
        const float forwardOffset = 1.55f;
        const float height = 0.48f;
        const float range = (lightMode == LightMode::High) ? 72.0f : (lightMode == LightMode::Fog ? 27.0f : 25.0f);
        const float intensity = (lightMode == LightMode::High) ? 1.15f : (lightMode == LightMode::Fog ? 0.72f : 0.55f);
        const CVector direction = forward;

        const CVector leftLamp = position - right * lateral + forward * forwardOffset + up * height;
        const CVector rightLamp = position + right * lateral + forward * forwardOffset + up * height;

        const u8 fog = (lightMode == LightMode::Fog) ? FOGEFF_ON : FOGEFF_OFF;
        const float spread = (lightMode == LightMode::Fog) ? 0.20f : 0.0f;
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

    const char* VehicleTypeLabel(CVehicle* vehicle) {
        if (!vehicle) return "ninguno";
        return vehicle->IsBike() ? "moto" :
            ((vehicle->IsAutomobile() || vehicle->IsMonsterTruck() || vehicle->IsQuad()) ? "carro" : "no_soportado");
    }

    const char* ButtonLabel(int index) {
        static const char* labels[kButtonCount] = {"BAJAS", "OFF", "ALTAS", "NIEBLA", "SALUDO"};
        return (index >= 0 && index < kButtonCount) ? labels[index] : "ninguno";
    }

    void SetMode(LightMode mode) {
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player) {
            Log("diagnostico toque: SetMode rechazado; motivo=jugador_sin_vehiculo; solicitado=%s modo_actual=%s",
                LightModeLabel(mode), LightModeLabel(g_mode));
            return;
        }
        if (!IsSupportedVehicle(player->m_pVehicle)) {
            Log("diagnostico toque: SetMode rechazado; motivo=vehiculo_no_soportado tipo=%s solicitado=%s modo_actual=%s",
                VehicleTypeLabel(player->m_pVehicle), LightModeLabel(mode), LightModeLabel(g_mode));
            return;
        }
        const LightMode previous = g_mode;
        g_mode = mode;
        g_lastVehicle = player->m_pVehicle;
        Log("diagnostico modo: %s -> %s; vehiculo=%s", LightModeLabel(previous),
            LightModeLabel(g_mode), VehicleTypeLabel(g_lastVehicle));
        ApplyMode(g_lastVehicle);
    }

    bool Hit(float x, float y, float left, float top, float size) {
        return x >= left && x <= left + size && y >= top && y <= top + size;
    }


    RwTexture* LoadButtonTexture(int index) {
        if(index<0||index>=3) return nullptr;
        if(g_buttonTextureAttempted[index]) return g_buttonTextures[index];
        g_buttonTextureAttempted[index]=true;
        PrepareTextureDirectory();
        char path[640];
        if(!g_textureDirectory[0]) {
            Log("boton %s: ruta no disponible; respaldo_solido=si",g_buttonLabels[index]); return nullptr;
        }
        std::snprintf(path,sizeof(path),"%s/%s",g_textureDirectory,g_buttonFiles[index]);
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
        const float total=5.0f*size+4.0f*gap;
        const float start=(sw-total)*0.5f, y=sh-10.0f*scale-size;
        for(int i=0;i<kButtonCount;++i) g_buttons[i]={start+i*(size+gap),y,size};
    }

    std::string TrimConfigLine(const std::string& value) {
        const std::size_t first = value.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return "";
        const std::size_t last = value.find_last_not_of(" \t\r\n");
        return value.substr(first, last - first + 1);
    }

    bool ParseLegacyLayoutLine(const std::string& line, float& x, float& y, float& size) {
        return std::sscanf(line.c_str(), "%f %f %f", &x, &y, &size) == 3;
    }

    bool CopyConfigBackup() {
        if (!g_configPath[0]) return false;
        char backup[700];
        std::snprintf(backup, sizeof(backup), "%s.bak", g_configPath);
        struct stat st {};
        if (stat(backup, &st) == 0) return true;
        FILE* source = std::fopen(g_configPath, "rb");
        if (!source) return false;
        FILE* destination = std::fopen(backup, "wb");
        if (!destination) { std::fclose(source); return false; }
        char buffer[4096];
        std::size_t count = 0;
        bool ok = true;
        while ((count = std::fread(buffer, 1, sizeof(buffer), source)) > 0) {
            if (std::fwrite(buffer, 1, count, destination) != count) { ok = false; break; }
        }
        if (std::ferror(source)) ok = false;
        if (std::fflush(destination) != 0) ok = false;
        if (std::fclose(source) != 0) ok = false;
        if (std::fclose(destination) != 0) ok = false;
        if (!ok) std::remove(backup);
        return ok;
    }

    bool WriteConfigAtomically(const std::vector<std::string>& lines) {
        if (!g_configPath[0]) return false;
        char temporary[700];
        std::snprintf(temporary, sizeof(temporary), "%s.tmp", g_configPath);
        FILE* output = std::fopen(temporary, "wb");
        if (!output) return false;
        bool ok = true;
        for (const std::string& line : lines) {
            if (std::fwrite(line.data(), 1, line.size(), output) != line.size() ||
                std::fwrite("\n", 1, 1, output) != 1) { ok = false; break; }
        }
        if (std::fflush(output) != 0) ok = false;
        if (fsync(fileno(output)) != 0) ok = false;
        if (std::fclose(output) != 0) ok = false;
        if (ok && std::rename(temporary, g_configPath) == 0) return true;
        std::remove(temporary);
        return false;
    }

    const char* kButtonSections[kButtonCount] = {
        "BOTON_BAJAS", "BOTON_APAGADO", "BOTON_ALTAS", "BOTON_NIEBLA", "BOTON_SALUDO"
    };

    void SetConfigValue(std::vector<std::string>& lines, const char* section, const char* key, const char* value) {
        const std::string sectionHeader = std::string("[") + section + "]";
        bool inSection = false;
        std::size_t insertAt = lines.size();
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const std::string trimmed = TrimConfigLine(lines[i]);
            if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
                if (inSection) { insertAt = i; break; }
                inSection = (trimmed == sectionHeader);
            } else if (inSection) {
                const std::size_t equals = trimmed.find('=');
                if (equals != std::string::npos && TrimConfigLine(trimmed.substr(0, equals)) == key) {
                    lines[i] = std::string(key) + "=" + value;
                    return;
                }
            }
        }
        if (!inSection) {
            if (!lines.empty() && !TrimConfigLine(lines.back()).empty()) lines.push_back("");
            lines.push_back(sectionHeader);
            insertAt = lines.size();
        }
        lines.insert(lines.begin() + insertAt, std::string(key) + "=" + value);
    }

    void EnsureConfigDefaults(std::vector<std::string>& lines) {
        SetConfigValue(lines, "GENERAL", "version", "1");
        SetConfigValue(lines, "TEXTURAS", "directory", "textures");
        SetConfigValue(lines, "CONTROLES", "edit_mode", "0");
        SetConfigValue(lines, "SALUDO", "duration_ms", "200");
        for (int i = 0; i < kButtonCount; ++i) {
            char value[64];
            std::snprintf(value, sizeof(value), "%.2f", kButtonSize);
            SetConfigValue(lines, kButtonSections[i], "size", value);
            SetConfigValue(lines, kButtonSections[i], "x", "0");
            SetConfigValue(lines, kButtonSections[i], "y", "0");
        }
    }

    bool ReadConfigLines(std::vector<std::string>& lines) {
        FILE* input = g_configPath[0] ? std::fopen(g_configPath, "rb") : nullptr;
        if (!input) return false;
        char buffer[2048];
        while (std::fgets(buffer, sizeof(buffer), input)) {
            std::string line(buffer);
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
            lines.push_back(line);
        }
        const bool ok = !std::ferror(input);
        std::fclose(input);
        return ok;
    }

    bool LoadOrMigrateConfig(float sw, float sh) {
        std::vector<std::string> lines;
        if (!ReadConfigLines(lines)) return false;
        bool hasIniSection = false;
        for (const std::string& line : lines) {
            const std::string trimmed = TrimConfigLine(line);
            if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
                hasIniSection = true;
                break;
            }
        }

        bool migratedLegacy = false;
        if (!hasIniSection && !lines.empty()) {
            std::vector<ButtonLayout> legacy;
            for (const std::string& line : lines) {
                if (TrimConfigLine(line).empty()) continue;
                float x = 0.0f, y = 0.0f, size = 0.0f;
                if (!ParseLegacyLayoutLine(line, x, y, size) || size < 24.0f || size > 100.0f) {
                    legacy.clear();
                    break;
                }
                legacy.push_back({x, y, size});
            }
            if (!legacy.empty()) {
                if (!CopyConfigBackup()) {
                    Log("configuracion: migracion cancelada; no se pudo crear config.ini.bak");
                    return false;
                }
                lines.clear();
                for (int i = 0; i < kButtonCount; ++i) {
                    const ButtonLayout b = (i < static_cast<int>(legacy.size())) ? legacy[i] : g_buttons[i];
                    char value[64];
                    std::snprintf(value, sizeof(value), "%.2f", b.x);
                    SetConfigValue(lines, kButtonSections[i], "x", value);
                    std::snprintf(value, sizeof(value), "%.2f", b.y);
                    SetConfigValue(lines, kButtonSections[i], "y", value);
                    std::snprintf(value, sizeof(value), "%.2f", b.size);
                    SetConfigValue(lines, kButtonSections[i], "size", value);
                }
                migratedLegacy = true;
            }
        }

        if (!hasIniSection && !migratedLegacy) lines.clear();
        EnsureConfigDefaults(lines);
        if (migratedLegacy || !hasIniSection) {
            if (!WriteConfigAtomically(lines)) {
                Log("configuracion: error escribiendo migracion atomica errno=%d", errno);
                return false;
            }
            Log("configuracion: migracion formato anterior completada; respaldo=config.ini.bak");
        }

        const float scale = sh / 448.0f;
        for (int i = 0; i < kButtonCount; ++i) {
            bool gotX = false, gotY = false, gotSize = false;
            float x = 0.0f, y = 0.0f, size = 0.0f;
            std::string currentSection;
            for (const std::string& raw : lines) {
                const std::string line = TrimConfigLine(raw);
                if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
                    currentSection = line.substr(1, line.size() - 2);
                    continue;
                }
                if (currentSection != kButtonSections[i]) continue;
                const std::size_t equals = line.find('=');
                if (equals == std::string::npos) continue;
                const std::string key = TrimConfigLine(line.substr(0, equals));
                const std::string value = TrimConfigLine(line.substr(equals + 1));
                char* end = nullptr;
                const float parsed = std::strtof(value.c_str(), &end);
                if (!end || end == value.c_str() || *end != '\0') continue;
                if (key == "x") { x = parsed; gotX = true; }
                else if (key == "y") { y = parsed; gotY = true; }
                else if (key == "size") { size = parsed; gotSize = true; }
            }
            if (gotX && gotY && gotSize && size >= 24.0f && size <= 100.0f && (x != 0.0f || y != 0.0f))
                g_buttons[i] = {x * scale, y * scale, size * scale};
        }
        return true;
    }

    void LoadLayout(float sw,float sh) {
        if(g_layoutLoaded) return;
        g_layoutLoaded=true;
        SetDefaultLayout(sw,sh);
        if (!g_configPath[0]) { Log("configuracion: ruta no disponible; valores por defecto"); return; }
        struct stat st {};
        if (stat(g_configPath, &st) != 0) {
            std::vector<std::string> fresh;
            EnsureConfigDefaults(fresh);
            if (!WriteConfigAtomically(fresh))
                Log("configuracion: no se pudo crear config.ini errno=%d", errno);
            else
                Log("configuracion: config.ini nuevo creado con secciones predeterminadas");
            return;
        }
        if (!LoadOrMigrateConfig(sw,sh))
            Log("configuracion: lectura/migracion fallida; se conservan valores por defecto y archivo original");
        else
            Log("configuracion: INI cargado; claves ajenas conservadas");
    }

    void SaveLayout(float sh) {
        if(!g_configPath[0]) { Log("configuracion: ruta no disponible; no guardada"); return; }
        std::vector<std::string> lines;
        if (!ReadConfigLines(lines)) {
            Log("configuracion: no se pudo leer antes de guardar; no se sobrescribe");
            return;
        }
        if (!CopyConfigBackup()) {
            Log("configuracion: no se pudo crear/verificar respaldo; guardado cancelado");
            return;
        }
        const float scale=sh/448.0f;
        for(int i=0;i<kButtonCount;++i) {
            char value[64];
            std::snprintf(value,sizeof(value),"%.2f",g_buttons[i].x/scale);
            SetConfigValue(lines,kButtonSections[i],"x",value);
            std::snprintf(value,sizeof(value),"%.2f",g_buttons[i].y/scale);
            SetConfigValue(lines,kButtonSections[i],"y",value);
            std::snprintf(value,sizeof(value),"%.2f",g_buttons[i].size/scale);
            SetConfigValue(lines,kButtonSections[i],"size",value);
        }
        EnsureConfigDefaults(lines);
        if (!WriteConfigAtomically(lines)) {
            Log("configuracion: error guardando atomico errno=%d",errno);
            return;
        }
        Log("configuracion: guardada atomica; claves ajenas conservadas archivo=%s",g_configPath);
    }

    bool IsSupportedVehicle(CVehicle* v) {
        return v&&(v->IsAutomobile()||v->IsMonsterTruck()||v->IsQuad()||v->IsBike());
    }

    void DrawButton(float x,float y,float size,int index,const CRGBA& color,bool selected) {
        const CRGBA border(15,20,25,210);
        const CRGBA fill=selected?color:CRGBA((unsigned char)(color.r*0.48f),(unsigned char)(color.g*0.48f),(unsigned char)(color.b*0.48f),210);
        CRect outer(x-2,y+size+2,x+size+2,y-2),inner(x,y+size,x+size,y);
        CSprite2d::DrawRect(outer,selected?CRGBA(255,235,80,255):border);
        RwTexture* texture=index<3?LoadButtonTexture(index):nullptr;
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
        const CRGBA colors[kButtonCount]={CRGBA(20,220,75,235),CRGBA(205,210,215,235),CRGBA(20,145,245,235),CRGBA(35,190,210,235),CRGBA(245,180,35,235)};
        for(int i=0;i<kButtonCount;++i)
            DrawButton(g_buttons[i].x,g_buttons[i].y,g_buttons[i].size,i,colors[i],
                (i==0&&g_mode==LightMode::Low)||(i==1&&g_mode==LightMode::Off)||(i==2&&g_mode==LightMode::High)||(i==3&&g_mode==LightMode::Fog));
        if(g_editMode) CSprite2d::DrawRect(CRect(10,70,110,35),CRGBA(245,180,35,235));
    }

    void HandleTouch(int actionType,int trackNum,int x,int y) {
        (void)trackNum;
        ++g_touchCalls;
        CPlayerPed* player = GetPlayerInVehicle();
        if (!player || !IsSupportedVehicle(player->m_pVehicle)) {
            g_pressedButton = -1;
            return;
        }

        const float sw = static_cast<float>(RsGlobal.maximumWidth);
        const float sh = static_cast<float>(RsGlobal.maximumHeight);
        if (sw <= 0.0f || sh <= 0.0f) return;
        LoadLayout(sw, sh);

        const float tx = static_cast<float>(x);
        const float ty = static_cast<float>(y);
        const auto now = std::chrono::steady_clock::now();

        // Mantener la edicion (pulsacion larga y arrastre) de 0.1.5.
        // Fuera de edicion, la seleccion se basa en coordenadas en CUALQUIER
        // evento tactil, como en 0.1.4; no exige la pareja DOWN/UP.
        if (!g_editMode && g_pressedButton < 0 && actionType != 0) {
            for (int i = 0; i < kButtonCount; ++i) {
                if (!Hit(tx, ty, g_buttons[i].x, g_buttons[i].y, g_buttons[i].size)) continue;
                Log("diagnostico toque: evento_directo action=%d boton=%s indice=%d x=%d y=%d vehiculo=%s modo=%s",
                    actionType, ButtonLabel(i), i, x, y, VehicleTypeLabel(player->m_pVehicle), LightModeLabel(g_mode));
                const LightMode before = g_mode;
                switch (i) {
                    case 0: SetMode(LightMode::Low); break;
                    case 1: SetMode(LightMode::Off); break;
                    case 2: SetMode(LightMode::High); break;
                    case 3: SetMode(LightMode::Fog); break;
                    case 4:
                        g_flashActive = true;
                        g_flashUntil = now + std::chrono::milliseconds(200);
                        Log("saludo: destello iniciado duracion_ms=200 modo_anterior=%s", LightModeLabel(g_mode));
                        break;
                }
                Log("diagnostico resultado toque: boton=%s modo_anterior=%s modo_nuevo=%s vehiculo=%s",
                    ButtonLabel(i), LightModeLabel(before), LightModeLabel(g_mode), VehicleTypeLabel(player->m_pVehicle));
                return;
            }
        }

        if (actionType == 0) {
            Log("diagnostico toque: DOWN x=%d y=%d vehiculo=%s modo=%s edit_mode=%d",
                x, y, VehicleTypeLabel(player->m_pVehicle), LightModeLabel(g_mode), g_editMode ? 1 : 0);
            g_pressedButton = -1;
            g_dragging = false;
            g_pressStarted = now;
            if (g_editMode && tx >= 10 && tx <= 110 && ty >= 35 && ty <= 70) {
                SetDefaultLayout(sw, sh);
                SaveLayout(sh);
                g_editMode = false;
                Log("configuracion: restablecida; edicion finalizada");
                return;
            }
            for (int i = 0; i < kButtonCount; ++i) {
                if (!Hit(tx, ty, g_buttons[i].x, g_buttons[i].y, g_buttons[i].size)) continue;
                g_pressedButton = i;
                g_dragOffsetX = tx - g_buttons[i].x;
                g_dragOffsetY = ty - g_buttons[i].y;
                g_dragging = g_editMode;
                Log("diagnostico toque: boton_detectado=%s indice=%d", ButtonLabel(i), i);
                break;
            }
            return;
        }

        if (actionType == 2 && g_pressedButton >= 0) {
            const long held = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_pressStarted).count();
            if (!g_editMode && held >= 500) {
                g_editMode = true;
                g_dragging = true;
                Log("edicion: iniciada boton=%d", g_pressedButton);
            }
            if (g_editMode && g_dragging) {
                ButtonLayout& b = g_buttons[g_pressedButton];
                b.x = std::max(0.0f, std::min(sw - b.size, tx - g_dragOffsetX));
                b.y = std::max(0.0f, std::min(sh - b.size, ty - g_dragOffsetY));
            }
            return;
        }

        if (actionType == 1) {
            if (g_pressedButton >= 0) {
                Log("diagnostico toque: UP boton=%s indice=%d x=%d y=%d vehiculo=%s modo=%s",
                    ButtonLabel(g_pressedButton), g_pressedButton, x, y,
                    VehicleTypeLabel(player->m_pVehicle), LightModeLabel(g_mode));
                const long held = std::chrono::duration_cast<std::chrono::milliseconds>(now - g_pressStarted).count();
                if (!g_editMode && held >= 500) {
                    g_editMode = true;
                    Log("edicion: iniciada boton=%d", g_pressedButton);
                } else if (g_editMode) {
                    const float localX = tx - g_buttons[g_pressedButton].x;
                    const float localY = ty - g_buttons[g_pressedButton].y;
                    const float edge = g_buttons[g_pressedButton].size * 0.22f;
                    const float delta = 5.0f * (sh / 448.0f);
                    if (localX < edge || localY < edge ||
                        localX > g_buttons[g_pressedButton].size - edge ||
                        localY > g_buttons[g_pressedButton].size - edge)
                        g_buttons[g_pressedButton].size = std::max(24.0f * (sh / 448.0f), g_buttons[g_pressedButton].size - delta);
                    else
                        g_buttons[g_pressedButton].size = std::min(100.0f * (sh / 448.0f), g_buttons[g_pressedButton].size + delta);
                    Log("edicion: tamano boton=%d nuevo=%.1f", g_pressedButton, g_buttons[g_pressedButton].size);
                    SaveLayout(sh);
                } else {
                    const int selected = g_pressedButton;
                    const LightMode before = g_mode;
                    switch (selected) {
                        case 0: SetMode(LightMode::Low); break;
                        case 1: SetMode(LightMode::Off); break;
                        case 2: SetMode(LightMode::High); break;
                        case 3: SetMode(LightMode::Fog); break;
                        case 4:
                            g_flashActive = true;
                            g_flashUntil = now + std::chrono::milliseconds(200);
                            Log("saludo: destello iniciado duracion_ms=200 modo_anterior=%s", LightModeLabel(g_mode));
                            break;
                    }
                    Log("diagnostico resultado toque: boton=%s modo_anterior=%s modo_nuevo=%s vehiculo=%s",
                        ButtonLabel(selected), LightModeLabel(before), LightModeLabel(g_mode), VehicleTypeLabel(player->m_pVehicle));
                }
            }
            g_pressedButton = -1;
            g_dragging = false;
        }
    }
}

ON_MOD_LOAD() {
    Log("==== VehicleLights 0.1.6-dev: ON_MOD_LOAD ejecutado (puntero=%zu bytes) ====", sizeof(void*));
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
            Log("  en carro: modo=%s override=%d lucesOn=%d", LightModeLabel(g_mode),
                static_cast<int>(current->m_nOverrideLights), static_cast<int>(current->bLightsOn));
        }
    };
}