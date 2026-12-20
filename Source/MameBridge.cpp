#include "MameBridge.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace mpc3000
{
MameBridge::MameBridge (MPC3000PanelController& c) : juce::Thread ("MPC3000 core bridge"), controller (c) {}

MameBridge::~MameBridge() { stop(); }

juce::File MameBridge::defaultDataDir()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("MPC3000-Studio");
}

juce::File MameBridge::findMameNear (const juce::File& dataDir)
{
   #if JUCE_WINDOWS
    const juce::String exeName ("mpc3000.exe");
   #else
    const juce::String exeName ("mpc3000");
   #endif
    juce::Array<juce::File> dirs;
    // Standalone: junto al .exe. VST3: el binario esta en MPC3000 Studio.vst3/Contents/x86_64-win/,
    // asi que se sube unos niveles (y se mira tambien la carpeta "MPC3000-MAME" de cada nivel).
    auto d = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (int i = 0; i < 4 && d.exists(); ++i, d = d.getParentDirectory())
    {
        dirs.add (d);
        dirs.add (d.getChildFile ("MPC3000-MAME"));
    }
    dirs.add (dataDir.getChildFile ("mame"));
    dirs.add (dataDir);
    for (auto& dir : dirs)
        if (auto f = dir.getChildFile (exeName); f.existsAsFile())
            return f;
    return {};
}

juce::File MameBridge::findMpcSys (const juce::File& dataDir)
{
    auto isSys = [] (const juce::File& f) { return f.getFileName().equalsIgnoreCase ("MPC.SYS") && f.getSize() > 100000; };
    if (auto f = dataDir.getChildFile ("roms").getChildFile ("mpc3000").getChildFile ("mpc.sys"); isSys (f))
        return f;

    juce::Array<juce::File> roots;
    auto d = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (int i = 0; i < 3 && d.exists(); ++i, d = d.getParentDirectory())
        roots.add (d);
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    roots.add (juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    roots.add (juce::File::getSpecialLocation (juce::File::userDesktopDirectory));
    roots.add (home.getChildFile ("Downloads"));
    roots.add (juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    roots.add (home.getChildFile ("OneDrive").getChildFile ("Documents"));
    roots.add (home.getChildFile ("OneDrive").getChildFile ("Desktop"));

    int budget = 20000;   // carpetas como mucho: que no tarde
    for (auto& root : roots)
    {
        juce::Array<juce::File> level { root };
        for (int depth = 0; depth <= 3 && ! level.isEmpty() && budget > 0; ++depth)
        {
            juce::Array<juce::File> next;
            for (auto& dir : level)
            {
                if (--budget <= 0) break;
                for (const auto& e : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
                {
                    const auto& f = e.getFile();
                    if (e.isDirectory()) { if (depth < 3) next.add (f); }
                    else if (isSys (f)) return f;
                }
            }
            level.swapWith (next);
        }
    }
    return {};
}

juce::String MameBridge::statusText() const
{
    switch (currentState.load())
    {
        case State::Off:      return "Motor de prueba";
        case State::Starting: return "MPC3000 real: arrancando...";
        case State::Running:  return "MPC3000 real (sistema 3.11)";
        case State::Failed:   return "MPC3000 real: " + failReason;
    }
    return {};
}

//==============================================================================
bool MameBridge::start (const Settings& s, juce::String& message)
{
    stop();

    if (! s.mameExe.existsAsFile()) { message = "No encuentro el emulador mpc3000 (mpc3000.exe)."; return false; }
    if (! s.mpcSys.existsAsFile())  { message = "Elige el archivo MPC.SYS del sistema 3.11."; return false; }

    // MAME busca <rompath>/mpc3000/mpc.sys: se copia ahi (solo en tu computadora; nunca se distribuye).
    const auto romDir = s.dataDir.getChildFile ("roms").getChildFile ("mpc3000");
    romDir.createDirectory();
    const auto sysCopy = romDir.getChildFile ("mpc.sys");
    if (sysCopy.getSize() != s.mpcSys.getSize() || sysCopy.getLastModificationTime() < s.mpcSys.getLastModificationTime())
        if (! s.mpcSys.copyFileTo (sysCopy)) { message = "No pude copiar MPC.SYS a " + romDir.getFullPathName(); return false; }
    s.dataDir.getChildFile ("nvram").createDirectory();
    s.dataDir.getChildFile ("cfg").createDirectory();

    listener = std::make_unique<juce::StreamingSocket>();
    if (! listener->createListener (0, "127.0.0.1")) { message = "No pude abrir el puerto local para el emulador."; listener.reset(); return false; }
    const auto port = juce::String (listener->getBoundPort());

    // El proceso hijo hereda el entorno: asi sabe a que puerto conectarse.
   #if JUCE_WINDOWS
    _putenv_s ("MPC3000_BRIDGE", port.toRawUTF8());
   #else
    setenv ("MPC3000_BRIDGE", port.toRawUTF8(), 1);
   #endif

    juce::StringArray args { s.mameExe.getFullPathName(), "mpc3000", "-bios", "mpcsys",
                             "-rompath", s.dataDir.getChildFile ("roms").getFullPathName(),
                             "-nvram_directory", s.dataDir.getChildFile ("nvram").getFullPathName(),
                             "-cfg_directory", s.dataDir.getChildFile ("cfg").getFullPathName(),
                             "-video", "none", "-window", "-sound", "none", "-skip_gameinfo", "-noreadconfig" };
    if (s.floppy.existsAsFile())
        args.addArray ({ "-flop", s.floppy.getFullPathName() });
    if (s.scsiDisk.existsAsFile())
        args.addArray ({ "-scsi:0", "harddisk", "-hard", s.scsiDisk.getFullPathName() });

    child = std::make_unique<juce::ChildProcess>();
    if (! child->start (args, 0))
    {
        message = "No pude arrancar " + s.mameExe.getFileName();
        child.reset();
        listener.reset();
        return false;
    }

    audioFifo.reset();
    framesIn = 0;
    helloSeen = false;
    primed = false;
    midiOut.clear();
    currentState = State::Starting;
    startThread (juce::Thread::Priority::high);
    message = "Arrancando la MPC3000 (sistema 3.11)...";
    return true;
}

void MameBridge::stop()
{
    if (isThreadRunning())
    {
        signalThreadShouldExit();
        stopThread (3000);
    }
    if (child != nullptr)
    {
        if (child->isRunning() && ! child->waitForProcessToFinish (1500))
            child->kill();
        child.reset();
    }
    listener.reset();
    currentState = State::Off;
}

//==============================================================================
bool MameBridge::sendFrame (juce::StreamingSocket& s, uint8_t type, const uint8_t* data, int len)
{
    const uint8_t hdr[3] = { type, uint8_t (len & 0xff), uint8_t (len >> 8) };
    if (s.write (hdr, 3) != 3) return false;
    return len == 0 || s.write (data, len) == len;
}

void MameBridge::handleFrame (uint8_t type, const uint8_t* d, int len)
{
    switch (type)
    {
        case 'H':
            helloSeen = true;
            currentState = State::Running;
            controller.localModel = false;   // desde ahora bancos, niveles y LEDs los decide el sistema
            break;

        case 'A':
        {
            const int frames = len / (2 * kChannels);
            const auto scope = audioFifo.write (juce::jmin (frames, audioFifo.getFreeSpace()));
            int src = 0;
            auto copy = [&] (int start, int count)
            {
                for (int f = 0; f < count; ++f, ++src)
                    for (int ch = 0; ch < kChannels; ++ch)
                    {
                        const auto* p = d + (size_t) (src * kChannels + ch) * 2;
                        const auto v = (int16_t) (uint16_t (p[0]) | uint16_t (p[1]) << 8);
                        audioData[(size_t) (start + f) * kChannels + (size_t) ch] = (float) v / 32768.0f;
                    }
            };
            copy (scope.startIndex1, scope.blockSize1);
            copy (scope.startIndex2, scope.blockSize2);
            framesIn += (uint64_t) frames;
            break;
        }

        case 'L':
            if (len == (int) lcd.size())
            {
                const juce::SpinLock::ScopedLockType sl (lcdLock);
                std::memcpy (lcd.data(), d, lcd.size());
                ++lcdCount;
            }
            break;

        case 'E':
            if (len >= 2)
                controller.setLeds (uint16_t (d[0] | d[1] << 8));   // mismo orden que el enum Led (led0-15 del driver)
            break;

        default: break;
    }
}

void MameBridge::run()
{
    // 1. esperar a que el emulador se conecte
    std::unique_ptr<juce::StreamingSocket> sock;
    const auto deadline = juce::Time::getMillisecondCounter() + 30000;
    while (! threadShouldExit() && sock == nullptr)
    {
        if (listener->waitUntilReady (true, 100) == 1)
            sock.reset (listener->waitForNextConnection());
        if (sock == nullptr && (! child->isRunning() || juce::Time::getMillisecondCounter() > deadline))
        {
            failReason = child->isRunning() ? "el emulador no responde" : "el emulador se cerro (revisa MPC.SYS)";
            currentState = State::Failed;
            return;
        }
    }
    if (sock == nullptr)
        return;

    // 2. intercambio
    std::vector<uint8_t> in;
    in.reserve (1 << 17);
    std::vector<uint8_t> buf (1 << 16), outBytes;
    outBytes.reserve (8192);
    int idle = 0;

    while (! threadShouldExit())
    {
        const int ready = sock->waitUntilReady (true, 4);
        if (ready < 0)
            break;
        if (ready == 1)
        {
            const int n = sock->read (buf.data(), (int) buf.size(), false);
            if (n <= 0)
                break;   // el emulador se cerro
            in.insert (in.end(), buf.begin(), buf.begin() + n);
            size_t pos = 0;
            while (in.size() - pos >= 3)
            {
                const int len = in[pos + 1] | in[pos + 2] << 8;
                if ((int) (in.size() - pos) < 3 + len)
                    break;
                handleFrame (in[pos], in.data() + pos + 3, len);
                pos += 3 + (size_t) len;
            }
            in.erase (in.begin(), in.begin() + (std::ptrdiff_t) pos);
        }

        outBytes.clear();
        uint8_t b;
        while (outBytes.size() < 4096 && controller.popPanelByte (b))
            outBytes.push_back (b);
        if (! outBytes.empty() && ! sendFrame (*sock, 'P', outBytes.data(), (int) outBytes.size()))
            break;
        outBytes.clear();
        while (outBytes.size() < 4096 && midiOut.pop (b))
            outBytes.push_back (b);
        if (! outBytes.empty() && ! sendFrame (*sock, 'M', outBytes.data(), (int) outBytes.size()))
            break;

        if (++idle >= 250)
        {
            idle = 0;
            if (! child->isRunning())
                break;
        }
    }

    sendFrame (*sock, 'Q', nullptr, 0);
    sock->close();
    controller.localModel = true;
    if (! threadShouldExit())
    {
        failReason = "el emulador se detuvo";
        currentState = State::Failed;
    }
}

//==============================================================================
bool MameBridge::copyLcd (std::array<uint8_t, kLcdWidth * kLcdHeight / 8>& out) const
{
    if (lcdCount.load() == 0)
        return false;
    const juce::SpinLock::ScopedLockType sl (lcdLock);
    out = lcd;
    return true;
}

void MameBridge::pushMidi (const uint8_t* data, int size) noexcept
{
    if (currentState.load() != State::Running || midiOut.size() + size > 8000)
        return;   // un mensaje entero o nada
    for (int i = 0; i < size; ++i)
        midiOut.push (data[i]);
}

void MameBridge::readAudio (float* const* out, int frames, double hostRate) noexcept
{
    for (int ch = 0; ch < kChannels; ++ch)
        std::fill (out[ch], out[ch] + frames, 0.0f);
    if (currentState.load() != State::Running || hostRate <= 0)
        return;

    constexpr int target = 2646;   // ~60 ms de colchon frente a la deriva entre el reloj del emulador y el de la tarjeta
    int avail = audioFifo.getNumReady();
    if (! primed)
    {
        if (avail < target)
            return;
        primed = true;
        readFrac = 1.0;
        prevFrame.fill (0);
        nextFrame.fill (0);
    }
    if (avail > target * 4)
    {
        audioFifo.finishedRead (avail - target);   // el host estuvo parado: descartar lo viejo
        avail = target;
    }

    const double drift = juce::jlimit (-0.003, 0.003, (avail - target) / (double) target * 0.002);
    const double step = kCoreRate / hostRate * (1.0 + drift);

    for (int i = 0; i < frames; ++i)
    {
        while (readFrac >= 1.0)
        {
            const auto scope = audioFifo.read (1);
            if (scope.blockSize1 + scope.blockSize2 == 0)
            {
                primed = false;   // se vacio: silencio hasta volver a llenar el colchon
                return;
            }
            const int idx = scope.blockSize1 ? scope.startIndex1 : scope.startIndex2;
            prevFrame = nextFrame;
            std::memcpy (nextFrame.data(), &audioData[(size_t) idx * kChannels], sizeof (float) * kChannels);
            readFrac -= 1.0;
        }
        const auto t = (float) readFrac;
        for (int ch = 0; ch < kChannels; ++ch)
            out[ch][i] = prevFrame[(size_t) ch] + (nextFrame[(size_t) ch] - prevFrame[(size_t) ch]) * t;
        readFrac += step;
    }
}

} // namespace mpc3000
