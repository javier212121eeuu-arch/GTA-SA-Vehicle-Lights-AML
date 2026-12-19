#include "../src/LightMode.h"
#include "../src/Settings.h"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FALLO: %s (linea %d)\n", #c, __LINE__); ++failures; } } while (0)

static bool Near(float a, float b) { return (a > b ? a - b : b - a) < 0.0001f; }

int main() {
    // ---- ciclo de modos ----
    CHECK(NextLightMode(LightMode::Low)  == LightMode::Off);
    CHECK(NextLightMode(LightMode::Off)  == LightMode::High);
    CHECK(NextLightMode(LightMode::High) == LightMode::Fog);
    CHECK(NextLightMode(LightMode::Fog)  == LightMode::Wide);
    CHECK(NextLightMode(LightMode::Wide) == LightMode::Low);

    LightMode m = LightMode::Low;
    for (int i = 0; i < 5; ++i) m = NextLightMode(m);
    CHECK(m == LightMode::Low);

    CHECK(std::strcmp(LightModeLabel(LightMode::Low), "LOW") == 0);
    CHECK(std::strcmp(LightModeLabel(LightMode::Off), "OFF") == 0);
    CHECK(std::strcmp(LightModeLabel(LightMode::High), "HIGH") == 0);
    CHECK(std::strcmp(LightModeLabel(LightMode::Fog), "FOG") == 0);
    CHECK(std::strcmp(LightModeLabel(LightMode::Wide), "WIDE") == 0);

    // ---- ajustes: el archivo por defecto se lee igual que los valores por defecto ----
    const char* path = "vl_test_ajustes.ini";
    vl::Settings defaults;
    CHECK(vl::WriteDefault(path, defaults));
    vl::Settings loaded;
    int applied = 0, ignored = 0;
    CHECK(vl::Load(path, loaded, &applied, &ignored));
    CHECK(ignored == 0);
    CHECK(applied > 30);
    CHECK(Near(loaded.beamStart[0], defaults.beamStart[0]));
    CHECK(Near(loaded.mode[1].halfLength, defaults.mode[1].halfLength));
    CHECK(loaded.mode[2].color[1] == defaults.mode[2].color[1]);
    CHECK(Near(loaded.mode[3].spotIntensity, defaults.mode[3].spotIntensity));

    // ---- ajustes: valores del usuario, coma decimal, mayusculas, comentarios y limites ----
    FILE* f = std::fopen(path, "w");
    CHECK(f != nullptr);
    if (f) {
        std::fputs("# comentario\n"
                   "HAZ_INICIO_AUTO = 2,5   # coma decimal\r\n"
                   "alta_color = 10, 20, 300\n"
                   "baja_brillo = 99\n"
                   "focos_activos = 0\n"
                   "clave_desconocida = 7\n", f);
        std::fclose(f);
    }
    vl::Settings custom;
    CHECK(vl::Load(path, custom, &applied, &ignored));
    CHECK(applied == 4);
    CHECK(ignored == 1);
    CHECK(Near(custom.beamStart[0], 2.5f));
    CHECK(custom.mode[1].color[0] == 10 && custom.mode[1].color[1] == 20 && custom.mode[1].color[2] == 255);
    CHECK(Near(custom.mode[0].brightness, 4.0f));
    CHECK(custom.spotsEnabled == 0);

    CHECK(!vl::Load("no_existe_este_archivo.ini", custom, nullptr, nullptr));
    std::remove(path);

    if (failures == 0) std::printf("OK\n");
    return failures == 0 ? 0 : 1;
}
