// Archivos del usuario que usan las maquinas: sus ROM (se reconocen por su contenido, sueltas o en .zip) y las imagenes de los paneles.
// Se buscan una vez y queda una copia privada en %APPDATA%\XStudio\maquinas. Nunca vienen con el programa publico.
#pragma once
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
    static juce::Array<juce::File> roots()
    {
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory); juce::Array<juce::File> r;
        for (const auto& f : { juce::File::getSpecialLocation (juce::File::userDesktopDirectory), home.getChildFile ("OneDrive").getChildFile ("Desktop"), home.getChildFile ("Desktop"), home.getChildFile ("Downloads"), juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory() }) if (f.isDirectory()) r.addIfNotAlreadyThere (f);
        return r;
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
    // la foto del panel de una maquina (la que dio el usuario, sin retocar)
    static juce::Image picture (const juce::String& machine)
    {
        static std::map<juce::String, juce::Image> cache; if (const auto it = cache.find (machine); it != cache.end()) return it->second;
        static const std::map<juce::String, juce::String> given { { "sp12", "image_2b5a3aca" }, { "m1", "image_342974f7" }, { "dmx", "image_3c7d3a10" }, { "d50", "image_5624ea1a" }, { "mpc3000", "image_82f43371" }, { "hr16", "image_95e2aeca" }, { "asr10", "image_9ef8edf2" }, { "cs01", "image_c45b5a1a" }, { "mpc60", "image_d8a89762" }, { "tr707", "image_f4c0d773" }, { "dx100", "image_fffca09d" } };
        juce::MemoryBlock mb; const auto name = "panel-" + machine + ".jpg"; juce::Image im;
        if (extra() && extra() (name, mb)) im = juce::ImageFileFormat::loadFrom (mb.getData(), mb.getSize());
        const auto priv = privateFolder().getChildFile (name); if (! im.isValid() && priv.existsAsFile()) im = juce::ImageFileFormat::loadFrom (priv);
        if (! im.isValid()) for (const auto& r : roots()) if (const auto f = r.getChildFile ("imagenes maquinas").getChildFile (given.at (machine) + ".jpg"); f.existsAsFile()) { im = juce::ImageFileFormat::loadFrom (f); if (im.isValid()) { privateFolder().createDirectory(); f.copyFileTo (priv); break; } }
        return cache[machine] = im;
    }
};
}
