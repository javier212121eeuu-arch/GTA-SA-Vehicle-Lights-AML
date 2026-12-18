# Estado técnico de la implementación

## Incluido
- Plugin AML con metadatos MYMOD.
- Tres zonas táctiles dibujadas sobre HUD.
- Evento táctil ACTION_DOWN.
- Obtención del vehículo del jugador mediante CPed::bInVehicle y m_pVehicle.
- Estado LOW/OFF/HIGH y aplicación de la bandera nativa CVehicle::bLightsOn.
- Compilación ARM64 mediante GitHub Actions y artefacto descargable.

## Limitación funcional conocida
El PSDK público consultado declara CVehicle::bLightsOn como un booleano de luces encendidas/apagadas. No declara en esta ruta un conmutador independiente de haz bajo/alto. Por ello, LOW y HIGH se muestran como modos separados en la interfaz, pero ambos solicitan las luces normales encendidas al juego. OFF las apaga. No se debe presentar HIGH como un haz más largo o intenso hasta implementar y probar un mecanismo de renderizado Android específico.

## Validación pendiente
- Confirmar que el evento táctil entrega coordenadas en píxeles en todas las resoluciones soportadas.
- Compilar con el NDK y corregir cualquier diferencia de API/headers.
- Instalar en GTA SA 2.10 ARM64 con AML y comprobar ausencia de cierres.
- Verificar LOW/OFF en juego y desarrollar el haz HIGH por separado.
