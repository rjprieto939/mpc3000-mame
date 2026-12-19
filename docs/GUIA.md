# Guía de uso: MPC3000 (MAME)

## 1. Las ROMs (`roms/mpc3000/`)

**Lo mínimo:** copia el archivo `MPC.SYS` de tu disquete de sistema 3.11 a `roms\mpc3000\mpc.sys`. Con eso la máquina arranca el sistema real. No hace falta ni las EPROMs ni la ROM IC602: el panel se emula (ver `PANEL.md`). Es la opción que viene por defecto.

Lo que sigue solo hace falta si quieres usar las EPROMs de la máquina:

Las ROMs **no vienen incluidas** porque tienen derechos de autor. Tienes que sacarlas de tu propia máquina.

```
MPC3000-MAME-Windows-x64\
  mpc3000.exe
  Iniciar-MPC3000.bat
  roms\
    mpc3000\
      mp3000__op_v1.0.am27c256__id0110.ic602.bin   <- panel (obligatoria)
      mpc312ls.bin                                 <- OS 3.12, mitad baja
      mpc312ms.bin                                 <- OS 3.12, mitad alta
      "3.50 vailixi lse.bin" / "3.50 vailixi mso.bin"  (opcional)
      mpc311ls.bin / mpc311ms.bin                      (opcional)
```

También vale un `roms\mpc3000.zip` con esos archivos dentro. MAME las reconoce por su CRC, así que si tus archivos tienen otro nombre pero el contenido es el mismo, renómbralos como en la lista.

Para comprobarlas usa `mpc3000.exe -verifyroms mpc3000`. Debe decir `romset mpc3000 is good`.

### Elegir la versión del sistema operativo

| Versión | Comando |
|---|---|
| MPC.SYS 3.11 del disquete (por defecto) | `mpc3000.exe mpc3000` |
| 3.12 en EPROM | `mpc3000.exe mpc3000 -bios default` |
| 3.50 Vailixi | `mpc3000.exe mpc3000 -bios vailixi` |
| 3.11 | `mpc3000.exe mpc3000 -bios v311` |
| 3.10 | `mpc3000.exe mpc3000 -bios v310` |

## 2. Disquetes (`.img` / `.hfe`)

- **Al arrancar:** arrastra la imagen encima de `Iniciar-MPC3000.bat`, o usa `mpc3000.exe mpc3000 -flop discos\MiDisco.img`.
- **Con la máquina encendida:** pulsa **Tab** y entra en *Medios de archivo* (File Manager) → *floppydisk*. Ahí eliges el archivo, y desde el mismo sitio puedes crear un disco en blanco (*Create*).

Formatos que acepta: `.img` (720 KB y 1,44 MB de PC/Akai), `.hfe` (HxC), `.mfi`, `.dsk`, `.td0`, `.imd`, `.dfi` y `.ipf`. Los cambios se guardan en el mismo archivo. Haz copia de tus discos antes de usarlos.

## 3. Disco duro SCSI virtual

La MPC3000 tiene un bus SCSI con 7 posiciones libres (`scsi:0` a `scsi:6`). Para conectar un disco:

```
chdman createhd -o discos\mpc_hd.chd -chs 1000,4,32      (unos 64 MB; o usa -s TAMAÑO)
mpc3000.exe mpc3000 -scsi:1 harddisk -hard discos\mpc_hd.chd
```

Con un CD-ROM sería `-scsi:4 cdrom -cdrom discos\akai_cd.chd`. Luego formatea o carga el disco desde **DISK** en la MPC. Usa la misma posición SCSI que tengas configurada en la máquina.

## 4. Controlador MIDI USB (MPK mini, controladores MPC)

`Iniciar-MPC3000.bat` busca tu controlador y lo conecta al **MIDI IN 1**. Para hacerlo a mano:

```
mpc3000.exe -listmidi                      (muestra los nombres de los puertos)
mpc3000.exe mpc3000 -midiin "MPK mini 3"   (pon el nombre exacto que salga en la lista)
```

- **Pads con velocity:** quien interpreta las notas MIDI es el sistema operativo de la MPC, igual que en la máquina real, así que la velocity llega completa. Cada pad responde a la nota que tenga asignada en el programa (**PROGRAM/SOUNDS → asignación de notas**). Si los pads de la MPK disparan otros pads, cambia allí la nota o ajusta las notas de los pads de la MPK con su editor. En la MPK mini, el banco A empieza en C1 (nota 36) y el banco B continúa.
- **Aftertouch:** llega como mensaje MIDI. Que haga algo depende de cómo tengas configurado el programa.
- **Segundo controlador:** `-midiin2 "nombre"` va al MIDI IN 2.
- **Salidas:** `-midiout "puerto"` corresponde a MIDI OUT 1. Para las salidas 2 a 4 usa `-midiout2`, `-midiout3` y `-midiout4`.
- **Knobs:** MAME no puede convertir un knob MIDI en un control del panel. El slider Note Variation y la rueda se mueven con el ratón (gracias al plugin *layout*, ya activado en `mame.ini`). La rueda también funciona con **F14/F15**, o con la rueda del ratón encima de ella.

## 5. Latencia

`mame.ini` ya pone `audio_latency 1`. Si oyes cortes sube a 2. Para bajarla más, activa las tres líneas de WASAPI que hay en `mame.ini`.

## 6. Teclado del PC

En el panel puedes hacer clic en todos los botones. Los atajos de teclado están en **Tab → Entrada (esta máquina)**. Algunos ejemplos: K = Stop, L = Play, B = Rec, N = Overdub, P = Main Screen, flechas = cursor, y el teclado numérico = pads.

## 7. Estado de la emulación

MAME marca este driver como **"no funciona del todo"**. Este build añade dos cosas: corrige el slider Note Variation, que nunca llegaba a la máquina, y conecta MIDI IN 2 y MIDI OUT 2-4. Lo que sigue pendiente y cómo se va a medir está en el `README.md` del repositorio.
