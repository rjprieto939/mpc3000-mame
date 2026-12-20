# Panel de la MPC3000: el trabajo de la ROM IC602 sin la ROM

El procesador del panel de la MPC3000 (un uPD78C10 con la ROM IC602 de 32 KB) solo hace cinco cosas: leer la matriz de botones, leer los 16 pads (velocidad y presión), leer la rueda Data Entry, leer el slider Note Variation y mandarlo todo al procesador principal por una línea serie. **No recibe nada.** Los LEDs y la pantalla los maneja directamente el procesador principal.

Por eso se puede sustituir sin la ROM, siempre que se envíen los mismos mensajes que ella.

## Protocolo

Funciona a 31250 baudios 8N1, igual que MIDI. Entra por el canal 3 del TE7774 (IRQ5) y lo interpreta la rutina que hay en `MPC.SYS 3.11` en la dirección 0x2C1C5 de la imagen. Son mensajes de 3 bytes:

| Mensaje | Significado |
|---|---|
| `90 pp vv` | Pad `pp` (0-15) golpeado con velocidad `vv` (1-127). `vv = 0`: pad soltado. |
| `A0 pp xx` | Presión (aftertouch) del pad `pp`. |
| `90 kk vv` | Botón `kk` (0x40-0x79). `vv ≠ 0`: pulsado; `vv = 0`: soltado. |
| `B0 cc vv` | Slider Note Variation, `vv` = 0-127. El sistema ignora `cc`. |
| `E0 00 00` / `E0 7F 7F` | Rueda Data Entry: +1 / −1. |

El sistema numera los pads del panel empezando por la fila de arriba y los convierte con la tabla `0c 0d 0e 0f 08 09 0a 0b 04 05 06 07 00 01 02 03`.

## Códigos de los botones

Los comprobé pulsando cada botón con el sistema 3.11 real en el emulador y mirando la pantalla, los LEDs y el contador `Now`. Los marcados con (d) están deducidos del orden de la tabla del sistema y todavía no se han visto en pantalla.

| Código | Botón | Código | Botón | Código | Botón |
|---|---|---|---|---|---|
| 40 | FULL LEVEL | 54-56 | 1, 2, 3 | 66 | ERASE |
| 41 | 16 LEVELS | 57 | SEQ EDIT | 67 | TIMING CORRECT |
| 42 | AFTER | 58 | STEP EDIT | 68 | TAP TEMPO (d) |
| 43-45 | 7, 8, 9 | 59 | EDIT LOOP | 69 | COUNT IN |
| 46 | SOFT KEY 1 | 5A | MIDI | 6A, 62, 6B, 6C | ← ↑ ↓ → |
| 47 | SOFT KEY 2 | 5B | OTHER | 6D | MAIN SCREEN |
| 48 | SOFT KEY 3 | 5C | PAD BANK | 6E, 65 | − y + (d) |
| 49 | SOFT KEY 4 | 5D | . (d) | 6F, 70 | <<, < |
| 4A | HELP | 5E | 0 | 71 | LOCATE |
| 4B-4D | 4, 5, 6 | 5F | ENTER | 72, 73 | >, >> |
| 4E | DISK | 60 | WAIT FOR | 74 | REC |
| 4F | TEMPO/SYNC | 61 | AUTO PUNCH | 75 | OVER DUB |
| 50 | MIXER/EFFECTS | 63 | TRANSPOSE | 76 | STOP |
| 51 | PROGRAM/SOUNDS | 64 | SIMUL SEQ | 77, 78 | PLAY, PLAY START (d: orden) |
| 52 | SONG | 79 | ASSIGN (Note Variation) | 53 | sin uso |

## Dónde se usa

- **Emulador MAME** (`overlay/src/mame/akai/mpc3000.cpp`, `panel_scan_tick`): si falta la ROM IC602, el 78C10 se detiene y el panel se emula enviando estos mensajes bit a bit al TE7774.
- **MPC3000 Studio (JUCE)** (`Source/MPC3000PanelController.*`): genera el mismo flujo de bytes desde el ratón y el teclado. `tests/PanelControllerTests.cpp` lo comprueba byte a byte. `Source/MameBridge.*` lo manda al emulador por el puente; `tests/BridgeTests.cpp` arranca el emulador real y comprueba pantalla, LEDs (REC/PLAY, PAD BANK), audio y MIDI.

### Cómo se confirmaron las teclas de función

La rutina del sistema que reparte las teclas de función (en `MPC.SYS`, imagen 0x3248) compara los caracteres `x`, `y`, `z` y `u` con los números 1 a 4. Por eso SOFT KEY 1-4 son los códigos 46, 47, 48 y 49. En pantalla, F1 cambia `On:YES/NO`, F2 cambia `Solo` y F4 sube de pista. Los cursores ↑ (`^`) y ↓ (`!`) son los que usa la rutina de mover el cursor entre campos.

PAD BANK, WAIT FOR y HELP: la rutina global de teclas (imagen 0x34EDC) resta 0x5A al carácter y salta por una tabla. El carácter `d` (código 5C) suma 16 al banco de pads (0xD3FD, de 0 a 48) y enciende el LED BANK A-D; `k` (código 60) alterna WAIT FOR y su LED 3; `C` (código 69) alterna COUNT IN y su LED 4. Comprobado en MAME: PAD BANK pasa el LED de BANK B a BANK C y WAIT FOR enciende y apaga su LED. `H` (código 4A, HELP) no está en la rutina global: lo atiende cada pantalla por su cuenta.


## Disco duro SCSI de la MPC3000 (formato comprobado)

Lo usa `Source/MpcDisk.*` para crear programas con WAV/MP3. Se obtuvo dejando que el sistema 3.11, en el emulador, formateara un disco SCSI de 64 MB y guardara sonidos, programas y "All programs"; después se comprobó al revés: las imágenes hechas por MPC3000 Studio cargan al encender y suenan a la altura correcta.

- 3 particiones de 0xAAAA sectores (A, B, C). Cada una es un volumen FAT12: OEM `MPC-60`, 16 sectores por cluster, 1 reservado, 2 FAT de 11 sectores, 512 entradas de raíz, datos desde el sector 55. El formateo deja ocupados los clusters 2 y 3.
- Nombres de 16 caracteres: 8 en el nombre DOS y los otros 8 en los bytes 12-19 de la entrada.
- `.SND`: `01 02`, nombre (16, con espacios), byte 0x13 volumen, 0x16 inicio, 0x1A fin, 0x1E longitud (32 bits), 0x22 `07D0`, 0x24 `0001`, y desde 0x26 el PCM de 16 bits mono a 44,1 kHz.
- `.PGM` (0x1200 bytes): 0x000 `07`; 0x002 tabla de 128 nombres de sonido de 17 bytes; 0x882 longitudes (32 bits); 0xA82 nombre del programa; 0xAC0 64 notas (35-98) de 24 bytes cuyo primer byte es el número de sonido (FF = ninguno); 0x10C0 mezclador (64 × `64 32 00 09`); 0x11C0 tabla pad → nota.
- `.APS`: cabecera de 0x143 bytes (`0A 00 18`, nombre en 7), 24 bloques iguales al PGM desde 0xA82, y la tabla común de 128 nombres. `STARTUP.APS` en la partición A se carga solo al encender con todos sus sonidos.
