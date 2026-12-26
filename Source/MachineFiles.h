// Archivos del usuario que usan las maquinas: sus ROM (se reconocen por su contenido, sueltas o en .zip) y las imagenes de los paneles.
// Se buscan una vez y queda una copia privada en %APPDATA%\XStudio\maquinas. Nunca vienen con el programa publico.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

namespace xstudio
{
inline uint32_t crc32 (const void* data, size_t n)
{
    static const auto table = [] { std::array<uint32_t, 256> t {}; for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = c & 1 ? c >> 1 ^ 0xedb88320u : c >> 1; t[i] = c; } return t; }();
    uint32_t c = ~0u; for (size_t i = 0; i < n; ++i) c = table[(c ^ static_cast<const uint8_t*> (data)[i]) & 255] ^ c >> 8; return ~c;
}
class MachineFiles
{
public:
    // otro sitio donde mirar antes (el paquete pegado al programa): nombre -> datos
    static std::function<bool (const juce::String&, juce::MemoryBlock&)>& extra() { static std::function<bool (const juce::String&, juce::MemoryBlock&)> f; return f; }
    static juce::File privateFolder() { return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("XStudio").getChildFile ("maquinas"); }
    static juce::String romName (uint32_t crc) { return "rom-" + juce::String::toHexString ((int) crc).paddedLeft ('0', 8) + ".bin"; }
    // carpetas del escritorio que guardan las de las maquinas ("proyecto maquinas"...)
    static juce::Array<juce::File> inside (const juce::Array<juce::File>& places)
    {
        juce::Array<juce::File> r; static const char* const known[] = { "imagenes maquinas", "korg m1", "roland d50", "roland tr707", "alesis hr16", "yamaha dx100", "oberheimdx", "emusp1200", "my asr", "samples iso", "fostexb16", "mackie" };
        for (const auto& p : places) for (const auto& e : juce::RangedDirectoryIterator (p, false, "*", juce::File::findDirectories)) { const auto d = e.getFile(); if (d.getFileName().startsWithChar ('.')) continue; for (auto* k : known) if (d.getChildFile (k).isDirectory()) { r.addIfNotAlreadyThere (d); break; } }
        return r;
    }
    static juce::Array<juce::File> roots()
    {
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory); juce::Array<juce::File> r;
        for (const auto& f : { juce::File::getSpecialLocation (juce::File::userDesktopDirectory), home.getChildFile ("OneDrive").getChildFile ("Desktop"), home.getChildFile ("Desktop"), home.getChildFile ("Downloads"), juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory() }) if (f.isDirectory()) r.addIfNotAlreadyThere (f);
        for (const auto& f : inside (r)) r.addIfNotAlreadyThere (f); return r;
    }
    // la ROM con ese CRC32; hints = palabras del nombre de su carpeta ("dx100"...)
    static bool rom (uint32_t crc, const juce::StringArray& hints, std::vector<uint8_t>& out, const juce::File& chosen = {})
    {
        const auto name = romName (crc); juce::MemoryBlock mb; auto give = [&] (const void* d, size_t n) { out.assign (static_cast<const uint8_t*> (d), static_cast<const uint8_t*> (d) + n); return true; };
        if (extra() && extra() (name, mb) && crc32 (mb.getData(), mb.getSize()) == crc) return give (mb.getData(), mb.getSize());
        const auto priv = privateFolder().getChildFile (name); if (priv.loadFileAsData (mb) && crc32 (mb.getData(), mb.getSize()) == crc) return give (mb.getData(), mb.getSize());
        auto keep = [&] (const juce::MemoryBlock& b) { privateFolder().createDirectory(); priv.replaceWithData (b.getData(), b.getSize()); return give (b.getData(), b.getSize()); };
        auto lookIn = [&] (const juce::File& dir)
        {
            for (const auto& e : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFiles))
            {
                const auto f = e.getFile(); const auto size = f.getSize(); if (size > 40 * 1024 * 1024) continue;
                if (f.hasFileExtension ("zip")) { juce::ZipFile z (f); for (int i = 0; i < z.getNumEntries(); ++i) if (const auto* en = z.getEntry (i); en != nullptr && en->uncompressedSize > 0 && en->uncompressedSize <= 4 * 1024 * 1024) { std::unique_ptr<juce::InputStream> in (z.createStreamForEntry (i)); juce::MemoryBlock b; if (in != nullptr) in->readIntoMemoryBlock (b); if (b.getSize() > 0 && crc32 (b.getData(), b.getSize()) == crc) return keep (b); } }
                else if (size > 0 && size <= 4 * 1024 * 1024) { juce::MemoryBlock b; if (f.loadFileAsData (b) && crc32 (b.getData(), b.getSize()) == crc) return keep (b); }
            }
            return false;
        };
        if (chosen.isDirectory() && lookIn (chosen)) return true;
        for (const auto& r : roots()) for (const auto& e : juce::RangedDirectoryIterator (r, false, "*", juce::File::findDirectories)) { const auto n = e.getFile().getFileName().toLowerCase(); for (const auto& h : hints) if (n.contains (h)) { if (lookIn (e.getFile())) return true; break; } }
        return false;
    }
    // los volcados que lleva un archivo: .syx tal cual, o los que haya dentro de un .mid (asi publica Roland sus bancos)
    static std::vector<uint8_t> sysex (const void* data, size_t n)
    {
        const auto* d = static_cast<const uint8_t*> (data); if (n > 4 && d[0] == 0xf0) return { d, d + n }; std::vector<uint8_t> out; if (n < 14 || std::memcmp (d, "MThd", 4) != 0) return out;
        juce::MemoryInputStream in (data, n, false); juce::MidiFile f; if (! f.readFrom (in)) return out; for (int t = 0; t < f.getNumTracks(); ++t) for (const auto* e : *f.getTrack (t)) if (e->message.isSysEx()) out.insert (out.end(), e->message.getRawData(), e->message.getRawData() + e->message.getRawDataSize()); return out;
    }
    // el banco de fabrica del D-50 (el que empieza por Fantasia), en .syx, .mid o dentro de un .zip de su carpeta
    static bool isD50Factory (const std::vector<uint8_t>& b) { static const uint8_t fantasia[] = { 6, 27, 40, 46, 27, 45, 35, 27 }; return b.size() > 25000 && b[1] == 0x41 && std::search (b.begin(), b.end(), std::begin (fantasia), std::end (fantasia)) != b.end(); }
    static bool d50Factory (std::vector<uint8_t>& out)
    {
        const auto priv = privateFolder().getChildFile ("d50-fabrica.syx"); juce::MemoryBlock mb; if (priv.loadFileAsData (mb)) { out = sysex (mb.getData(), mb.getSize()); if (isD50Factory (out)) return true; }
        auto good = [&] (const juce::MemoryBlock& b) { out = sysex (b.getData(), b.getSize()); if (! isD50Factory (out)) return false; privateFolder().createDirectory(); priv.replaceWithData (out.data(), out.size()); return true; };
        for (const auto& r : roots()) for (const auto& e : juce::RangedDirectoryIterator (r, false, "*", juce::File::findDirectories))
        {
            const auto n = e.getFile().getFileName().toLowerCase(); if (! n.contains ("d50") && ! n.contains ("d-50")) continue;
            for (const auto& x : juce::RangedDirectoryIterator (e.getFile(), true, "*", juce::File::findFiles))
            {
                const auto f = x.getFile(); juce::MemoryBlock b; if (f.hasFileExtension ("syx;mid") && f.getSize() < (1 << 20) && f.loadFileAsData (b) && good (b)) return true;
                if (f.hasFileExtension ("zip") && f.getSize() < (32 << 20)) { juce::ZipFile z (f); for (int i = 0; i < z.getNumEntries(); ++i) if (const auto* en = z.getEntry (i); en->uncompressedSize > 25000 && en->uncompressedSize < (1 << 20) && (en->filename.endsWithIgnoreCase (".syx") || en->filename.endsWithIgnoreCase (".mid"))) if (std::unique_ptr<juce::InputStream> in (z.createStreamForEntry (i)); in != nullptr) { juce::MemoryBlock q; in->readIntoMemoryBlock (q); if (good (q)) return true; } }
            }
        }
        return false;
    }
    // el banco de fabrica de la M1 (100 programas, 100 combinaciones y ajustes) en .syx, suelto o dentro de un .zip
    static bool isM1Factory (const std::vector<uint8_t>& b) { static const uint8_t all[] = { 0x19, 0x4c }; return b.size() > 25000 && b[1] == 0x42 && b[3] == 0x19 && std::search (b.begin(), b.end(), std::begin (all), std::end (all)) != b.end(); }
    static bool m1Factory (std::vector<uint8_t>& out, const juce::File& chosen = {})
    {
        const auto priv = privateFolder().getChildFile ("m1-fabrica.syx"); juce::MemoryBlock mb; if (! chosen.exists() && priv.loadFileAsData (mb)) { out = sysex (mb.getData(), mb.getSize()); if (isM1Factory (out)) return true; } if (extra() && extra() ("m1-fabrica.syx", mb)) { out = sysex (mb.getData(), mb.getSize()); if (isM1Factory (out)) return true; }
        auto good = [&] (const juce::MemoryBlock& b, const juce::String& name) { out = sysex (b.getData(), b.getSize()); if (! isM1Factory (out) || name.toLowerCase().contains ("ex.")) return false; privateFolder().createDirectory(); priv.replaceWithData (out.data(), out.size()); return true; };
        auto look = [&] (const juce::File& dir)
        {
            for (const auto& x : juce::RangedDirectoryIterator (dir, true, "*.syx;*.mid;*.zip", juce::File::findFiles))
            {
                const auto f = x.getFile(); juce::MemoryBlock b; if (f.hasFileExtension ("syx;mid") && f.getSize() < (1 << 20) && f.loadFileAsData (b) && good (b, f.getFileName())) return true;
                if (f.hasFileExtension ("zip") && f.getSize() < (32 << 20)) { juce::ZipFile z (f); for (int i = 0; i < z.getNumEntries(); ++i) if (const auto* en = z.getEntry (i); en->uncompressedSize > 25000 && en->uncompressedSize < (1 << 20) && (en->filename.endsWithIgnoreCase (".syx") || en->filename.endsWithIgnoreCase (".mid"))) if (std::unique_ptr<juce::InputStream> in (z.createStreamForEntry (i)); in != nullptr) { juce::MemoryBlock q; in->readIntoMemoryBlock (q); if (good (q, en->filename)) return true; } }
            }
            return false;
        };
        if (chosen.isDirectory() && look (chosen)) return true; for (const auto& r : roots()) for (const auto& e : juce::RangedDirectoryIterator (r, false, "*", juce::File::findDirectories)) { const auto n = e.getFile().getFileName().toLowerCase(); if ((n.contains ("m1") || n.contains ("korg")) && look (e.getFile())) return true; } return false;
    }
    // la foto del panel de una maquina (la que dio el usuario, sin retocar)
    static juce::Image picture (const juce::String& machine)
    {
        static std::map<juce::String, juce::Image> cache; if (const auto it = cache.find (machine); it != cache.end()) return it->second;
        static const std::map<juce::String, juce::String> given { { "sp12", "image_2b5a3aca" }, { "m1", "image_342974f7" }, { "dmx", "image_3c7d3a10" }, { "d50", "image_5624ea1a" }, { "mpc3000", "image_82f43371" }, { "hr16", "image_95e2aeca" }, { "asr10", "image_9ef8edf2" }, { "cs01", "image_c45b5a1a" }, { "mpc60", "image_d8a89762" }, { "tr707", "image_f4c0d773" }, { "dx100", "image_fffca09d" }, { "proteus", "image_45e9f83a" }, { "u110", "image_a607430a_1" }, { "b16", "image_14c937df" }, { "1604", "image_e2d9ab1b" } };
        juce::MemoryBlock mb; const auto name = "panel-" + machine + ".jpg"; juce::Image im;
        if (extra() && extra() (name, mb)) im = juce::ImageFileFormat::loadFrom (mb.getData(), mb.getSize());
        const auto priv = privateFolder().getChildFile (name); if (! im.isValid() && priv.existsAsFile()) im = juce::ImageFileFormat::loadFrom (priv);
        if (! im.isValid()) for (const auto& r : roots()) for (const auto& f : { r.getChildFile ("imagenes maquinas").getChildFile (given.at (machine) + ".jpg"), r.getChildFile ("fostexb16").getChildFile (given.at (machine) + ".jpg"), r.getChildFile ("mackie").getChildFile (given.at (machine) + ".jpg"), r.getChildFile (given.at (machine) + ".jpg") }) if (f.existsAsFile() && ! im.isValid()) { im = juce::ImageFileFormat::loadFrom (f); if (im.isValid()) { privateFolder().createDirectory(); f.copyFileTo (priv); } }
        return cache[machine] = im;
    }
};
}
