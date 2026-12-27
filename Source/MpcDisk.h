// MPC3000 Studio - disco duro SCSI de la MPC3000 con programas hechos desde WAV/MP3.
//
// Formato comprobado con el sistema 3.11 en el emulador (el sistema formateo, guardo y cargo):
//  - Imagen cruda de 64 MB = 3 particiones (A, B, C) de 0xAAAA sectores, cada una un volumen FAT12:
//    OEM "MPC-60", 16 sectores por cluster, 1 reservado, 2 FAT de 11 sectores, 512 entradas de raiz.
//    Nombres de 16 caracteres: 8 en el nombre DOS y 8 mas en los bytes 12-19 de la entrada.
//  - .SND: cabecera de 38 bytes (01 02, nombre de 16, volumen, inicio, fin, longitud) + PCM 16 bits mono 44,1 kHz.
//  - .PGM: 0x1200 bytes: tabla de 128 nombres de sonido (17 bytes), longitudes, nombre del programa,
//    64 notas (35-98) de 24 bytes cuyo primer byte es el numero de sonido, mezclador y tabla pad->nota.
//  - STARTUP.APS en la particion A: el sistema lo carga solo al encender, con todos sus sonidos.
#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <vector>

namespace mpc3000
{
struct MpcSound
{
    juce::String name;            // hasta 16 caracteres (se pasa a mayusculas, sin espacios)
    std::vector<int16_t> pcm;     // mono, 44,1 kHz
    int volume = 100;
};

struct MpcPadAssignment
{
    int pad = 0;          // 0-63 (A01-D16)
    int sound = -1;       // indice en la lista de sonidos del programa
};

struct MpcProgram
{
    juce::String name;
    std::vector<MpcSound> sounds;
    std::vector<MpcPadAssignment> pads;
};

class MpcDisk
{
public:
    static constexpr int kImageBytes = 64 * 1024 * 1024;
    static constexpr int kPartitionSectors = 0xAAAA;
    static constexpr int kPartitions = 3;

    // Nombre valido para la MPC: mayusculas, sin espacios ni signos raros, 16 como mucho.
    static juce::String cleanName (const juce::String& s);
    // Nota MIDI que usa el pad 0-63 en el programa por defecto (A01 = 37, A06 = 38...).
    static int noteForPad (int pad) noexcept;

    // Abre la imagen (o la crea formateada si no existe). Devuelve false con un mensaje.
    bool open (const juce::File& image, juce::String& message);
    // Escribe el programa y sus sonidos en la particion A (reemplaza archivos con el mismo nombre)
    // y, si startup = true, rehace STARTUP.APS con todos los programas de la particion A.
    bool addProgram (const MpcProgram& p, bool startup, juce::String& message);
    bool save (juce::String& message);
    // Un sonido suelto en la particion A, con un nombre que no este ni en el disco ni en 'taken'; devuelve el nombre (vacio si no cabe)
    juce::String addSound (MpcSound s, const juce::StringArray& taken, juce::String& message);
    // lo que ha cambiado desde 'before', en trozos de sectores seguidos: { sector, datos }
    std::vector<uint8_t> bytes() { syncFats(); return img; }
    static std::vector<std::pair<uint32_t, juce::MemoryBlock>> changes (const std::vector<uint8_t>& before, const std::vector<uint8_t>& after);
    void syncFats();

    // Para las pruebas
    juce::StringArray listFiles (int partition) const;
    juce::MemoryBlock readFile (int partition, const juce::String& name16, const juce::String& ext) const;

    static juce::MemoryBlock makeSnd (const MpcSound& s);
    static juce::MemoryBlock makePgm (const MpcProgram& p, const juce::StringArray& soundNames,
                                      const std::vector<uint32_t>& lengths);

private:
    struct DirEntry { juce::String name; juce::String ext; int cluster = 0; uint32_t size = 0; int slot = -1; };
    size_t partBase (int part) const noexcept { return (size_t) part * kPartitionSectors * 512; }
    void formatImage();
    int fatGet (int part, int n) const noexcept;
    void fatSet (int part, int n, int v) noexcept;
    std::vector<DirEntry> readDir (int part) const;
    void removeFile (int part, const juce::String& name, const juce::String& ext);
    bool writeFile (int part, const juce::String& name, const juce::String& ext, const void* data, size_t size);
    juce::MemoryBlock makeAps (const juce::String& name, int part) const;

    juce::File file;
    std::vector<uint8_t> img;
};

} // namespace mpc3000
