// Prueba de la importacion de WAV/MP3 y del disco: archivos -> programa -> imagen SCSI.
#include "ProgramMaker.h"

#include <cstdio>

using namespace mpc3000;
static int failures = 0;
#define CHECK(c) do { if (! (c)) { std::printf ("FALLO: %s (linea %d)\n", #c, __LINE__); ++failures; } } while (0)

int main (int argc, char** argv)
{
    if (argc < 4) { std::printf ("uso: ImportTests archivo.wav archivo.mp3 salida.hd\n"); return 0; }
    MpcProgram p;
    p.name = "Mi Kit MP3";
    for (int i = 1; i <= 2; ++i)
    {
        MpcSound s;
        juce::String err;
        const bool ok = loadSoundFile (juce::File (argv[i]), s, true, 60.0, err);
        int peak = 0;
        for (auto v : s.pcm) peak = std::max (peak, std::abs ((int) v));
        std::printf ("%s -> %s: %d muestras a 44,1 kHz, pico %d %s\n", argv[i], s.name.toRawUTF8(), (int) s.pcm.size(), peak, err.toRawUTF8());
        CHECK (ok && peak > 30000);
        p.sounds.push_back (s);
    }
    CHECK (std::abs ((int) p.sounds[0].pcm.size() - 66150) < 50);   // 1,5 s a 48 kHz -> 1,5 s a 44,1 kHz
    CHECK (std::abs ((int) p.sounds[1].pcm.size() - 35280) < 2500); // 0,8 s de MP3 (el MP3 anade relleno)
    p.pads = { { 0, 0 }, { 5, 1 } };
    MpcDisk disk;
    juce::String msg;
    juce::File (argv[3]).deleteFile();
    CHECK (disk.open (juce::File (argv[3]), msg) && disk.addProgram (p, true, msg) && disk.save (msg));
    std::printf ("%s\n", msg.toRawUTF8());
    std::printf (failures ? "%d fallos\n" : "Importacion correcta\n", failures);
    return failures ? 1 : 0;
}
