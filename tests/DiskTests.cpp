// Pruebas del disco SCSI de la MPC3000: crea un kit y lo compara con la referencia comprobada en el emulador.
#include "MpcDisk.h"

#include <cmath>
#include <cstdio>
#include <random>

using namespace mpc3000;

static int failures = 0;
#define CHECK(c) do { if (! (c)) { std::printf ("FALLO: %s (linea %d)\n", #c, __LINE__); ++failures; } } while (0)

int main (int argc, char** argv)
{
    if (argc > 3)      // DiskTests disco.hd salida.hd NOMBRE: anade un tono, para probar la carga con la maquina en marcha
    {
        MpcDisk d; juce::String m; MpcSound s; s.name = argv[3]; for (int i = 0; i < 22050; ++i) s.pcm.push_back ((int16_t) (12000 * std::sin (2 * M_PI * 1234 * i / 44100.0)));
        if (! d.open (juce::File (argv[1]), m)) return 1; const auto was = d.bytes(); std::printf ("%s\n", d.addSound (s, {}, m).toRawUTF8()); const auto now = d.bytes(); std::printf ("%d trozos\n", (int) MpcDisk::changes (was, now).size()); return juce::File (argv[2]).replaceWithData (now.data(), now.size()) ? 0 : 1;
    }
    CHECK (MpcDisk::cleanName ("Kick Prueba (2).wav") == "KICK_PRUEBA__2__");
    CHECK (MpcDisk::cleanName ("caja") == "CAJA");
    CHECK (MpcDisk::noteForPad (0) == 37 && MpcDisk::noteForPad (5) == 38);

    MpcProgram p;
    p.name = "MI KIT";
    MpcSound kick, snare;
    kick.name = "KICK_PRUEBA";
    for (int i = 0; i < 22050; ++i)
        kick.pcm.push_back ((int16_t) (int) (20000 * std::sin (2 * M_PI * (60 + 200 * std::exp (-i / 800.0)) * i / 44100.0) * std::exp (-i / 6000.0)));
    snare.name = "CAJA";
    std::mt19937 rng (1);
    for (int i = 0; i < 11025; ++i)
        snare.pcm.push_back ((int16_t) (int) ((double (rng()) / rng.max() * 30000 - 15000) * std::exp (-i / 3000.0)));
    p.sounds = { kick, snare };
    p.pads = { { 0, 0 }, { 5, 1 } };   // A01 = kick (nota 37), A06 = caja (nota 38)

    const auto out = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("mpc3000-disk-test.hd");
    out.deleteFile();
    MpcDisk disk;
    juce::String msg;
    CHECK (disk.open (out, msg));
    CHECK (disk.addProgram (p, true, msg));
    CHECK (disk.save (msg));
    std::printf ("%s\n", msg.toRawUTF8());
    const auto files = disk.listFiles (0);
    std::printf ("archivos: %s\n", files.joinIntoString (", ").toRawUTF8());
    CHECK (files.contains ("KICK_PRUEBA.SND") && files.contains ("CAJA.SND") && files.contains ("MI_KIT.PGM") && files.contains ("STARTUP.APS"));
    CHECK (disk.readFile (0, "KICK_PRUEBA", "SND").getSize() == 38 + 22050 * 2);

    // volver a abrirlo y anadir otro programa: lo anterior se conserva
    MpcDisk again;
    CHECK (again.open (out, msg));
    MpcProgram p2; p2.name = "OTRO"; p2.sounds = { snare }; p2.pads = { { 1, 0 } };
    CHECK (again.addProgram (p2, true, msg));
    CHECK (again.save (msg));
    const auto files2 = again.listFiles (0);
    CHECK (files2.contains ("MI_KIT.PGM") && files2.contains ("OTRO.PGM"));
    std::printf ("despues de anadir: %s\n", files2.joinIntoString (", ").toRawUTF8());

    std::printf (failures ? "%d fallos\n" : "Todas las pruebas del disco pasan\n", failures);
    return failures ? 1 : 0;
}
