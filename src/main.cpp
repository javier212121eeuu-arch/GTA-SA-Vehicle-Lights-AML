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

MYMOD(net.jhonny.vehiclelights, Vehicle Lights Controller, 0.1.7-dev, Jhonny)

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

    constexpr float kButtonSize = 43.0f;
    constexpr float kGap = 7.0f;
    constexpr float kBottomMargin = 10.0f;

    // ---- Ajustes del haz proyectado en el piso ----
    constexpr float kBeamFlip = 1.0f;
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



    enum class BeamTextureMode { Low=0, Wide=1, High=2, Fog=3 };
    struct BeamTextureState { const char* fileName; const char* label; RwTexture* texture; bool attempted; };
    BeamTextureState g_beamTextures[8] = {
        {"haz_carro_baja.png","CARRO_BAJA",nullptr,false},{"haz_carro_amplia.png","CARRO_AMPLIA",nullptr,false},
        {"haz_carro_alta.png","CARRO_ALTA",nullptr,false},{"haz_carro_niebla.png","CARRO_NIEBLA",nullptr,false},
        {"haz_moto_baja.png","MOTO_BAJA",nullptr,false},{"haz_moto_amplia.png","MOTO_AMPLIA",nullptr,false},
        {"haz_moto_alta.png","MOTO_ALTA",nullptr,false},{"haz_moto_niebla.png","MOTO_NIEBLA",nullptr,false}
    };
    constexpr int kButtonTextureCount=6;
    RwTexture* g_buttonTextures[kButtonTextureCount]={};
    CSprite2d g_buttonSprites[kButtonTextureCount];
    bool g_buttonTextureAttempted[kButtonTextureCount]={};
    const char* g_buttonFiles[kButtonTextureCount]={"boton_bajas.png","boton_apagado.png","boton_altas.png","boton_niebla.png","boton_saludo.png","boton_amplia.png"};
    const char* g_buttonLabels[kButtonTextureCount]={"BAJAS","APAGADO","ALTAS","NIEBLA","SALUDO","AMPLIA"};
    const char* g_effectFiles[3]={"corona_faro.png","destello_saludo.png","reflejo_suelo.png"};
    RwTexture* g_perPixelHeadlightTexture=nullptr;
    char g_textureBase[512]={};
    std::vector<std::string> g_textureDirectories;
    bool g_textureDirectoryReady=false;
    float g_beamStartMeters=1.0f;
    float g_beamLengthMultiplier=1.0f;

    bool EnsureDirectory(const char* path) {
        if(!path||!*path) return false;
        struct stat info{};
        if(stat(path,&info)==0) return S_ISDIR(info.st_mode);
        if(mkdir(path,0775)==0) return true;
        return errno==EEXIST&&stat(path,&info)==0&&S_ISDIR(info.st_mode);
    }

    std::string TrimPathValue(const std::string& value) {
        const std::size_t first=value.find_first_not_of(" \\t\\r\\n");
        if(first==std::string::npos) return "";
        const std::size_t last=value.find_last_not_of(" \\t\\r\\n");
        return value.substr(first,last-first+1);
    }

    void LoadTextureSearchPaths() {
        const char* config=(aml!=nullptr)?aml->GetConfigPath():nullptr;
        if(!config||!*config) { Log("texturas: ERROR GetConfigPath no disponible"); return; }
        std::string configDir(config);
        while(configDir.size()>1&&configDir.back()=='/') configDir.pop_back();
        const std::size_t slash=configDir.find_last_of('/');
        if(slash==std::string::npos) { Log("texturas: ERROR derivando carpeta base desde %s",config); return; }
        const std::string base=slash==0?"/":configDir.substr(0,slash);
        std::snprintf(g_textureBase,sizeof(g_textureBase),"%s",base.c_str());
        const std::string vehicleConfig=configDir+"/VehicleLights";
        if(!EnsureDirectory(vehicleConfig.c_str())) { Log("texturas: ERROR carpeta config=%s errno=%d",vehicleConfig.c_str(),errno); return; }
        std::snprintf(g_configPath,sizeof(g_configPath),"%s/config.ini",vehicleConfig.c_str());
        std::string configured;
        FILE* ini=std::fopen(g_configPath,"rb");
        if(ini) {
            char line[2048]; bool inRoutes=false;
            while(std::fgets(line,sizeof(line),ini)) {
                std::string raw=TrimPathValue(line);
                if(raw.empty()||raw[0]=='#'||raw[0]==';') continue;
                if(raw.front()=='['&&raw.back()==']') { inRoutes=(raw=="[RUTAS]"); continue; }
                if(inRoutes) {
                    const std::size_t eq=raw.find('=');
                    if(eq!=std::string::npos&&TrimPathValue(raw.substr(0,eq))=="carpetas_textura") { configured=TrimPathValue(raw.substr(eq+1)); break; }
                }
            }
            std::fclose(ini);
        }
        if(configured.empty()) configured="iconos_botones,efectos_luces_suelo,configs/VehicleLights/textures,textures";
        std::stringstream paths(configured); std::string item;
        while(std::getline(paths,item,',')) {
            item=TrimPathValue(item); if(item.empty()) continue;
            g_textureDirectories.push_back(item[0]=='/'?item:base+"/"+item);
        }
        Log("texturas: carpeta_base=%s GetConfigPath=%s",g_textureBase,config);
        for(std::size_t i=0;i<g_textureDirectories.size();++i) {
            struct stat st{}; const bool exists=stat(g_textureDirectories[i].c_str(),&st)==0&&S_ISDIR(st.st_mode);
            Log("texturas: carpeta_busqueda[%zu]=%s existe=%s",i+1,g_textureDirectories[i].c_str(),exists?"si":"no");
        }
    }

    bool FindTextureFile(const char* name,std::string& path,long long& bytes) {
        for(const std::string& dir:g_textureDirectories) {
            const std::string candidate=dir+"/"+name; struct stat st{};
            if(stat(candidate.c_str(),&st)==0&&S_ISREG(st.st_mode)) { path=candidate; bytes=static_cast<long long>(st.st_size); return true; }
        }
        return false;
    }

    RwTexture* DecodeTextureFile(const char* name,const char* label,bool beamFallback) {
        std::string path; long long bytes=0;
        if(!FindTextureFile(name,path,bytes)) {
            Log("PNG %s: carpeta=no encontrado tamano=0 decode=no_encontrado respaldo=%s",name,beamFallback?"gpShadowHeadLightsTex":"color_solido");
            return beamFallback?GetHeadlightTexture():nullptr;
        }
        int w=0,h=0,c=0; stbi_uc* pixels=stbi_load(path.c_str(),&w,&h,&c,4);
        if(!pixels) {
            Log("PNG %s: carpeta=%s tamano=%lld decode=fallo motivo=%s respaldo=%s",name,path.c_str(),bytes,stbi_failure_reason()?stbi_failure_reason():"desconocido",beamFallback?"gpShadowHeadLightsTex":"color_solido");
            return beamFallback?GetHeadlightTexture():nullptr;
        }
        RwImage* image=RwImageCreate(w,h,32);
        if(!image||!RwImageAllocatePixels(image)||!image->cpPixels||image->stride<w*4) {
            if(image) RwImageDestroy(image); stbi_image_free(pixels);
            Log("PNG %s: carpeta=%s tamano=%lld decode=ok RwImage=fallo respaldo=%s",name,path.c_str(),bytes,beamFallback?"gpShadowHeadLightsTex":"color_solido");
            return beamFallback?GetHeadlightTexture():nullptr;
        }
        for(int y=0;y<h;++y) std::memcpy(image->cpPixels+y*image->stride,pixels+y*w*4,w*4);
        stbi_image_free(pixels);
        RwTexture* texture=TextureUtils::CreateFromImage(image,name,rwFILTERLINEAR); RwImageDestroy(image);
        if(!texture||!texture->raster) {
            if(texture) RwTextureDestroy(texture);
            Log("PNG %s: carpeta=%s tamano=%lld decode=ok textura=fallo respaldo=%s",name,path.c_str(),bytes,beamFallback?"gpShadowHeadLightsTex":"color_solido");
            return beamFallback?GetHeadlightTexture():nullptr;
        }
        Log("PNG %s: carpeta=%s tamano=%lld decode=ok dimensiones=%dx%d canales=%d salida=RGBA textura=personalizada etiqueta=%s",name,path.c_str(),bytes,w,h,c,label?label:"-");
        return texture;
    }

    void PrepareTextureDirectory() {
        if(g_textureDirectoryReady) return;
        g_textureDirectoryReady=true;
        LoadTextureSearchPaths();
        for(int i=0;i<8;++i) { g_beamTextures[i].attempted=true; g_beamTextures[i].texture=DecodeTextureFile(g_beamTextures[i].fileName,g_beamTextures[i].label,true); }
        for(int i=0;i<kButtonTextureCount;++i) { g_buttonTextureAttempted[i]=true; g_buttonTextures[i]=DecodeTextureFile(g_buttonFiles[i],g_buttonLabels[i],false); }
        // Textura suave del paquete PerPixelHeadlight: se integra al sistema RenderWare del mod.
        g_perPixelHeadlightTexture=DecodeTextureFile("headlight.png","PERPIXEL_HEADLIGHT",false);
        for(const char* name:g_effectFiles) {
            std::string path; long long bytes=0;
            if(FindTextureFile(name,path,bytes)) Log("PNG efecto %s: carpeta=%s tamano=%lld decode=no_solicitado solo_verificacion=si",name,path.c_str(),bytes);
            else Log("PNG efecto %s: carpeta=no encontrado tamano=0 decode=no_solicitado solo_verificacion=si",name);
        }
    }

    RwTexture* GetModeBeamTexture(BeamTextureMode mode,bool motorcycle) {
        const int index=(motorcycle?4:0)+static_cast<int>(mode);
        if(index<0||index>=8) return GetHeadlightTexture();
        if(g_beamTextures[index].texture) return g_beamTextures[index].texture;
        if(g_perPixelHeadlightTexture) return g_perPixelHeadlightTexture;
        return GetHeadlightTexture();
    }

    // Haz con textura proyectado sobre la pista, uno por faro.
    void AddGroundBeams(CVehicle* vehicle) {
        if (!vehicle || !vehicle->GetMatrix()) return;
        const LightMode drawMode = g_flashActive ? LightMode::High : g_mode;
        if (drawMode == LightMode::Off) return;

        const bool high = (drawMode == LightMode::High);
        const bool fogMode = (drawMode == LightMode::Fog);
        PrepareTextureDirectory();
        const BeamTextureMode textureMode = high ? BeamTextureMode::High :
            (fogMode ? BeamTextureMode::Fog : BeamTextureMode::Low);
        RwTexture* tex = GetModeBeamTexture(textureMode, vehicle->IsBike());
        if (!tex) return;

        const float halfLen = (high ? kHighHalfLength : (fogMode ? kFogHalfLength : 5.5f)) * g_beamLengthMultiplier;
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

        // Los automoviles proyectan un haz por faro; las motos conservan su faro central.
        const float lateral = vehicle->IsBike() ? 0.0f : 0.42f;
        const int firstSide = vehicle->IsBike() ? 0 : -1;
        const int lastSide = vehicle->IsBike() ? 0 : 1;
        for (int side = firstSide; side <= lastSide; side += (firstSide == 0 ? 1 : 2)) {
            CVector center;
            center.x = position.x + rx * (lateral * side) + fx * (g_beamStartMeters + halfLen);
            center.y = position.y + ry * (lateral * side) + fy * (g_beamStartMeters + halfLen);
            center.z = position.z;

            const int id = 0x4C4900 + (side < 0 ? 1 : (side > 0 ? 2 : 3));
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
        if(index<0||index>=kButtonTextureCount) return nullptr;
        if(!g_buttonTextureAttempted[index]) PrepareTextureDirectory();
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

    void SetConfigValueIfMissing(std::vector<std::string>& lines,const char* section,const char* key,const char* value) {
        const std::string header=std::string("[")+section+"]"; bool inSection=false;
        for(const std::string& raw:lines) {
            const std::string line=TrimConfigLine(raw);
            if(line.size()>=2&&line.front()=='['&&line.back()==']') { inSection=(line==header); continue; }
            if(inSection) { const std::size_t eq=line.find('='); if(eq!=std::string::npos&&TrimConfigLine(line.substr(0,eq))==key) return; }
        }
        SetConfigValue(lines,section,key,value);
    }

    void EnsureConfigDefaults(std::vector<std::string>& lines) {
        SetConfigValueIfMissing(lines,"GENERAL","version","1");
        SetConfigValueIfMissing(lines,"TEXTURAS","directory","textures");
        SetConfigValueIfMissing(lines,"CONTROLES","edit_mode","0");
        SetConfigValueIfMissing(lines,"SALUDO","duration_ms","200");
        SetConfigValueIfMissing(lines,"RUTAS","carpetas_textura","iconos_botones,efectos_luces_suelo,configs/VehicleLights/textures,textures");
        SetConfigValueIfMissing(lines,"HAZ","haz_distancia_inicio","1.0");
        SetConfigValueIfMissing(lines,"HAZ","haz_largo","1.0");
        for(int i=0;i<kButtonCount;++i) {
            char value[64]; std::snprintf(value,sizeof(value),"%.2f",kButtonSize);
            SetConfigValueIfMissing(lines,kButtonSections[i],"size",value);
            SetConfigValueIfMissing(lines,kButtonSections[i],"x","0");
            SetConfigValueIfMissing(lines,kButtonSections[i],"y","0");
        }
    }

    bool ConfigHasRequiredDefaults(const std::vector<std::string>& before,const std::vector<std::string>& after) {
        return before==after;
    }

    void LoadBeamConfig(const std::vector<std::string>& lines) {
        g_beamStartMeters=1.0f; g_beamLengthMultiplier=1.0f;
        std::string section;
        for(const std::string& raw:lines) {
            const std::string line=TrimConfigLine(raw);
            if(line.size()>=2&&line.front()=='['&&line.back()==']') { section=line.substr(1,line.size()-2); continue; }
            if(section!="HAZ") continue;
            const std::size_t eq=line.find('='); if(eq==std::string::npos) continue;
            const std::string key=TrimConfigLine(line.substr(0,eq));
            const std::string value=TrimConfigLine(line.substr(eq+1));
            char* end=nullptr; const float parsed=std::strtof(value.c_str(),&end);
            if(!end||end==value.c_str()||*end!='\0'||!std::isfinite(parsed)||parsed<0.0f) continue;
            if(key=="haz_distancia_inicio") g_beamStartMeters=parsed;
            else if(key=="haz_largo") g_beamLengthMultiplier=parsed;
        }
        Log("HAZ: haz_distancia_inicio=%.3f metros haz_largo=%.3f",g_beamStartMeters,g_beamLengthMultiplier);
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
        const std::vector<std::string> beforeDefaults=lines;
        EnsureConfigDefaults(lines);
        const bool defaultsAdded=(beforeDefaults!=lines);
        if (migratedLegacy || !hasIniSection || defaultsAdded) {
            if (!CopyConfigBackup()) {
                Log("configuracion: no se pudo crear config.ini.bak; cambios de defaults cancelados");
                return false;
            }
            if (!WriteConfigAtomically(lines)) {
                Log("configuracion: error escribiendo migracion atomica errno=%d", errno);
                return false;
            }
            Log("configuracion: defaults/migracion guardados atomicamente; respaldo=config.ini.bak");
        }

        LoadBeamConfig(lines);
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
        RwTexture* texture=index<kButtonTextureCount?LoadButtonTexture(index):nullptr;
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
            g_pressStarted = std::chrono::steady_clock::time_point{};
            g_dragging = false;
            return;
        }

        const float sw = static_cast<float>(RsGlobal.maximumWidth);
        const float sh = static_cast<float>(RsGlobal.maximumHeight);
        if (sw <= 0.0f || sh <= 0.0f) return;
        LoadLayout(sw, sh);

        const float tx = static_cast<float>(x);
        const float ty = static_cast<float>(y);
        const auto now = std::chrono::steady_clock::now();

        // Maquina de estados del juego: 2=PRESIONAR, 3=MOVER, 1=SOLTAR.
        if (actionType == 2) {
            g_pressedButton = -1;
            g_dragging = false;

            for (int i = 0; i < kButtonCount; ++i) {
                if (!Hit(tx, ty, g_buttons[i].x, g_buttons[i].y, g_buttons[i].size)) continue;
                g_pressedButton = i;
                g_pressStarted = now;
                g_dragOffsetX = tx - g_buttons[i].x;
                g_dragOffsetY = ty - g_buttons[i].y;
                g_dragging = g_editMode;
                Log("diagnostico toque: boton_tocado=%s indice=%d action=2 x=%d y=%d vehiculo=%s modo=%s",
                    ButtonLabel(i), i, x, y, VehicleTypeLabel(player->m_pVehicle), LightModeLabel(g_mode));
                return;
            }

            // Un toque fuera de los botones no inicia ninguna accion.
            g_pressStarted = std::chrono::steady_clock::time_point{};
            return;
        }

        if (actionType == 3) {
            if (g_pressedButton < 0) return;

            const long held = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - g_pressStarted).count();
            if (!g_editMode) {
                if (held < 500) return;
                g_editMode = true;
                g_dragging = true;
                Log("edicion: iniciada por pulsacion larga boton=%s indice=%d",
                    ButtonLabel(g_pressedButton), g_pressedButton);
            }

            if (g_editMode && g_dragging) {
                ButtonLayout& button = g_buttons[g_pressedButton];
                button.x = std::max(0.0f, std::min(sw - button.size, tx - g_dragOffsetX));
                button.y = std::max(0.0f, std::min(sh - button.size, ty - g_dragOffsetY));
            }
            return;
        }

        if (actionType == 1) {
            if (g_pressedButton >= 0) {
                const int selected = g_pressedButton;
                const bool releasedOnSameButton =
                    Hit(tx, ty, g_buttons[selected].x, g_buttons[selected].y, g_buttons[selected].size);

                Log("diagnostico toque: SOLTAR boton=%s indice=%d mismo_boton=%d x=%d y=%d vehiculo=%s modo=%s edit_mode=%d",
                    ButtonLabel(selected), selected, releasedOnSameButton ? 1 : 0, x, y,
                    VehicleTypeLabel(player->m_pVehicle), LightModeLabel(g_mode), g_editMode ? 1 : 0);

                if (g_editMode) {
                    SaveLayout(sh);
                } else if (releasedOnSameButton) {
                    const LightMode before = g_mode;
                    switch (selected) {
                        case 0: SetMode(LightMode::Low); break;
                        case 1: SetMode(LightMode::Off); break;
                        case 2: SetMode(LightMode::High); break;
                        case 3: SetMode(LightMode::Fog); break;
                        case 4:
                            g_flashActive = true;
                            g_flashUntil = now + std::chrono::milliseconds(200);
                            Log("saludo: destello iniciado duracion_ms=200 modo_anterior=%s",
                                LightModeLabel(g_mode));
                            break;
                    }
                    Log("diagnostico resultado toque: boton=%s modo_anterior=%s modo_nuevo=%s vehiculo=%s",
                        ButtonLabel(selected), LightModeLabel(before), LightModeLabel(g_mode),
                        VehicleTypeLabel(player->m_pVehicle));
                }
            }

            g_pressedButton = -1;
            g_pressStarted = std::chrono::steady_clock::time_point{};
            g_dragging = false;
            return;
        }
    }
}

ON_MOD_LOAD() {
    Log("==== VehicleLights 0.1.7-dev: ON_MOD_LOAD ejecutado (puntero=%zu bytes) ====", sizeof(void*));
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