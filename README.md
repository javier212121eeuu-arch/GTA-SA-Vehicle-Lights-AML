# GTA-SA-Vehicle-Lights-AML

Mod experimental para GTA San Andreas Android mediante AML / AML-PSDK (ARM64).

## Controles en pantalla

- Verde: luces bajas (LOW).
- Blanco: luces apagadas (OFF).
- Azul: luces altas (HIGH).
- Turquesa: luces de neblina (FOG).

## Implementación

- Los cuatro controles táctiles seleccionan modos independientes.
- LOW solicita las luces normales del vehículo.
- OFF fuerza el apagado mediante el override de CVehicle.
- HIGH solicita las luces normales y añade dos focos de tipo spotlight mediante CPointLights::AddLight, con mayor alcance e intensidad.
- FOG añade dos focos de tipo spotlight de menor alcance e intensidad y activa la contribución de niebla del motor.

Los focos auxiliares usan la matriz del vehículo para ubicarse junto a los faros y apuntar hacia delante. La apariencia exacta, amplitud y alcance dependen del renderizador de GTA SA Android 2.10 y deben validarse en el teléfono. No es todavía una simulación volumétrica de cono de luz ni se garantiza que el efecto sea idéntico a faros OEM.

## Compatibilidad y validación

- Objetivo: GTA San Andreas Android 2.10 ARM64 (arm64-v8a) con AML.
- SDK: https://github.com/AndroidModLoader/aml-psdk
- No se usan offsets de PC ni direcciones fijas añadidas manualmente.
- La compilación y las pruebas de estado no sustituyen la prueba dentro del juego.
- Si hay parpadeo, exceso de iluminación o cierres, revisar logs y ajustar parámetros de focos auxiliares.

## Integración de la textura PerPixelHeadlight

- El mod puede cargar `headlight.png` desde cualquiera de las carpetas configuradas en `[RUTAS]` / `carpetas_textura` (por defecto se incluye la carpeta `textures`).
- La textura se usa como máscara suave para los haces proyectados en el suelo mediante `CShadows::StoreCarLightShadow`; los automóviles reciben un haz por cada lado y las motos conservan un haz central.
- Si no se encuentra `headlight.png`, el mod mantiene el comportamiento anterior y recurre a la textura de faros del juego.
- Esta integración reutiliza el cargador PNG/RenderWare del plugin. No carga `libheadlight.so` ni `libheadlight64.so` en paralelo.
- Importante: la textura no reconstruye los shaders ni el efecto per-pixel original del binario cerrado; integra su máscara visual en el sistema de haces que ya tiene Vehicle Lights.
