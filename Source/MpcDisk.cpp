#include "MpcDisk.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace mpc3000
{
namespace
{
    constexpr int kRes = 1, kNumFats = 2, kFatSectors = 11, kRootEntries = 512, kSpc = 16;
    constexpr int kRootSector = kRes + kNumFats * kFatSectors;            // 23
    constexpr int kData0 = kRootSector + kRootEntries * 32 / 512;         // 55
    constexpr int kClusters = (MpcDisk::kPartitionSectors - kData0) / kSpc;
    constexpr int kClusterBytes = kSpc * 512;

    // Valores por defecto de un programa nuevo (los que escribe el sistema 3.11 al guardar uno vacio)
    constexpr uint8_t kProgramParams[24] = { 0x00, 0x22, 0x88, 0x78, 0x0c, 0x2d, 0x00, 0x14, 0xce, 0x32, 0x00, 0x00,
                                             0x32, 0x00, 0x00, 0x32, 0x32, 0x32, 0x64, 0x00, 0xc8, 0x00, 0x2c, 0x01 };
    constexpr uint8_t kNoteEntry[24] = { 0xff, 0x00, 0x2c, 0x22, 0x58, 0x22, 0x00, 0x22, 0x22, 0x00, 0x00, 0x00,
                                         0x06, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00 };
    constexpr uint8_t kMixerEntry[4] = { 0x64, 0x32, 0x00, 0x09 };   // volumen 100, panorama centro, salida estereo
    constexpr uint8_t kPadNotes[64] = {
        0x25, 0x24, 0x2a, 0x52, 0x28, 0x26, 0x2e, 0x2c, 0x30, 0x2f, 0x2d, 0x2b, 0x31, 0x37, 0x33, 0x35,
        0x36, 0x45, 0x51, 0x50, 0x41, 0x42, 0x4c, 0x4d, 0x38, 0x3e, 0x3f, 0x40, 0x49, 0x4a, 0x47, 0x27,
        0x34, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x43, 0x44, 0x46, 0x48, 0x4b, 0x4e, 0x4f, 0x23, 0x29, 0x32,
        0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f, 0x60, 0x61, 0x62 };
    constexpr uint8_t kApsGlobals[0x2c] = { 0x00, 0x00, 0x02, 0x02, 0x02, 0x00, 0x0d, 0x23, 0x00, 0x00, 0x32, 0x00,
                                            0x00, 0x32, 0x32, 0x32, 0x64, 0x00, 0xc8, 0x00, 0x2c, 0x01 };

    constexpr int kPgmSize = 0x1200, kPgmNames = 0x002, kPgmLengths = 0x882, kPgmName = 0xa82, kPgmParams = 0xa92,
                  kPgmNotes = 0xac0, kPgmMixer = 0x10c0, kPgmPadTable = 0x11c0;
    constexpr int kApsHeader = 0x143;

    void put16 (uint8_t* p, int v) { p[0] = uint8_t (v); p[1] = uint8_t (v >> 8); }
    void put32 (uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t (v >> (8 * i)); }
    uint32_t get32 (const uint8_t* p) { return uint32_t (p[0]) | uint32_t (p[1]) << 8 | uint32_t (p[2]) << 16 | uint32_t (p[3]) << 24; }

    void putName (uint8_t* dst, const juce::String& s, int len, char pad)
    {
        const auto t = s.toRawUTF8();
        const int n = (int) std::min<size_t> ((size_t) len, std::strlen (t));
        std::memset (dst, pad, (size_t) len);
        std::memcpy (dst, t, (size_t) n);
    }
}

//==============================================================================
juce::String MpcDisk::cleanName (const juce::String& s)
{
    juce::String out;
    for (auto c : s.toUpperCase())
    {
        if (out.length() >= 16) break;
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '!' || c == '#' || c == '&')
            out += juce::String::charToString (c);
        else if (c == ' ' || c == '.' || c == '(' || c == ')')
            out += "_";
        else if (c == 0xc1 || c == 0xc0) out += "A";        // acentos -> letra sin acento
        else if (c == 0xc9 || c == 0xc8) out += "E";
        else if (c == 0xcd || c == 0xcc) out += "I";
        else if (c == 0xd3 || c == 0xd2) out += "O";
        else if (c == 0xda || c == 0xd9 || c == 0xdc) out += "U";
        else if (c == 0xd1) out += "N";
    }
    while (out.startsWith ("_")) out = out.substring (1);
    return out.isEmpty() ? juce::String ("SONIDO") : out;
}

int MpcDisk::noteForPad (int pad) noexcept
{
    return kPadNotes[juce::jlimit (0, 63, pad)];
}

//==============================================================================
juce::MemoryBlock MpcDisk::makeSnd (const MpcSound& s)
{
    const auto n = (uint32_t) s.pcm.size();
    juce::MemoryBlock mb (38 + (size_t) n * 2, true);
    auto* h = static_cast<uint8_t*> (mb.getData());
    h[0] = 1; h[1] = 2;
    putName (h + 2, cleanName (s.name), 16, ' ');
    h[0x13] = (uint8_t) juce::jlimit (0, 100, s.volume);
    put32 (h + 0x16, 0);                     // inicio
    put32 (h + 0x1a, n > 0 ? n - 1 : 0);     // fin
    put32 (h + 0x1e, n);                     // longitud
    put16 (h + 0x22, 0x07d0);
    put16 (h + 0x24, 1);
    for (uint32_t i = 0; i < n; ++i)
        put16 (h + 38 + i * 2, (uint16_t) s.pcm[i]);
    return mb;
}

juce::MemoryBlock MpcDisk::makePgm (const MpcProgram& p, const juce::StringArray& names, const std::vector<uint32_t>& lengths)
{
    juce::MemoryBlock mb (kPgmSize, true);
    auto* d = static_cast<uint8_t*> (mb.getData());
    d[0] = 7;
    for (int i = 0; i < std::min (names.size(), 128); ++i)
    {
        putName (d + kPgmNames + i * 17, names[i], 16, ' ');
        put32 (d + kPgmLengths + i * 4, i < (int) lengths.size() ? lengths[(size_t) i] : 0);
    }
    putName (d + kPgmName, cleanName (p.name), 16, 0);
    std::memcpy (d + kPgmParams, kProgramParams, sizeof (kProgramParams));
    for (int k = 0; k < 64; ++k)
    {
        std::memcpy (d + kPgmNotes + k * 24, kNoteEntry, 24);
        std::memcpy (d + kPgmMixer + k * 4, kMixerEntry, 4);
    }
    for (const auto& a : p.pads)
        if (a.sound >= 0 && a.sound < 128)
            d[kPgmNotes + (noteForPad (a.pad) - 35) * 24] = (uint8_t) a.sound;
    std::memcpy (d + kPgmPadTable, kPadNotes, 64);
    return mb;
}

//==============================================================================
void MpcDisk::formatImage()
{
    img.assign ((size_t) kImageBytes, 0);
    for (int part = 0; part < kPartitions; ++part)
    {
        auto* b = img.data() + partBase (part);
        b[0] = 0xe9;
        std::memcpy (b + 3, "MPC-60  ", 8);
        put16 (b + 11, 512); b[13] = kSpc; put16 (b + 14, kRes); b[16] = kNumFats; put16 (b + 17, kRootEntries);
        put16 (b + 19, kPartitionSectors); b[21] = 0xf8; put16 (b + 22, kFatSectors); put16 (b + 24, 16); put16 (b + 26, 16);
        put32 (b + 0x44, kPartitionSectors); put32 (b + 0x48, 2 * kPartitionSectors);
        b[0x1fc] = 0x55; b[0x1fd] = 0xaa; b[0x1fe] = 0x55; b[0x1ff] = 0xaa;
        for (int f = 0; f < kNumFats; ++f)
        {
            auto* fat = b + (kRes + f * kFatSectors) * 512;
            const uint8_t start[5] = { 0xf8, 0xff, 0xff, 0xff, 0xff };   // como lo deja el formateo del sistema
            std::memcpy (fat, start, 5);
        }
    }
}

bool MpcDisk::open (const juce::File& image, juce::String& message)
{
    file = image;
    if (! image.existsAsFile())
    {
        formatImage();
        return true;
    }
    juce::MemoryBlock mb;
    if (! image.loadFileAsData (mb) || mb.getSize() < (size_t) kPartitionSectors * 512)
    {
        message = "No pude leer " + image.getFileName();
        return false;
    }
    img.assign (static_cast<const uint8_t*> (mb.getData()), static_cast<const uint8_t*> (mb.getData()) + mb.getSize());
    if (img.size() < (size_t) kImageBytes)
        img.resize ((size_t) kImageBytes, 0);
    if (std::memcmp (img.data() + 3, "MPC-60", 6) != 0)
    {
        message = image.getFileName() + " no es un disco de la MPC3000.";
        return false;
    }
    return true;
}

void MpcDisk::syncFats()
{
    // la segunda FAT es copia de la primera
    for (int part = 0; part < kPartitions; ++part)
    {
        auto* b = img.data() + partBase (part);
        std::memcpy (b + (kRes + kFatSectors) * 512, b + kRes * 512, (size_t) kFatSectors * 512);
    }
}

juce::String MpcDisk::addSound (MpcSound s, const juce::StringArray& taken, juce::String& message)
{
    const auto files = listFiles (0); const auto base = cleanName (s.name).substring (0, 16); auto n = base;
    for (int k = 2; taken.contains (n) || files.contains (n + ".SND"); ++k) { const auto tail = "_" + juce::String (k); n = base.substring (0, 16 - tail.length()) + tail; }
    s.name = n; const auto snd = makeSnd (s);
    if (! writeFile (0, n, "SND", snd.getData(), snd.getSize())) { message = "No cabe en el disco SCSI de la MPC (particion A)"; return {}; }
    return n;
}

std::vector<std::pair<uint32_t, juce::MemoryBlock>> MpcDisk::changes (const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    std::vector<std::pair<uint32_t, juce::MemoryBlock>> v; const size_t n = std::min (a.size(), b.size()) / 512;
    for (size_t i = 0; i < n;)
    {
        if (std::memcmp (&a[i * 512], &b[i * 512], 512) == 0) { ++i; continue; }
        size_t e = i; while (e < n && e - i < 64 && std::memcmp (&a[e * 512], &b[e * 512], 512) != 0) ++e;
        v.push_back ({ (uint32_t) i, juce::MemoryBlock (&b[i * 512], (e - i) * 512) }); i = e;
    }
    return v;
}

bool MpcDisk::save (juce::String& message)
{
    syncFats();
    file.getParentDirectory().createDirectory();
    if (! file.replaceWithData (img.data(), img.size()))
    {
        message = "No pude escribir " + file.getFullPathName();
        return false;
    }
    return true;
}

//==============================================================================
int MpcDisk::fatGet (int part, int n) const noexcept
{
    const auto* fat = img.data() + partBase (part) + kRes * 512;
    const int o = n * 3 / 2;
    const int v = fat[o] | fat[o + 1] << 8;
    return (n & 1) ? v >> 4 : v & 0xfff;
}

void MpcDisk::fatSet (int part, int n, int v) noexcept
{
    auto* fat = img.data() + partBase (part) + kRes * 512;
    const int o = n * 3 / 2;
    if (n & 1) { fat[o] = uint8_t ((fat[o] & 0x0f) | ((v << 4) & 0xf0)); fat[o + 1] = uint8_t (v >> 4); }
    else       { fat[o] = uint8_t (v); fat[o + 1] = uint8_t ((fat[o + 1] & 0xf0) | ((v >> 8) & 0x0f)); }
}

std::vector<MpcDisk::DirEntry> MpcDisk::readDir (int part) const
{
    std::vector<DirEntry> out;
    const auto* root = img.data() + partBase (part) + kRootSector * 512;
    for (int i = 0; i < kRootEntries; ++i)
    {
        const auto* e = root + i * 32;
        if (e[0] == 0) break;
        if (e[0] == 0xe5 || (e[11] & 0x08)) continue;
        DirEntry d;
        juce::String n (juce::CharPointer_ASCII ((const char*) e), 8);
        if (e[12] != 0) n += juce::String (juce::CharPointer_ASCII ((const char*) e + 12), 8);
        d.name = n.trimEnd();
        d.ext = juce::String (juce::CharPointer_ASCII ((const char*) e + 8), 3).trimEnd();
        d.cluster = e[26] | e[27] << 8;
        d.size = get32 (e + 28);
        d.slot = i;
        out.push_back (d);
    }
    return out;
}

juce::StringArray MpcDisk::listFiles (int part) const
{
    juce::StringArray s;
    for (const auto& d : readDir (part)) s.add (d.name + "." + d.ext);
    return s;
}

juce::MemoryBlock MpcDisk::readFile (int part, const juce::String& name, const juce::String& ext) const
{
    for (const auto& d : readDir (part))
        if (d.name.equalsIgnoreCase (name) && d.ext.equalsIgnoreCase (ext))
        {
            juce::MemoryBlock mb;
            int c = d.cluster;
            while (c >= 2 && c < 0xff8 && mb.getSize() < d.size)
            {
                mb.append (img.data() + partBase (part) + (size_t) (kData0 + (c - 2) * kSpc) * 512, kClusterBytes);
                c = fatGet (part, c);
            }
            mb.setSize (std::min<size_t> (mb.getSize(), d.size));
            return mb;
        }
    return {};
}

void MpcDisk::removeFile (int part, const juce::String& name, const juce::String& ext)
{
    auto* root = img.data() + partBase (part) + kRootSector * 512;
    for (const auto& d : readDir (part))
        if (d.name.equalsIgnoreCase (name) && d.ext.equalsIgnoreCase (ext))
        {
            int c = d.cluster;
            while (c >= 4 && c < 0xff8 && c < kClusters + 2)
            {
                const int next = fatGet (part, c);
                fatSet (part, c, 0);
                c = next;
            }
            root[d.slot * 32] = 0xe5;
        }
}

bool MpcDisk::writeFile (int part, const juce::String& name, const juce::String& ext, const void* data, size_t size)
{
    removeFile (part, name, ext);
    const int need = std::max (1, (int) ((size + kClusterBytes - 1) / kClusterBytes));
    std::vector<int> cl;
    for (int c = 4; c < kClusters + 2 && (int) cl.size() < need; ++c)   // 2 y 3 los reserva el formateo
        if (fatGet (part, c) == 0) cl.push_back (c);
    if ((int) cl.size() < need)
        return false;   // no cabe

    // entrada de directorio libre
    auto* root = img.data() + partBase (part) + kRootSector * 512;
    int slot = -1;
    for (int i = 0; i < kRootEntries && slot < 0; ++i)
        if (root[i * 32] == 0 || root[i * 32] == 0xe5) slot = i;
    if (slot < 0)
        return false;

    for (size_t i = 0; i < cl.size(); ++i)
    {
        fatSet (part, cl[i], i + 1 < cl.size() ? cl[i + 1] : 0xfff);
        auto* dst = img.data() + partBase (part) + (size_t) (kData0 + (cl[i] - 2) * kSpc) * 512;
        const size_t off = i * kClusterBytes, n = std::min<size_t> (kClusterBytes, size - std::min (size, off));
        std::memset (dst, 0, kClusterBytes);
        if (n) std::memcpy (dst, static_cast<const uint8_t*> (data) + off, n);
    }
    auto* e = root + slot * 32;
    std::memset (e, 0, 32);
    const auto up = name.toUpperCase();
    putName (e, up.substring (0, 8), 8, ' ');
    putName (e + 8, ext.toUpperCase(), 3, ' ');
    if (up.length() > 8) putName (e + 12, up.substring (8, 16), 8, ' ');
    put16 (e + 26, cl[0]);
    put32 (e + 28, (uint32_t) size);
    return true;
}

//==============================================================================
juce::MemoryBlock MpcDisk::makeAps (const juce::String& name, int part) const
{
    // Junta todos los programas de la particion (hasta 24, en orden alfabetico) en un APS:
    // cada bloque es la parte del PGM desde el nombre; los numeros de sonido pasan a una tabla comun.
    juce::StringArray pgms;
    for (const auto& d : readDir (part))
        if (d.ext == "PGM") pgms.add (d.name);
    pgms.sort (true);
    while (pgms.size() > 24) pgms.remove (24);

    juce::StringArray global;
    juce::MemoryBlock out (kApsHeader, true);
    auto* h = static_cast<uint8_t*> (out.getData());
    h[0] = 0x0a; h[1] = 0x00; h[2] = 0x18;
    put32 (h + 3, 0x2274);
    putName (h + 7, cleanName (name), 16, 0);
    std::memcpy (h + 0x17, kApsGlobals, sizeof (kApsGlobals));
    for (int k = 0; k < 64; ++k) std::memcpy (h + 0x43 + k * 4, kMixerEntry, 4);

    for (int k = 0; k < 24; ++k)
    {
        juce::MemoryBlock pg;
        if (k < pgms.size()) pg = readFile (part, pgms[k], "PGM");
        if (pg.getSize() < (size_t) kPgmSize)
        {
            MpcProgram empty;
            empty.name = "PROGRAM_" + juce::String (k + 1).paddedLeft ('0', 2);
            pg = makePgm (empty, {}, {});
        }
        auto* d = static_cast<uint8_t*> (pg.getData());
        std::map<int, int> remap;
        for (int i = 0; i < 128; ++i)
        {
            if (d[kPgmNames + i * 17] == 0) break;
            const auto sn = juce::String (juce::CharPointer_ASCII ((const char*) d + kPgmNames + i * 17), 16).trimEnd();
            int g = global.indexOf (sn, true);
            if (g < 0 && global.size() < 128) { global.add (sn); g = global.size() - 1; }
            remap[i] = g;
        }
        for (int n = 0; n < 64; ++n)
        {
            auto& idx = d[kPgmNotes + n * 24];
            if (idx != 0xff) idx = (uint8_t) (remap.count (idx) && remap[idx] >= 0 ? remap[idx] : 0xff);
        }
        out.append (d + kPgmName, kPgmSize - kPgmName);
    }
    juce::MemoryBlock table (128 * 17, true);
    for (int i = 0; i < global.size(); ++i)
        putName (static_cast<uint8_t*> (table.getData()) + i * 17, global[i], 16, ' ');
    out.append (table.getData(), table.getSize());
    return out;
}

bool MpcDisk::addProgram (const MpcProgram& p, bool startup, juce::String& message)
{
    constexpr int part = 0;
    juce::StringArray names;
    std::vector<uint32_t> lengths;
    for (const auto& s : p.sounds)
    {
        auto n = cleanName (s.name);
        for (int k = 2; names.contains (n); ++k)   // nombres repetidos -> NOMBRE_2
            n = cleanName (s.name).substring (0, 13) + "_" + juce::String (k);
        names.add (n);
        lengths.push_back ((uint32_t) s.pcm.size());
        MpcSound copy = s;
        copy.name = n;
        const auto snd = makeSnd (copy);
        if (! writeFile (part, n, "SND", snd.getData(), snd.getSize()))
        {
            message = "No cabe en la particion A del disco (" + n + ").";
            return false;
        }
    }
    const auto pgm = makePgm (p, names, lengths);
    if (! writeFile (part, cleanName (p.name), "PGM", pgm.getData(), pgm.getSize()))
    {
        message = "No cabe el programa en el disco.";
        return false;
    }
    if (startup)
    {
        const auto aps = makeAps ("STARTUP", part);
        if (! writeFile (part, "STARTUP", "APS", aps.getData(), aps.getSize()))
        {
            message = "No cabe STARTUP.APS en el disco.";
            return false;
        }
    }
    message = "Programa " + cleanName (p.name) + " con " + juce::String ((int) p.sounds.size()) + " sonidos en el disco SCSI (particion A).";
    return true;
}

} // namespace mpc3000
