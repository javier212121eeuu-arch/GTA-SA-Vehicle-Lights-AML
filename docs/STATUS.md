# Estado técnico de la implementación

## Incluido
- Plugin AML ARM64 con metadatos MYMOD.
- Cuatro controles táctiles dibujados sobre HUD: LOW, OFF, HIGH y FOG.
- Evento táctil ACTION_DOWN.
- Obtención del vehículo del jugador mediante CPed::bInVehicle y m_pVehicle.
- Aplicación del override nativo CVehicle::m_nOverrideLights junto con bLightsOn para solicitar luces encendidas/apagadas.
- Máquina de estados de cuatro modos y pruebas automáticas.
- Compilación ARM64 mediante GitHub Actions.

## Limitación funcional conocida
El PSDK público declara el override nativo de vehículo como NO_OVERRIDE / FORCE_OFF / FORCE_ON. No declara un selector independiente para haz bajo, alto o neblina. En esta versión LOW, HIGH y FOG son estados distintos de interfaz, pero los tres solicitan luces encendidas normales; OFF solicita apagarlas. HIGH no amplía aún el alcance y FOG no crea aún un haz ancho/bajo.

## Validación pendiente
- Confirmar que el evento táctil entrega coordenadas coincidentes con el HUD en el dispositivo.
- Instalar la nueva compilación en GTA SA 2.10 ARM64 con AML.
- Probar encendido/apagado y revisar logs/crashlog.
- Investigar e implementar un hook de renderizado específico para HIGH y FOG, con símbolos/direcciones verificados para Android 2.10.
