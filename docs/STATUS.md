# Estado técnico

## Implementado en código
- Plugin AML ARM64.
- Cuatro botones táctiles LOW / OFF / HIGH / FOG.
- Máquina de estados y pruebas automáticas.
- LOW: luces nativas del vehículo encendidas.
- OFF: override nativo de luces forzado a apagado.
- HIGH: dos focos auxiliares PLTYPE_SPOTLIGHT usando CPointLights::AddLight, con alcance/intensidad mayores.
- FOG: dos focos auxiliares de menor alcance/intensidad con contribución de niebla.
- Posición y dirección de los focos derivadas de la matriz del vehículo.

## Pendiente de validar en dispositivo
- Compilación NDK final.
- Confirmar comportamiento visual de CPointLights en GTA SA Android 2.10.
- Ajustar alcance, intensidad y posición de los focos según captura/video.
- Confirmar que OFF apaga también los focos auxiliares (no se registran en modo OFF).
- Revisar logs y crashlog después de la prueba.

Nota: los focos auxiliares son luces puntuales/direccionales del motor, no un haz volumétrico real. El resultado visual depende del renderer y de los parámetros del juego.
