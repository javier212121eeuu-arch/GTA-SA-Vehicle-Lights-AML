#include "../src/LightMode.h"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FALLO: %s (linea %d)\n", #c, __LINE__); ++failures; } } while (0)

int main() {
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

    if (failures == 0) std::printf("OK\n");
    return failures == 0 ? 0 : 1;
}
