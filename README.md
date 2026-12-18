# GTA-SA-Vehicle-Lights-AML

Mod en desarrollo para GTA San Andreas Android mediante AML / AML-PSDK (ARM64).

## Diseño recibido

Se incorporó el skin vectorial de tres controles, siguiendo la referencia enviada:
- Verde: luces bajas (LOW).
- Blanco con diagonal: luces apagadas (OFF).
- Azul: luces altas (HIGH).

Archivo: [assets/vehicle_lights_skin.svg](assets/vehicle_lights_skin.svg)

## Estado de esta primera implementación

- [x] Repositorio y estructura inicial.
- [x] Skin vectorial de los tres botones.
- [x] Máquina de estados LOW -> OFF -> HIGH -> LOW.
- [x] Pruebas automáticas de la máquina de estados.
- [ ] Integración del skin como controles táctiles dentro del juego.
- [ ] Enlace del control a la instancia real del vehículo del jugador.
- [ ] Implementación y validación visual independiente de luces bajas y altas.
- [ ] Compilación del plugin AML ARM64.
- [ ] Prueba en dispositivo real con GTA SA 2.10.

**Importante:** esta entrega todavía no es un plugin instalable (.so). El estado HIGH ya existe en la lógica, pero el SDK consultado no demuestra que cambiar el indicador nativo de luces permita obtener un haz de carretera más largo o intenso. No se simulará esa función con offsets o escrituras de memoria no verificadas.

## Compatibilidad objetivo

- GTA San Andreas Android 2.10, ARM64 (arm64-v8a).
- Android Mod Loader (AML).
- Android NDK y C++17.
- SDK de referencia: https://github.com/AndroidModLoader/aml-psdk

## Pruebas

GitHub Actions ejecuta una compilación de prueba C++17 para comprobar la secuencia de estados. Una prueba correcta de esta lógica no equivale a una compilación del plugin AML ni a una prueba dentro del juego.

## Próximos pasos técnicos

1. Integrar el callback táctil del PSDK y trasladar las coordenadas al hilo principal del juego.
2. Obtener el vehículo del jugador con las estructuras declaradas por PSDK, validando bInVehicle y el puntero antes de acceder.
3. Aplicar LOW/OFF a través de la interfaz nativa verificada.
4. Investigar un mecanismo de HIGH específico para Android 2.10; si no existe un selector nativo, implementar un efecto adicional compatible con el renderizado del juego.
5. Dibujar los tres estados usando el skin recibido y probar cambios de resolución y orientación.
6. Compilar y probar con AML, primero sin otros plugins.

No se usarán offsets de PC ni direcciones fijas no verificadas contra el binario Android objetivo.
