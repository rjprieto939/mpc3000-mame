# mpc3000-mame

Un build dedicado de la **Akai / Roger Linn MPC3000** que usa el driver oficial de MAME (`src/mame/akai/mpc3000.cpp`), con algunos arreglos encima. Compila **solo** esta máquina y sus chips con `SOURCES=src/mame/akai/mpc3000.cpp`: tarda minutos, no horas.

**Las ROMs no se incluyen ni se subirán nunca.** Cómo ponerlas: [docs/GUIA.md](docs/GUIA.md).

## Cómo funciona

- `MAME_COMMIT`: el commit de MAME del que se parte (mamedev/mame).
- `overlay/`: los archivos de MAME modificados. Se copian encima del código oficial.
- `scripts/prepare.sh`: baja MAME en ese commit y aplica `overlay/`.
- `scripts/package.sh`: arma la carpeta lista para usar.
- `.github/workflows/build-mpc3000.yml`: compila en cada commit. En Linux compila y valida el driver; en Windows compila, valida y sube el artefacto `MPC3000-MAME-Windows-x64`.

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

## Pendiente (en orden)

1. **Timing del secuenciador:** `set_tclk(4'000'000)` está puesto a mano (FIXME en MAME). En la máquina real, el reloj de los timers (DAWCK) sale del DSP. Hay que medir con las ROMs reales el reloj de 96 PPQN y el swing contra el tempo antes de cambiarlo.
2. **Velocity de los pads físicos (AN0-AN3):** ahora devuelven siempre 0xFF. Esto no afecta a la velocity que llega por MIDI.
3. **DSP L7A1045:** comparar la interpolación y el filtro contra grabaciones de una máquina real.
4. **TE7774:** sus registros están deducidos, no documentados. Hay que comprobar la recepción MIDI con el OS 3.12 y el 3.50.

Licencia: MAME es GPL-2.0+ y el driver es BSD-3-Clause. Los cambios de este repositorio usan la misma licencia que el archivo que modifican.
