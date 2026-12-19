# mpc3000-mame

Un build dedicado de la **Akai / Roger Linn MPC3000** que usa el driver oficial de MAME (`src/mame/akai/mpc3000.cpp`), con algunos arreglos encima. Compila **solo** esta máquina y sus chips con `SOURCES=src/mame/akai/mpc3000.cpp`: tarda minutos, no horas.

Contiene dos cosas:

1. **El emulador MAME de la MPC3000.** Ya arranca el sistema operativo 3.11 real a partir del archivo `MPC.SYS` del disquete, **sin las EPROMs y sin la ROM del panel IC602**: el panel se emula con el protocolo sacado del propio sistema ([docs/PANEL.md](docs/PANEL.md)).
2. **MPC3000 Studio (VST3 + Standalone, JUCE 8).** Es el panel completo (pantalla de 240x64, pads, rueda, slider, LEDs) con un controlador que genera el mismo flujo de bytes que la ROM IC602. Corre la **MPC3000 real**: arranca el emulador por debajo y habla con él por un puerto local (panel, pantalla, LEDs, audio de 10 canales y MIDI). Sin emulador o sin `MPC.SYS` usa un motor de pruebas.

**Las ROMs y `MPC.SYS` no se incluyen ni se subirán nunca.** Cómo ponerlas: [docs/GUIA.md](docs/GUIA.md).

## Cómo funciona

- `MAME_COMMIT`: el commit de MAME del que se parte (mamedev/mame).
- `overlay/`: los archivos de MAME modificados. Se copian encima del código oficial.
- `scripts/prepare.sh`: baja MAME en ese commit y aplica `overlay/`.
- `scripts/package.sh`: arma la carpeta lista para usar.
- `.github/workflows/build-mpc3000.yml`: compila en cada commit. En Linux compila y valida el driver; en Windows compila, valida y sube `MPC3000-MAME-Windows-x64`, y después `MPC3000-Studio-Completo-Windows-x64` (el plugin con el emulador al lado).

Para compilarlo en tu máquina:

```
scripts/prepare.sh
cd mame && make SUBTARGET=mpc3000 SOURCES=src/mame/akai/mpc3000.cpp -j8
```

## Cambios sobre MAME

| # | Problema en MAME | Arreglo |
|---|---|---|
| 1 | El slider Note Variation estaba conectado encima de AN3 (velocity de pads) por un error de copia, y AN4 no se leía nunca. | Conectado a AN4. |
| 2 | El slider solo se actualizaba al salir de 0. | Se actualiza siempre, escalado de 0-100 a 0-255. |
| 3 | Solo estaban conectados MIDI IN 1 y OUT 1. | Añadidos MIDI IN 2 (RXD2) y MIDI OUT 2-4 (TXD2-4 del TE7774). |
| 4 | Sin EPROMs no arrancaba. | BIOS `mpcsys`: carga `MPC.SYS` (programa MZ reubicable) en el segmento lógico 0x7000, como el cargador de la máquina. Además programa las páginas del V53 (RAM y la NVRAM en 0xF4000) y coloca los periféricos internos en 0xC000. |
| 5 | Sin la ROM IC602 el panel no funcionaba. | Panel emulado: envía al TE7774 los mismos mensajes serie que manda el 78C10. |
| 6 | El LC7981 necesitaba `hd61830.bin`, que no se distribuye. | Si falta, se usa una fuente 5x7 propia (la de X11, de dominio público). |
| 7 | MB89352 (SCSI): tras un *select timeout* la línea SEL se quedaba puesta y el sistema se colgaba en "Searching SCSI". | Un reset del bus (o RESET AND DISABLE) suelta todas las líneas. |
| 9 | Sin discos SCSI el sistema esperaba ~30 s en "Searching SCSI for hard disk". | Si no hay ningún dispositivo SCSI conectado, se pulsa <Cancel> (SOFT KEY 4) solo. Con el plugin, además, el arranque corre a toda velocidad hasta la pantalla Play/Record: lista en 1-3 s. |
| 8 | No había forma de usar la máquina desde un plugin. | Puente con MPC3000 Studio (`MPC3000_BRIDGE=puerto`): recibe los bytes del panel IC602 y MIDI IN 1; envía las 10 salidas del DSP (sin tocarlas: un *tap* las copia), la pantalla a 1 bit y los LEDs. Si el plugin se cierra, el emulador también. |

## Pendiente (en orden)

1. **Timing del secuenciador: hecho.** El pulso de 96 PPQN usa el temporizador 1 del V53 con reloj interno de 2 MHz, recargado con 12.500.000 / (tempo × 10). Medido en el emulador con el sistema 3.11: 19.199 interrupciones en 100 s a 120 BPM (esperadas 19.200; la que falta se debe al instante de la medida). TCLK (DAWCK) queda en 44,1 kHz (33,8688 MHz / 768); el sistema solo lo usa en el temporizador 2 para retardos.
2. **Velocity de los pads físicos (AN0-AN3):** ahora devuelven siempre 0xFF. Esto no afecta a la velocity que llega por MIDI.
3. **DSP L7A1045:** comparar la interpolación y el filtro contra grabaciones de una máquina real.
4. **TE7774:** sus registros están deducidos, no documentados. Hay que comprobar la recepción MIDI con el OS 3.12 y el 3.50.

Licencia: MAME es GPL-2.0+ y el driver es BSD-3-Clause. Los cambios de este repositorio usan la misma licencia que el archivo que modifican.
