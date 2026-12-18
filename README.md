# GTA-SA-Vehicle-Lights-AML

Mod experimental para GTA San Andreas Android mediante AML / AML-PSDK (ARM64).

## Controles en pantalla

- Verde: luces bajas (LOW).
- Blanco: luces apagadas (OFF).
- Azul: modo de luces altas (HIGH).
- Turquesa: modo de neblineros (FOG).

Los cuatro controles son independientes en la interfaz y recorren la máquina de estados LOW -> OFF -> HIGH -> FOG -> LOW.

## Estado funcional real

- [x] Plugin AML ARM64 compilable.
- [x] Cuatro botones táctiles dibujados en el HUD.
- [x] Cambio de estado mediante toque.
- [x] Solicitud nativa de luces encendidas/apagadas usando CVehicle::m_nOverrideLights y bLightsOn.
- [x] Pruebas automáticas de la máquina de estados de cuatro modos.
- [ ] Haz HIGH más largo/intenso que LOW.
- [ ] Haz FOG más ancho y bajo que LOW.
- [ ] Prueba en dispositivo real con GTA SA 2.10 y revisión de coordenadas táctiles.

**Limitación importante:** el PSDK consultado expone un override de luces del vehículo que permite forzar encendido o apagado, pero no expone un selector nativo separado para haz bajo, alto o neblina. Por eso HIGH y FOG actualmente seleccionan modos diferentes en la interfaz, pero ambos usan el encendido normal del vehículo. No se deben confundir con efectos ópticos ya implementados. Para conseguir haces diferentes hace falta desarrollar y validar un hook/efecto de renderizado específico para el binario Android 2.10.

## Compatibilidad objetivo

- GTA San Andreas Android 2.10, ARM64 (arm64-v8a).
- Android Mod Loader (AML).
- Android NDK y C++17.
- SDK: https://github.com/AndroidModLoader/aml-psdk

## Pruebas

GitHub Actions compila el plugin ARM64 y ejecuta pruebas de la máquina de estados. El éxito de compilación no garantiza todavía el comportamiento gráfico dentro del juego.

No se usan offsets de PC ni direcciones fijas no verificadas contra el binario Android objetivo.
