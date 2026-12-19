// MPC3000 Studio - definiciones del panel frontal.
//
// El procesador del panel de la MPC3000 (uPD78C10 con la ROM IC602) solo envia; no recibe nada.
// Manda al TE7774 (canal 3, 31250 baudios 8N1) mensajes de 3 bytes con forma de MIDI. Este
// formato se saco del analisis del sistema operativo (MPC.SYS 3.11, rutina de la IRQ5):
//
//   90 pp vv   pad pp (0-15) golpeado con velocidad vv (1-127); vv = 0 al soltarlo
//   A0 pp xx   presion (aftertouch) del pad pp
//   90 kk vv   boton kk (0x40-0x79): vv != 0 pulsado, vv = 0 soltado
//   B0 cc vv   slider Note Variation, vv = 0-127 (cc no lo usa el sistema)
//   E0 00 00   rueda Data Entry +1        E0 7F 7F   rueda Data Entry -1
//
// Los LEDs no pasan por el panel: los enciende el procesador principal directamente con dos
// latches 74HC259 (puertos 0x00 y 0x20).
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace mpc3000
{
//==============================================================================
// Botones fisicos (los 58 de la matriz de 8x8 del panel) + SHIFT virtual de la interfaz.
enum class Button : uint8_t
{
    PadBank, FullLevel, SixteenLevels, After, Assign,
    Num7, Num8, Num9, Num4, Num5, Num6, Num1, Num2, Num3, Num0, Dot, Enter, Minus, Plus,
    Disk, ProgramSounds, MixerEffects, Midi, Song, Other,
    SeqEdit, StepEdit, EditLoop, TempoSync, Transpose, SimulSeq,
    AutoPunch, CountIn, WaitFor,
    Soft1, Soft2, Soft3, Soft4,
    Left, Up, Down, Right,
    Erase, TimingCorrect, TapTempo, MainScreen, Help,
    Stop, Play, PlayStart, Rec, Overdub, Locate,
    RewindBar, RewindStep, ForwardStep, ForwardBar,   // <<  <  >  >>
    Shift,                                            // no existe en la MPC3000: solo interfaz
    Count
};

inline constexpr int kNumButtons = static_cast<int> (Button::Count);

struct ButtonInfo
{
    Button id;
    std::string_view label;
    uint8_t panelCode;   // byte kk que envia la ROM IC602 (0 = no se envia)
    bool verified;       // true = comprobado en el codigo del sistema operativo
};

// Codigos 0x40-0x79: la tabla del sistema operativo convierte kk-0x40 en una funcion. verified=true:
// comprobado en pantalla con el sistema 3.11 real; false: deducido del orden de la tabla del sistema.
inline constexpr std::array<ButtonInfo, kNumButtons> kButtons { {
    { Button::PadBank,       "PAD BANK",       0x5c, true  },
    { Button::FullLevel,     "FULL LEVEL",     0x40, true  },
    { Button::SixteenLevels, "16 LEVELS",      0x41, true  },
    { Button::After,         "AFTER",          0x42, true  },
    { Button::Assign,        "ASSIGN",         0x79, true  },
    { Button::Num7,          "7",              0x43, true  },
    { Button::Num8,          "8",              0x44, true  },
    { Button::Num9,          "9",              0x45, true  },
    { Button::Num4,          "4",              0x4b, true  },
    { Button::Num5,          "5",              0x4c, true  },
    { Button::Num6,          "6",              0x4d, true  },
    { Button::Num1,          "1",              0x54, true  },
    { Button::Num2,          "2",              0x55, true  },
    { Button::Num3,          "3",              0x56, true  },
    { Button::Num0,          "0",              0x5e, true  },
    { Button::Dot,           ".",              0x5d, false },
    { Button::Enter,         "ENTER",          0x5f, false },
    { Button::Minus,         "-",              0x6e, false },
    { Button::Plus,          "+",              0x65, false },
    { Button::Disk,          "DISK",           0x4e, true  },
    { Button::ProgramSounds, "PROGRAM/SOUNDS", 0x51, true  },
    { Button::MixerEffects,  "MIXER/EFFECTS",  0x50, true  },
    { Button::Midi,          "MIDI",           0x5a, true  },
    { Button::Song,          "SONG",           0x52, true  },
    { Button::Other,         "OTHER",          0x5b, true  },
    { Button::SeqEdit,       "SEQ EDIT",       0x57, true  },
    { Button::StepEdit,      "STEP EDIT",      0x58, true  },
    { Button::EditLoop,      "EDIT LOOP",      0x59, true  },
    { Button::TempoSync,     "TEMPO/SYNC",     0x4f, true  },
    { Button::Transpose,     "TRANSPOSE",      0x63, true  },
    { Button::SimulSeq,      "SIMUL SEQ",      0x64, true  },
    { Button::AutoPunch,     "AUTO PUNCH",     0x61, true  },
    { Button::CountIn,       "COUNT IN",       0x69, true  },
    { Button::WaitFor,       "WAIT FOR",       0x60, true  },
    { Button::Soft1,         "F1",             0x46, true  },
    { Button::Soft2,         "F2",             0x47, true  },
    { Button::Soft3,         "F3",             0x48, true  },
    { Button::Soft4,         "F4",             0x49, true  },
    { Button::Left,          "<-",             0x6a, false },
    { Button::Up,            "^",              0x62, false },
    { Button::Down,          "v",              0x6b, false },
    { Button::Right,         "->",             0x6c, false },
    { Button::Erase,         "ERASE",          0x66, true  },
    { Button::TimingCorrect, "TIMING CORRECT", 0x67, true  },
    { Button::TapTempo,      "TAP TEMPO",      0x68, false },
    { Button::MainScreen,    "MAIN SCREEN",    0x6d, true  },
    { Button::Help,          "HELP",           0x4a, true  },
    { Button::Stop,          "STOP",           0x76, true  },
    { Button::Play,          "PLAY",           0x77, false },
    { Button::PlayStart,     "PLAY START",     0x78, false },
    { Button::Rec,           "REC",            0x74, true  },
    { Button::Overdub,       "OVER DUB",       0x75, true  },
    { Button::Locate,        "LOCATE",         0x71, true  },
    { Button::RewindBar,     "<<",             0x6f, false },
    { Button::RewindStep,    "<",              0x70, false },
    { Button::ForwardStep,   ">",              0x72, true  },
    { Button::ForwardBar,    ">>",             0x73, true  },
    { Button::Shift,         "SHIFT",          0x00, true  },
} };

constexpr const ButtonInfo& info (Button b) noexcept { return kButtons[static_cast<size_t> (b)]; }

//==============================================================================
// LEDs reales (dos latches de 8: LOLED y HILED).
enum class Led : uint8_t
{
    EditLoop, SimulSeq, Transpose, WaitFor, CountIn, AutoPunch, Rec, Overdub,  // LOLED 0-7
    Play, BankA, BankB, BankC, BankD, FullLevel, SixteenLevels, After,         // HILED 0-7
    Count
};

inline constexpr int kNumLeds = static_cast<int> (Led::Count);
constexpr uint16_t ledBit (Led l) noexcept { return uint16_t (1u << static_cast<int> (l)); }

//==============================================================================
// Pads: 16 fisicos x 4 bancos = 64 pads logicos. Pad 0 = abajo a la izquierda (A01).
inline constexpr int kPadsPerBank = 16;
inline constexpr int kNumBanks = 4;

// El sistema convierte el numero de pad que manda el panel con la tabla
// 0c 0d 0e 0f 08 09 0a 0b 04 05 06 07 00 01 02 03 (el panel numera desde la fila de arriba).
constexpr uint8_t panelPadNumber (int logicalPad) noexcept
{
    return uint8_t ((3 - (logicalPad >> 2)) * 4 + (logicalPad & 3));
}

// Notas MIDI por defecto de la MPC3000: 37-52 banco A, 53-68 B, 69-84 C, 85-100 D.
inline constexpr int kFirstPadNote = 37;
constexpr int noteForPad (int bank, int pad) noexcept { return kFirstPadNote + bank * kPadsPerBank + pad; }
constexpr bool padForNote (int note, int& bank, int& pad) noexcept
{
    const int i = note - kFirstPadNote;
    if (i < 0 || i >= kNumBanks * kPadsPerBank)
        return false;
    bank = i / kPadsPerBank;
    pad = i % kPadsPerBank;
    return true;
}

// Bytes de estado del protocolo IC602
namespace proto
{
    inline constexpr uint8_t kPadOrButton = 0x90;
    inline constexpr uint8_t kPressure    = 0xa0;
    inline constexpr uint8_t kSlider      = 0xb0;
    inline constexpr uint8_t kWheel       = 0xe0;
    inline constexpr int kBaud = 31250;
}

//==============================================================================
// Pantalla LCD: LC7981 de 240x64 puntos (40 columnas x 8 filas de caracteres de 6x8).
inline constexpr int kLcdWidth = 240;
inline constexpr int kLcdHeight = 64;
inline constexpr int kLcdCols = 40;
inline constexpr int kLcdRows = 8;

// El secuenciador de la MPC3000 funciona a 96 pulsos por negra. El sistema recarga el temporizador 1
// del V53 (2 MHz) con 12.500.000 / (tempo x 10) en cada pulso.
inline constexpr int kPpqn = 96;

enum class VelocityCurve : uint8_t { Linear, Log, Exp, Fixed127 };
enum class SixteenLevelsParam : uint8_t { Velocity, Tune, Decay, Filter };
enum class SliderTarget : uint8_t { Tune, Decay, Attack, Filter };

} // namespace mpc3000
