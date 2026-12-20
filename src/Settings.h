#pragma once

// Ajustes editables del mod (archivo ajustes.ini). No depende del juego ni del PSDK,
// asi que tambien se puede probar en cualquier PC.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vl {

struct ModeSettings {
    float halfLength;     // largo del haz en el piso (mitad, en metros)
    float halfWidth;      // ancho del haz en el piso (mitad, en metros)
    float brightness;     // multiplicador de brillo del haz
    int   color[3];       // color base RGB del haz (0..255)
    float spotIntensity;  // intensidad del foco auxiliar (el que ilumina el entorno)
    float spotRange;      // alcance del foco auxiliar
};

struct Settings {
    // ---- general ----
    int   invertBeam = 0;            // 1 = invierte el sentido del haz
    float globalBrightness = 1.0f;   // multiplica el brillo de todos los haces
    float reflectionStrength = 0.0f;
    float fadeMs = 250.0f;           // tiempo en que la luz aparece al cambiar de modo
    float flashMs = 200.0f;          // duracion del destello del boton SALUDO (0 = desactivado)

    // ---- posicion de los haces en el piso (indice 0 = carro, 1 = moto) ----
    float beamStart[2]   = {2.0f, 2.0f};    // borde delantero del haz, alineado con la posicion de los faros
    float beamSpacing[2] = {0.42f, 0.25f};  // separacion de cada haz respecto al centro
    float beamShift[2]   = {0.0f, 0.0f};    // desplaza el par de haces (+ derecha, - izquierda)
    float beamZ = 0.0f;                     // altura extra del haz

    // ---- focos auxiliares (iluminan el entorno; son los que dan el destello) ----
    int   spotsEnabled = 1;
    float spotSide = 0.42f;
    float spotForward = 2.0f;
    float spotHeight = 0.48f;

    // indices: 0 baja, 1 alta, 2 niebla, 3 amplia
    ModeSettings mode[4] = {
        {5.5f, 1.5f, 1.0f, { 95,  92,  82}, 0.30f, 25.0f},
        {9.0f, 2.2f, 1.0f, {120, 117, 106}, 0.60f, 72.0f},
        {5.0f, 3.2f, 1.0f, {110,  92,  55}, 0.40f, 27.0f},
        {6.5f, 4.2f, 1.0f, {105, 102,  92}, 0.45f, 32.0f},
    };
};

inline float Clamp(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

// Acepta "0.5" y tambien "0,5" (coma decimal).
inline bool ParseFloat(const char* text, float& out) {
    char buf[64];
    std::size_t n = 0;
    while (text[n] && n < sizeof(buf) - 1) {
        buf[n] = (text[n] == ',') ? '.' : text[n];
        ++n;
    }
    buf[n] = '\0';
    char* end = nullptr;
    const float value = std::strtof(buf, &end);
    if (end == buf) return false;
    out = value;
    return true;
}

// Acepta "95 92 82" o "95,92,82".
inline bool ParseColor(const char* text, int out[3]) {
    int values[3] = {0, 0, 0};
    int count = 0;
    const char* p = text;
    while (count < 3) {
        while (*p == ' ' || *p == ',' || *p == ';' || *p == '\t') ++p;
        if (!*p) break;
        char* end = nullptr;
        const long v = std::strtol(p, &end, 10);
        if (end == p) return false;
        values[count++] = static_cast<int>(v);
        p = end;
    }
    if (count != 3) return false;
    for (int i = 0; i < 3; ++i) out[i] = std::max(0, std::min(255, values[i]));
    return true;
}

inline bool ApplyKey(Settings& s, const char* key, const char* val) {
    float f = 0.0f;
    auto num = [&](float& dst, float lo, float hi) {
        if (!ParseFloat(val, f)) return false;
        dst = Clamp(f, lo, hi);
        return true;
    };
    auto flag = [&](int& dst) {
        if (!ParseFloat(val, f)) return false;
        dst = (f >= 0.5f) ? 1 : 0;
        return true;
    };

    if (!std::strcmp(key, "haz_invertir"))       return flag(s.invertBeam);
    if (!std::strcmp(key, "brillo_global"))      return num(s.globalBrightness, 0.0f, 4.0f);
    if (!std::strcmp(key, "reflejo_brillo"))     return num(s.reflectionStrength, 0.0f, 2.0f);
    if (!std::strcmp(key, "aparecer_ms"))        return num(s.fadeMs, 0.0f, 3000.0f);
    if (!std::strcmp(key, "saludo_ms"))          return num(s.flashMs, 0.0f, 3000.0f);

    if (!std::strcmp(key, "haz_inicio_auto"))    return num(s.beamStart[0], -5.0f, 10.0f);
    if (!std::strcmp(key, "haz_inicio_moto"))    return num(s.beamStart[1], -5.0f, 10.0f);
    if (!std::strcmp(key, "haz_separacion_auto")) return num(s.beamSpacing[0], 0.0f, 3.0f);
    if (!std::strcmp(key, "haz_separacion_moto")) return num(s.beamSpacing[1], 0.0f, 3.0f);
    if (!std::strcmp(key, "haz_lado_auto"))      return num(s.beamShift[0], -3.0f, 3.0f);
    if (!std::strcmp(key, "haz_lado_moto"))      return num(s.beamShift[1], -3.0f, 3.0f);
    if (!std::strcmp(key, "haz_altura"))         return num(s.beamZ, -2.0f, 2.0f);

    if (!std::strcmp(key, "focos_activos"))      return flag(s.spotsEnabled);
    if (!std::strcmp(key, "foco_lateral"))       return num(s.spotSide, 0.0f, 3.0f);
    if (!std::strcmp(key, "foco_adelante"))      return num(s.spotForward, -5.0f, 10.0f);
    if (!std::strcmp(key, "foco_altura"))        return num(s.spotHeight, -2.0f, 4.0f);

    static const char* const names[4] = {"baja", "alta", "niebla", "amplia"};
    for (int i = 0; i < 4; ++i) {
        ModeSettings& m = s.mode[i];
        char k[48];
        std::snprintf(k, sizeof(k), "%s_largo", names[i]);
        if (!std::strcmp(key, k)) return num(m.halfLength, 0.5f, 40.0f);
        std::snprintf(k, sizeof(k), "%s_ancho", names[i]);
        if (!std::strcmp(key, k)) return num(m.halfWidth, 0.2f, 20.0f);
        std::snprintf(k, sizeof(k), "%s_brillo", names[i]);
        if (!std::strcmp(key, k)) return num(m.brightness, 0.0f, 4.0f);
        std::snprintf(k, sizeof(k), "%s_color", names[i]);
        if (!std::strcmp(key, k)) return ParseColor(val, m.color);
        std::snprintf(k, sizeof(k), "%s_foco_brillo", names[i]);
        if (!std::strcmp(key, k)) return num(m.spotIntensity, 0.0f, 4.0f);
        std::snprintf(k, sizeof(k), "%s_foco_alcance", names[i]);
        if (!std::strcmp(key, k)) return num(m.spotRange, 1.0f, 200.0f);
    }
    return false;
}

inline void TrimRight(char* s) {
    std::size_t n = std::strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) s[--n] = '\0';
}

// Lee el archivo y aplica cada "clave = valor" sobre s. Devuelve false si no se pudo abrir.
inline bool Load(const char* path, Settings& s, int* applied, int* ignored) {
    int ok = 0, bad = 0;
    FILE* f = std::fopen(path, "r");
    if (!f) return false;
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
        for (char* c = key; *c; ++c) {
            if (*c >= 'A' && *c <= 'Z') *c = static_cast<char>(*c - 'A' + 'a');
        }
        if (ApplyKey(s, key, val)) ++ok; else ++bad;
    }
    std::fclose(f);
    if (applied) *applied = ok;
    if (ignored) *ignored = bad;
    return true;
}

// Crea ajustes.ini con los valores indicados y comentarios que explican cada linea.
inline bool WriteDefault(const char* path, const Settings& s) {
    FILE* f = std::fopen(path, "w");
    if (!f) return false;
    std::fprintf(f,
        "# AJUSTES DE VEHICLE LIGHTS\n"
        "# Edita los numeros, guarda el archivo y los cambios se aplican solos en el juego\n"
        "# (tarda un par de segundos). Las medidas estan en metros. Puedes usar 0.5 o 0,5.\n"
        "# Si algo queda mal, borra este archivo y el mod crea uno nuevo con los valores originales.\n\n"
        "# ---------------- GENERAL ----------------\n"
        "haz_invertir = %d          # 1 = si el haz sale hacia atras\n"
        "brillo_global = %.2f       # sube o baja el brillo de TODOS los haces (0 a 4)\n"
        "reflejo_brillo = %.2f      # brillo del reflejo en el pavimento (0 = sin reflejo)\n"
        "aparecer_ms = %.0f          # milisegundos que tarda la luz en aparecer (0 = de golpe)\n"
        "saludo_ms = %.0f            # duracion del destello del boton SALUDO (0 = no hace nada)\n\n",
        s.invertBeam, s.globalBrightness, s.reflectionStrength, s.fadeMs, s.flashMs);
    std::fprintf(f,
        "# ---------------- POSICION DE LOS HACES EN EL PISO ----------------\n"
        "haz_inicio_auto = %.2f      # distancia al frente donde empieza (mas = mas lejos del carro)\n"
        "haz_inicio_moto = %.2f\n"
        "haz_separacion_auto = %.2f  # separacion de cada haz respecto al centro (mas = mas abiertos)\n"
        "haz_separacion_moto = %.2f\n"
        "haz_lado_auto = %.2f        # mueve los dos haces: positivo a la derecha, negativo a la izquierda\n"
        "haz_lado_moto = %.2f\n"
        "haz_altura = %.2f           # sube o baja el haz (casi siempre se deja en 0)\n\n",
        s.beamStart[0], s.beamStart[1], s.beamSpacing[0], s.beamSpacing[1],
        s.beamShift[0], s.beamShift[1], s.beamZ);
    std::fprintf(f,
        "# ---------------- FOCOS QUE ILUMINAN EL ENTORNO (el destello) ----------------\n"
        "focos_activos = %d          # 0 = quita por completo el destello/resplandor\n"
        "foco_lateral = %.2f         # separacion de los focos respecto al centro\n"
        "foco_adelante = %.2f        # que tan adelante estan\n"
        "foco_altura = %.2f          # que tan altos estan\n\n",
        s.spotsEnabled, s.spotSide, s.spotForward, s.spotHeight);
    static const char* const names[4] = {"baja", "alta", "niebla", "amplia"};
    static const char* const titles[4] = {"LUCES BAJAS (boton verde)", "LUCES ALTAS (boton azul)",
                                          "NIEBLA (boton turquesa)", "AMPLIA (boton naranja)"};
    for (int i = 0; i < 4; ++i) {
        const ModeSettings& m = s.mode[i];
        std::fprintf(f,
            "# ---------------- %s ----------------\n"
            "%s_largo = %.2f            # largo del haz (mitad)\n"
            "%s_ancho = %.2f            # ancho del haz (mitad)\n"
            "%s_brillo = %.2f           # brillo del haz (1 = normal, 2 = el doble)\n"
            "%s_color = %d %d %d        # color RGB (0 a 255)\n"
            "%s_foco_brillo = %.2f      # fuerza del destello de este modo (0 = sin destello)\n"
            "%s_foco_alcance = %.1f     # alcance del destello\n\n",
            titles[i], names[i], m.halfLength, names[i], m.halfWidth, names[i], m.brightness,
            names[i], m.color[0], m.color[1], m.color[2], names[i], m.spotIntensity, names[i], m.spotRange);
    }
    std::fclose(f);
    return true;
}

} // namespace vl
