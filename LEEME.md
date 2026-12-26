# Mugre Samples 0.6 (versión de prueba)

Efecto VST3 para el mixer: SP a 26,04 kHz y 12 bits, filtro tipo SSM2044, Aire y Análogo.

## Compilar
Al subir esta carpeta a GitHub, la pestaña **Actions** compila sola para Windows.
Al terminar, el plugin se baja desde la sección **Artifacts** de esa ejecución.

## Instalar
- Windows: copiar `Mugre Samples.vst3` a `C:\Program Files\Common Files\VST3`

En FL Studio: Options > Manage plugins > Find installed plugins.
JUCE se descarga solo al compilar y tiene su propia licencia (AGPLv3 o comercial).

## Mugre Bajo 0.4
Mismo motor SP, más Sub limpio, Pegada, Celular, detector de nota y Espacio para el kick.
En FL: botón derecho en la flecha de envío del kick al canal del bajo > Sidechain to this track.

## Mugre Melodias 0.8
Instrumento que genera acordes y melodías disonantes. Sonidos de Fluid R3 (licencia MIT, ver Assets/LICENCIA-instrumentos.txt).

## Mugre Buscador 0.1
Busca en tus carpetas los loops que pegan con una capela, y los afina y pone a tempo. Usa Signalsmith Stretch y Linear (licencia MIT, en ThirdParty).

## Mugre Tempo 0.1
Mide el tempo exacto (con decimales) y la nota de samples tocados en vivo, muestra cómo se mueve el pulso, recorta por compases y, si querés, lo endereza a un tempo fijo.
