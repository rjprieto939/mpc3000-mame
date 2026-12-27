// license:BSD-3-Clause
// copyright-holders:R. Belmont
/***************************************************************************

    mpc3000.cpp - Akai / Roger Linn MPC3000 music workstation
    Driver by R. Belmont
    Thanks go to Guru, Happy, crazyc, and AJR

    Hardware:
        CPU: NEC V53 (32 MHz)
             8086-compatible CPU
             8237-compatible DMA controller
             8254-compatible timer
             8259-compatible IRQ controller
        Floppy: uPD72069 (3000)
        SCSI: MB89352
        LCD: LC7981
        Quad-UART: TE7774 (3000)
        Panel controller CPU: NEC uPD78C10AGQ @ 12 MHz
        Sound DSP: L7A1045-L6028
            DSP's wavedata bus is 16 bits wide and has 24 address bits (32 MiB total sample space)

        DMA channel 0 is SCSI, 1 is floppy, 2 is IC31 (some sort of direct-audio stream?), and 3 is the L7A1045 DSP
        IRQ 3 is wire-OR of the 72069 FDC and 89352 SCSI
        IRQ 4 is wire-OR of all 4 TXRDYs on the TE7774
        IRQ 5 is wire-OR of RXRDY1, 2, and 3 on the TE7774
        IRQ 6 is the SMPTE sync in
        IRQ 7 is RXRDY4 on the TE7774

        TE7774 hookups: RXD1 is MIDI IN 1, RXD2 is MIDI IN 2, RXD3 and 4 are wire-ORed to the uPD7810's TX line.
                        TXD1-4 are MIDI OUTs 1, 2, 3, and 4.

MPCs on other hardware:

    MPC4000:
        CPU, LCD, panel controller: SA1110 StrongARM @ 176 MHz
        SCSI: FAS236 (same as NCR 53CF96)
        IDE, UART, DMA controller: FPGA XC2S100-5TQ144C
        USB Host: SL811HST
        USB function controller: NET2890
        DSP, MIDI: MB87L185PFVS-G-BND (gate array?)

    MPC1000:
        CPU, LCD, UART, panel controller, DSP: SH-3 7712 (HD6417712)

    MPC500:
        CPU, LCD, UART, panel controller, DSP: SH-3 7727 (HD6417727) @ 100 MHz

    MPC2500:
        CPU, LCD, UART, panel controller, DSP: SH-3 7727 (HD6417727) @ 160 MHz

    --------------------------------------------------------------------------
    MPC3000 key & LED matrices

    PB0-PB3 drum pad row select
    PB4-PB7 drum pad column sense input
    AN0-AN3 drum pad column velocity input
    PC1-PC3 row select output
    PC4-PC5 encoder knob quadrature input
    PA0-PA7 column sense input

    main buttons:
    Y0 row: PAD BANK    FULL LEVEL     keypad 7    keypad 8  keypad 9   DISK        PROGRAM/SOUNDS MIXER/EFFECTS
    Y1 row: 16 LEVELS   ASSIGN         keypad 4    keypad 5  keypad 6   MIDI        SONG           OTHER
    Y2 row: AFTER                      keypad 1    keypad 2  keypad 3   SEQ EDIT    STEP EDIT      EDIT LOOP
    Y3 row: SOFT KEY 1  SOFT KEY 2     keypad 0    keypad .  ENTER      TEMPO/SYNC  TRANSPOSE      SIMUL SEQ
    Y4 row: SOFT KEY 3  SOFT KEY 4                 <         <<         AUTO PUNCH  COUNT IN       WAIT FOR
    Y5 row:                            keypad -    keypad +  <- (LEFT)  ^ (UP)      \/ (DOWN)      > (RIGHT)
    Y6 row:                                        ERASE     TIMING C   TAP TEMPO   MAIN SCREEN    HELP
    Y7 row: STOP        PLAY           PLAY START  REC       OVER DUB   LOCATE      >              >>

    LEDs:
    LOLED x A1-A4 = EDIT LOOP, SIMUL SEQ, TRANSPOSE, WAIT FOR, COUNT IN, AUTO PUNCH, REC, OVER DUB
    HILED x A1-A4 = PLAY, BANK A, BANK B, BANK C, BANK D, FULL LEVEL, 16 LEVELS, AFTER

***************************************************************************/

#include "emu.h"

#include <algorithm>
#include <deque>

#include "bus/midi/midi.h"
#include "bus/nscsi/devices.h"
#include "cpu/nec/v5x.h"
#include "cpu/upd7810/upd7810.h"
#include "imagedev/floppy.h"
#include "imagedev/harddriv.h"
#include "machine/74259.h"
#include "machine/i8255.h"
#include "machine/input_merger.h"
#include "machine/mb87030.h"
#include "machine/nvram.h"
#include "machine/pit8253.h"
#include "machine/te7774.h"
#include "machine/timer.h"
#include "machine/upd765.h"
#include "sound/l7a1045_l6028_dsp_a.h"
#include "video/hd61830.h"

#include "emupal.h"
#include "screen.h"
#include "video.h"
#include "softlist_dev.h"
#include "speaker.h"

#include "formats/dfi_dsk.h"
#include "formats/hxchfe_dsk.h"
#include "formats/hxcmfm_dsk.h"
#include "formats/imd_dsk.h"
#include "formats/mfi_dsk.h"
#include "formats/td0_dsk.h"
#include "formats/dsk_dsk.h"
#include "formats/pc_dsk.h"
#include "formats/ipf_dsk.h"

#include "mpc3000.lh"

#include "osdfile.h"

#include <cstdlib>

//**************************************************************************
//  mpc3000-mame: puente con MPC3000 Studio (VST3/Standalone)
//
//  Si la variable de entorno MPC3000_BRIDGE tiene un puerto, el driver se conecta a
//  127.0.0.1:puerto y habla por ahi con el plugin. Cada mensaje es [tipo][longitud 16 bits LE][datos]:
//    plugin -> MAME  'P' bytes del protocolo del panel IC602 (los mismos que mandaria la ROM del panel)
//                    'M' bytes MIDI para el MIDI IN 1
//                    'I' entrada de sampleo: muestras de 16 bits intercaladas L R a 44,1 kHz
//                    'K' escribir sectores en el disco SCSI
//                    'S' guardar la maquina entera en un archivo de estado (nombre)    'R' recuperarla
//                    'Q' salir
//    MAME -> plugin  'H' hola: version, frecuencia de muestreo (32 bits), canales
//                    'A' audio: muestras de 16 bits intercaladas, 10 canales (L, R, salidas 1-8)
//                    'L' pantalla: 240x64 a 1 bit por pixel (1920 bytes), solo cuando cambia
//                    'E' LEDs: 16 bits (bit n = ledn)
//                    'T' texto de la pantalla: 8 lineas de 40 caracteres, solo cuando cambia
//                    'O' MIDI OUT: [conector 0-3][bytes]
//  Si el plugin se cierra, MAME se cierra tambien.
//**************************************************************************

DECLARE_DEVICE_TYPE(MPC3000_AUDIO_TAP, mpc3000_audio_tap_device)

class mpc3000_audio_tap_device : public device_t, public device_sound_interface
{
public:
	mpc3000_audio_tap_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
		: device_t(mconfig, MPC3000_AUDIO_TAP, tag, owner, clock)
		, device_sound_interface(mconfig, *this)
	{ }

	static constexpr int CHANNELS = 10;
	std::vector<int16_t> m_pending;   // muestras intercaladas aun no enviadas
	bool m_capture = false;

protected:
	virtual void device_start() override ATTR_COLD { m_stream = stream_alloc(CHANNELS, CHANNELS, clock()); }

	virtual void sound_stream_update(sound_stream &stream) override
	{
		const int n = stream.samples();
		for (int ch = 0; ch < CHANNELS; ch++)
			for (int i = 0; i < n; i++)
				stream.put(ch, i, stream.get(ch, i));
		if (!m_capture)
			return;
		if (m_pending.size() > size_t(CHANNELS) * 44100)   // nadie lee: no crecer sin limite
			m_pending.clear();
		const size_t base = m_pending.size();
		m_pending.resize(base + size_t(n) * CHANNELS);
		for (int i = 0; i < n; i++)
			for (int ch = 0; ch < CHANNELS; ch++)
			{
				const float v = std::clamp(stream.get(ch, i), -1.0f, 1.0f);
				m_pending[base + size_t(i) * CHANNELS + ch] = int16_t(v * 32767.0f);
			}
	}

private:
	sound_stream *m_stream = nullptr;
};

DEFINE_DEVICE_TYPE(MPC3000_AUDIO_TAP, mpc3000_audio_tap_device, "mpc3000_audio_tap", "MPC3000 audio tap (MPC3000 Studio)")

namespace {


static constexpr uint8_t BIT4 = (1 << 4);
static constexpr uint8_t BIT5 = (1 << 5);

class mpc3000_state : public driver_device
{
public:
	mpc3000_state(const machine_config &mconfig, device_type type, const char *tag)
		: driver_device(mconfig, type, tag)
		, m_maincpu(*this, "maincpu")
		, m_subcpu(*this, "subcpu")
		, m_lcdc(*this, "lcdc")
		, m_dsp(*this, "dsp")
		, m_tap(*this, "audiotap")
		, m_leds(*this, "led%u", 0U)
		, m_mdout(*this, "mdout")
		, m_mdout2(*this, "mdout%u", 2U)
		, m_fdc(*this, "fdc")
		, m_floppy(*this, "fdc:0")
		, m_sio(*this, "sio")
		, m_keys(*this, "Y%u", 0)
		, m_drums(*this, "PB%u", 0)
		, m_dataentry(*this, "DATAENTRY")
		, m_key_scan_row(0)
		, m_drum_scan_row(0)
		, m_variation_slider(0)
		, m_last_dial(0)
		, m_count_dial(0)
		, m_quadrature_phase(0)
	{ }

	void mpc3000(machine_config &config);

	void init_mpc3000();

	DECLARE_INPUT_CHANGED_MEMBER(variation_changed);

private:
	required_device<v53a_device> m_maincpu;
	required_device<upd7810_device> m_subcpu;
	required_device<hd61830_device> m_lcdc;
	required_device<l7a1045_sound_device> m_dsp;
	required_device<mpc3000_audio_tap_device> m_tap;
	output_finder<16> m_leds;
	required_device<midi_port_device> m_mdout;
	required_device_array<midi_port_device, 3> m_mdout2; // MIDI OUT 2-4
	required_device<upd72069_device> m_fdc;
	required_device<floppy_connector> m_floppy;
	required_device<te7774_device> m_sio;
	required_ioport_array<8> m_keys;
	required_ioport_array<4> m_drums;
	required_ioport m_dataentry;

	static void floppies(device_slot_interface &device);

	virtual void machine_start() override ATTR_COLD;
	virtual void machine_reset() override ATTR_COLD;

	void mpc3000_map(address_map &map) ATTR_COLD;
	void mpc3000_io_map(address_map &map) ATTR_COLD;
	void mpc3000_sub_map(address_map &map) ATTR_COLD;
	void dsp_map(address_map &map) ATTR_COLD;

	uint8_t dma_memr_cb(offs_t offset);
	void dma_memw_cb(offs_t offset, uint8_t data);
	uint16_t dma_mem16r_cb(offs_t offset);
	void dma_mem16w_cb(offs_t offset, uint16_t data);
	void mpc3000_palette(palette_device &palette) const;

	uint8_t fdc_hc365_r();

	uint8_t subcpu_pa_r();
	uint8_t subcpu_pb_r();
	uint8_t subcpu_pc_r();
	void subcpu_pb_w(uint8_t data);
	void subcpu_pc_w(uint8_t data);
	uint8_t an0_r();
	uint8_t an1_r();
	uint8_t an2_r();
	uint8_t an3_r();
	uint8_t an4_r();

	TIMER_DEVICE_CALLBACK_MEMBER(dial_timer_tick);

	// ---- mpc3000-mame: arranque desde MPC.SYS y panel HLE (sustituye la ROM IC602) ----
	TIMER_CALLBACK_MEMBER(boot_mpcsys);
	TIMER_CALLBACK_MEMBER(panel_bit_tick);
	TIMER_CALLBACK_MEMBER(panel_scan_tick);
	bool load_mpcsys();
	void panel_send(uint8_t status, uint8_t d1, uint8_t d2);
	emu_timer *m_boot_timer = nullptr;
	emu_timer *m_panel_bit_timer = nullptr;
	emu_timer *m_panel_scan_timer = nullptr;
	bool m_boot_from_mpcsys = false;
	bool m_panel_hle = false;
	std::deque<uint8_t> m_panel_tx;
	uint16_t m_panel_shift = 0;
	int m_panel_bits = 0;
	uint8_t m_panel_keys_prev[8]{};
	uint8_t m_panel_pads_prev[4]{};
	int m_panel_dial_prev = 0;
	int m_panel_slider_sent = -1;
	bool m_scsi_cancel_done = false;
	bool m_fast_boot = false;

	// puente con MPC3000 Studio
	uint32_t screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect);
	void bridge_open();
	void bridge_poll();
	void bridge_send(uint8_t type, const void *data, size_t len);
	osd_file::ptr m_bridge;
	TIMER_CALLBACK_MEMBER(midi_bit_tick);
	emu_timer *m_midi_bit_timer = nullptr;
	std::deque<uint8_t> m_midi_tx;
	// conversor A/D: canal 2 del DMA. El puerto C del 8255 'adcexp' elige canal (bit 4 izquierdo, bit 5 derecho) y lo arranca (bit 6)
	std::deque<int16_t> m_adc_in;
	uint8_t m_adc_mode = 0;
	bool m_adc_right = false, m_adc_primed = false;
	int16_t m_adc_hold[2] = {};
	emu_timer *m_adc_timer = nullptr;
	void adc_mode_w(uint8_t data);
	uint16_t adc_dma_r();
	int m_adc_due = 0;
	TIMER_CALLBACK_MEMBER(adc_tick) { m_adc_due = std::min(m_adc_due + 1, 4096); m_maincpu->dreq_w<2>(1); }
	std::vector<uint8_t> m_midi_sent[4];      // lo que el sistema saca por sus MIDI OUT
	uint8_t m_lcd_text[320] = {};
	template <int Ch> void sio_w(offs_t offset, uint8_t data);
	uint16_t m_midi_shift = 0;
	int m_midi_bits = 0;
	std::vector<uint8_t> m_bridge_in;
	uint8_t m_lcd_bits[240 * 64 / 8]{};
	bool m_lcd_dirty = true;
	int m_leds_sent = -1;
	uint32_t m_mpcsys_entry = 0;
	uint16_t m_mpcsys_ss = 0, m_mpcsys_sp = 0;

	uint8_t m_key_scan_row, m_drum_scan_row, m_variation_slider;
	int m_last_dial, m_count_dial, m_quadrature_phase;
};

void mpc3000_state::machine_start()
{
	m_boot_timer = timer_alloc(FUNC(mpc3000_state::boot_mpcsys), this);
	m_panel_bit_timer = timer_alloc(FUNC(mpc3000_state::panel_bit_tick), this);
	m_panel_scan_timer = timer_alloc(FUNC(mpc3000_state::panel_scan_tick), this);
	m_midi_bit_timer = timer_alloc(FUNC(mpc3000_state::midi_bit_tick), this);
	m_adc_timer = timer_alloc(FUNC(mpc3000_state::adc_tick), this);
	bridge_open();
	save_item(NAME(m_key_scan_row));
	save_item(NAME(m_drum_scan_row));
	save_item(NAME(m_variation_slider));
	save_item(NAME(m_last_dial));
	save_item(NAME(m_count_dial));
	save_item(NAME(m_quadrature_phase));
	save_item(NAME(m_panel_shift));
	save_item(NAME(m_panel_bits));
	save_item(NAME(m_midi_shift));
	save_item(NAME(m_midi_bits));
	save_item(NAME(m_adc_mode));
	save_item(NAME(m_adc_right));
	save_item(NAME(m_adc_due));
}

void mpc3000_state::machine_reset()
{
	// BIOS 4 ("mpcsys"): no hay EPROMs del sistema; se carga MPC.SYS como lo hace el cargador de la
	// maquina real (programa MZ reubicable en el segmento logico 0x7000) y se arranca ahi.
	m_boot_from_mpcsys = (system_bios() == 5);
	if (m_boot_from_mpcsys)
	{
		m_maincpu->set_input_line(INPUT_LINE_HALT, ASSERT_LINE);
		m_boot_timer->adjust(attotime::zero);
	}

	// Sin la ROM IC602 el uPD78C10 no tiene programa: se detiene y el panel lo emula panel_scan_tick,
	// que envia al TE7774 los mismos mensajes serie (31250 baudios) que manda el procesador del panel.
	const uint8_t *sub = memregion("subcpu")->base();
	m_panel_hle = std::all_of(sub, sub + 0x8000, [] (uint8_t b) { return b == 0x00 || b == 0xff; });
	logerror("panel: %s\n", m_panel_hle ? "emulado (sin ROM IC602)" : "ROM IC602 presente");
	m_panel_tx.clear();
	m_panel_bits = 0;
	m_panel_dial_prev = m_dataentry->read();
	m_panel_slider_sent = -1;
	m_scsi_cancel_done = false;
	for (int i = 0; i < 8; i++) m_panel_keys_prev[i] = 0xff;
	for (int i = 0; i < 4; i++) m_panel_pads_prev[i] = 0;
	if (m_panel_hle)
	{
		m_subcpu->set_input_line(INPUT_LINE_HALT, ASSERT_LINE);
		m_panel_bit_timer->adjust(attotime::from_hz(31250), 0, attotime::from_hz(31250));
		m_panel_scan_timer->adjust(attotime::from_msec(2), 0, attotime::from_msec(2));
	}
	else
	{
		m_panel_bit_timer->adjust(attotime::never);
		m_panel_scan_timer->adjust(attotime::never);
	}
}

bool mpc3000_state::load_mpcsys()
{
	memory_region *rgn = memregion("mpcsys");
	if (!rgn || rgn->bytes() < 0x40)
		return false;
	const uint8_t *d = rgn->base();
	auto w = [d] (unsigned o) { return uint16_t(d[o] | (d[o + 1] << 8)); };
	if (d[0] != 'M' || d[1] != 'Z')
	{
		logerror("mpcsys: no es un programa MZ\n");
		return false;
	}
	const unsigned cblp = w(2), cp = w(4), crlc = w(6), hdr = w(8) * 16, lfarlc = w(0x18);
	const unsigned total = cblp ? (cp - 1) * 512 + cblp : cp * 512;
	if (total > rgn->bytes() || hdr >= total)
		return false;
	const unsigned size = total - hdr;
	constexpr uint16_t LOAD_SEG = 0x7000;          // donde lo carga el cargador de la maquina
	constexpr offs_t RAM_BASE = 0x300000;          // 1 MiB de RAM del V53 = todo el espacio logico
	address_space &prog = m_maincpu->space(AS_PROGRAM);
	const offs_t dst = RAM_BASE + (LOAD_SEG << 4);
	for (unsigned i = 0; i < size; i++)
		prog.write_byte(dst + i, d[hdr + i]);
	for (unsigned r = 0; r < crlc; r++)
	{
		const unsigned off = w(lfarlc + r * 4), seg = w(lfarlc + r * 4 + 2);
		const offs_t a = dst + seg * 16 + off;
		const uint16_t v = uint16_t(prog.read_byte(a) | (prog.read_byte(a + 1) << 8)) + LOAD_SEG;
		prog.write_byte(a, v & 0xff);
		prog.write_byte(a + 1, v >> 8);
	}
	m_mpcsys_ss = w(0x0e) + LOAD_SEG;
	m_mpcsys_sp = w(0x10);
	m_mpcsys_entry = (uint32_t(uint16_t(w(0x16) + LOAD_SEG)) << 4) + w(0x14);
	logerror("mpcsys: %u bytes, %u reubicaciones, entrada %05x\n", size, crlc, m_mpcsys_entry);
	return true;
}

TIMER_CALLBACK_MEMBER(mpc3000_state::boot_mpcsys)
{
	if (!load_mpcsys())
	{
		popmessage("MPC.SYS no valido: pon roms/mpc3000/mpc.sys");
		return;
	}
	address_space &io = m_maincpu->space(AS_IO);
	// Paginas de 16 KiB del V53: espacio logico 0x00000-0xFFFFF -> RAM 0x300000-0x3FFFFF,
	// salvo 0xF4000 (donde el sistema lee la NVRAM) -> 0x500000.
	for (int pg = 0; pg < 64; pg++)
		io.write_word(0xff00 + pg * 2, (pg == 0x3d) ? (0x500000 >> 14) : ((0x300000 >> 14) + pg));
	// Perifericos internos del V53 donde los usa el sistema: DMA C000, ICU C010, SCU C020, TCU C030.
	io.write_byte(0xfffe, 0x01);   // SCTL: registros de 8 bits consecutivos, DMA en modo uPD71071
	io.write_byte(0xfffc, 0xc0);   // OPHA
	io.write_byte(0xfffb, 0x00);   // DULA
	io.write_byte(0xfffa, 0x10);   // IULA
	io.write_byte(0xfff8, 0x20);   // SULA
	io.write_byte(0xfff9, 0x30);   // TULA
	io.write_byte(0xfffd, 0x0f);   // OPSEL: DMA, ICU, TCU y SCU activos
	m_maincpu->set_state_int(NEC_XA, 1);
	m_maincpu->set_state_int(NEC_SS, m_mpcsys_ss);
	m_maincpu->set_state_int(NEC_SP, m_mpcsys_sp);
	m_maincpu->set_state_int(STATE_GENPC, m_mpcsys_entry);
	m_maincpu->set_input_line(INPUT_LINE_HALT, CLEAR_LINE);
}

void mpc3000_state::panel_send(uint8_t status, uint8_t d1, uint8_t d2)
{
	if (m_panel_tx.size() > 3000)
		return;
	m_panel_tx.push_back(status);
	m_panel_tx.push_back(d1);
	m_panel_tx.push_back(d2);
}

// 1 start, 8 datos (LSB primero), 1 stop: la linea TxD del 78C10 va a RxD3/RxD4 del TE7774
TIMER_CALLBACK_MEMBER(mpc3000_state::panel_bit_tick)
{
	if (!m_panel_bits && !m_panel_tx.empty())
	{
		m_panel_shift = uint16_t(m_panel_tx.front()) << 1 | 0x200;
		m_panel_tx.pop_front();
		m_panel_bits = 10;
	}
	int bit = 1;
	if (m_panel_bits)
	{
		bit = m_panel_shift & 1;
		m_panel_shift >>= 1;
		m_panel_bits--;
	}
	m_sio->rx_w<2>(bit);
	m_sio->rx_w<3>(bit);
}

// Codigos de boton que espera el sistema (90 kk vv, kk = 0x40..0x79), por fila Y0-Y7 y bit.
// Comprobados uno a uno con el sistema 3.11 real en pantalla (ver docs/PANEL.md).
static const uint8_t s_panel_codes[8][8] = {
	// b0    b1    b2    b3    b4    b5    b6    b7
	{ 0x5c, 0x40, 0x43, 0x44, 0x45, 0x4e, 0x51, 0x50 }, // Y0 PAD BANK, FULL LEVEL, 7, 8, 9, DISK, PROGRAM/SOUNDS, MIXER/EFFECTS
	{ 0x41, 0x79, 0x4b, 0x4c, 0x4d, 0x5a, 0x52, 0x5b }, // Y1 16 LEVELS, ASSIGN, 4, 5, 6, MIDI, SONG, OTHER
	{ 0x42, 0x00, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59 }, // Y2 AFTER, -, 1, 2, 3, SEQ EDIT, STEP EDIT, EDIT LOOP
	{ 0x46, 0x47, 0x5e, 0x5d, 0x5f, 0x4f, 0x63, 0x64 }, // Y3 SOFT 1, SOFT 2, 0, ., ENTER, TEMPO/SYNC, TRANSPOSE, SIMUL SEQ
	{ 0x48, 0x49, 0x00, 0x6f, 0x70, 0x61, 0x69, 0x60 }, // Y4 SOFT 3, SOFT 4, -, <<, <, AUTO PUNCH, COUNT IN, WAIT FOR
	{ 0x00, 0x00, 0x6e, 0x65, 0x6a, 0x62, 0x6b, 0x6c }, // Y5 -, -, -, +, LEFT, UP, DOWN, RIGHT
	{ 0x00, 0x00, 0x00, 0x66, 0x67, 0x68, 0x6d, 0x4a }, // Y6 -, -, -, ERASE, TIMING CORRECT, TAP TEMPO, MAIN SCREEN, HELP
	{ 0x76, 0x77, 0x78, 0x74, 0x75, 0x71, 0x72, 0x73 }, // Y7 STOP, PLAY, PLAY START, REC, OVER DUB, LOCATE, >, >>
};

TIMER_CALLBACK_MEMBER(mpc3000_state::panel_scan_tick)
{
	bridge_poll();
	// botones
	for (int row = 0; row < 8; row++)
	{
		const uint8_t now = m_keys[row]->read();
		const uint8_t chg = now ^ m_panel_keys_prev[row];
		for (int b = 0; b < 8 && chg; b++)
			if (BIT(chg, b) && s_panel_codes[row][b])
				panel_send(0x90, s_panel_codes[row][b], BIT(now, b) ? 0x00 : 0x7f);  // activo en bajo
		m_panel_keys_prev[row] = now;
	}
	// pads: PB2,PB1,PB0,PB3 = columnas 1-4; bits 4-7 = filas de abajo arriba. El sistema traduce el
	// numero de pad del panel con la tabla 0c 0d 0e 0f 08 09 0a 0b 04 05 06 07 00 01 02 03.
	static const uint8_t col_of_port[4] = { 2, 1, 0, 3 };
	for (int port = 0; port < 4; port++)
	{
		const uint8_t now = m_drums[port]->read() & 0xf0;
		const uint8_t chg = now ^ m_panel_pads_prev[port];
		for (int b = 4; b < 8; b++)
			if (BIT(chg, b))
			{
				const int logical = (b - 4) * 4 + col_of_port[port];       // 0 = abajo a la izquierda
				const int panelpad = (3 - (logical >> 2)) * 4 + (logical & 3);
				panel_send(0x90, panelpad, BIT(now, b) ? 0x7f : 0x00);
			}
		m_panel_pads_prev[port] = now;
	}
	// rueda Data Entry: E0 00 00 = +1, E0 7F 7F = -1
	const int dial = m_dataentry->read();
	int diff = dial - m_panel_dial_prev;
	if (diff > 0x80) diff -= 0x100;
	if (diff < -0x80) diff += 0x100;
	m_panel_dial_prev = dial;
	for (; diff > 0; diff--) panel_send(0xe0, 0x00, 0x00);
	for (; diff < 0; diff++) panel_send(0xe0, 0x7f, 0x7f);
	// slider Note Variation (7 bits)
	const int slider = m_variation_slider >> 1;
	if (slider != m_panel_slider_sent)
	{
		panel_send(0xb0, 0x00, slider);
		m_panel_slider_sent = slider;
	}

	// Arranque rapido: sin discos SCSI conectados, el sistema se queda ~30 s en
	// "Searching SCSI for hard disk... <Cancel>" esperando a que gire un disco que no existe.
	// Se pulsa <Cancel> (SOFT KEY 4) una vez, como haria uno en la maquina.
	if (!m_scsi_cancel_done)
	{
		static const char probe[] = "SCSI for hard disk";
		bool match = true;
		for (int i = 0; probe[i] && match; i++)
			match = m_lcdc->space().read_byte(280 + 10 + i) == uint8_t(probe[i]);
		if (match)
		{
			m_scsi_cancel_done = true;
			bool any_scsi = false;
			for (int id = 0; id < 7; id++)
				if (auto *c = subdevice<nscsi_connector>(util::string_format("scsi:%d", id)); c && c->get_card_device())
					any_scsi = true;
			if (!any_scsi)
			{
				logerror("arranque: sin discos SCSI, se cancela la busqueda\n");
				panel_send(0x90, 0x49, 0x7f);
				panel_send(0x90, 0x49, 0x00);
			}
		}
		else if (machine().time() > attotime::from_seconds(120))
			m_scsi_cancel_done = true;
	}

	// Con el plugin, el arranque va a toda velocidad hasta que aparece la pantalla principal.
	if (m_fast_boot)
	{
		if (machine().video().throttled())
			machine().video().set_throttled(false);   // se hace aqui: al arrancar, MAME aplica la opcion -throttle despues de machine_start
		static const char probe[] = "Play/Record";
		bool match = true;
		for (int i = 0; probe[i] && match; i++)
			match = m_lcdc->space().read_byte(14 + i) == uint8_t(probe[i]);
		if (match || machine().time() > attotime::from_seconds(60))
		{
			m_fast_boot = false;
			machine().video().set_throttled(true);
			m_tap->m_pending.clear();   // lo del arranque no se oye
			osd_printf_info("MPC3000 Studio: sistema listo en %.1f s de maquina\n", machine().time().as_double());
		}
	}
}

//-------------------------------------------------
//  puente con MPC3000 Studio
//-------------------------------------------------

void mpc3000_state::bridge_open()
{
	const char *port = std::getenv("MPC3000_BRIDGE");
	if (!port || !*port)
		return;
	uint64_t size;
	std::error_condition err = osd_file::open(std::string("socket.127.0.0.1:") + port, OPEN_FLAG_READ | OPEN_FLAG_WRITE, m_bridge, size);
	if (err || !m_bridge)
	{
		osd_printf_error("MPC3000 Studio: no se pudo conectar al puerto %s\n", port);
		m_bridge.reset();
		return;
	}
	m_tap->m_capture = true;
	m_midi_bit_timer->adjust(attotime::from_hz(31250), 0, attotime::from_hz(31250));
	m_fast_boot = true;
	const uint32_t rate = 44100;
	const uint8_t hello[6] = { 1, uint8_t(rate), uint8_t(rate >> 8), uint8_t(rate >> 16), uint8_t(rate >> 24), uint8_t(mpc3000_audio_tap_device::CHANNELS) };
	bridge_send('H', hello, sizeof(hello));
	osd_printf_info("MPC3000 Studio: conectado al puerto %s\n", port);
}

void mpc3000_state::bridge_send(uint8_t type, const void *data, size_t len)
{
	if (!m_bridge)
		return;
	const uint8_t *p = static_cast<const uint8_t *>(data);
	while (true)
	{
		const size_t chunk = std::min<size_t>(len, 0xffff);
		const uint8_t hdr[3] = { type, uint8_t(chunk), uint8_t(chunk >> 8) };
		for (auto [buf, n] : { std::pair<const uint8_t *, size_t>(hdr, 3), std::pair<const uint8_t *, size_t>(p, chunk) })
			while (n)
			{
				uint32_t actual = 0;
				if (m_bridge->write(buf, 0, uint32_t(n), actual) || !actual)
				{
					m_bridge.reset();   // el plugin se fue
					machine().schedule_exit();
					return;
				}
				buf += actual;
				n -= actual;
			}
		p += chunk;
		len -= chunk;
		if (!len)
			return;
	}
}

void mpc3000_state::bridge_poll()
{
	if (!m_bridge)
		return;

	// entrada: bytes del panel
	uint8_t buf[4096];
	for (int guard = 0; guard < 16; guard++)
	{
		uint32_t actual = 0;
		const std::error_condition err = m_bridge->read(buf, 0, sizeof(buf), actual);
		if (err)
			break;   // sin datos (operation_would_block) u otro error temporal
		if (!actual)
		{
			m_bridge.reset();   // conexion cerrada: el plugin se cerro
			machine().schedule_exit();
			return;
		}
		m_bridge_in.insert(m_bridge_in.end(), buf, buf + actual);
	}
	size_t pos = 0;
	while (m_bridge_in.size() - pos >= 3)
	{
		const size_t len = m_bridge_in[pos + 1] | (m_bridge_in[pos + 2] << 8);
		if (m_bridge_in.size() - pos < 3 + len)
			break;
		const uint8_t type = m_bridge_in[pos];
		const uint8_t *d = &m_bridge_in[pos + 3];
		if (type == 'P' && m_panel_hle)
			m_panel_tx.insert(m_panel_tx.end(), d, d + len);
		else if (type == 'M')
		{
			if (m_midi_tx.size() < 8192)
				m_midi_tx.insert(m_midi_tx.end(), d, d + len);
		}
		else if (type == 'I')
		{
			for (size_t i = 0; i + 1 < len; i += 2)
				m_adc_in.push_back(int16_t(d[i] | (d[i + 1] << 8)));
			while (m_adc_in.size() > 2 * 4410)      // mas de 100 ms: sobra
				m_adc_in.pop_front(), m_adc_in.pop_front();
		}
		else if (type == 'S' || type == 'R')
		{
			std::string name(reinterpret_cast<const char *>(d), len);
			if (type == 'S')
				machine().schedule_save(std::move(name));
			else
				machine().schedule_load(std::move(name));
		}
		else if (type == 'K' && len >= 4 + 512)      // sectores del disco SCSI: el sector y sus datos (el emulador tiene el archivo abierto para el solo)
		{
			const uint32_t lba = d[0] | (d[1] << 8) | (d[2] << 16) | (uint32_t(d[3]) << 24);
			for (harddisk_image_device &hd : device_type_enumerator<harddisk_image_device>(*this))
				if (hd.exists())
				{
					for (size_t i = 0; 4 + (i + 1) * 512 <= len; ++i)
						hd.write(lba + i, d + 4 + i * 512);
					break;
				}
		}
		else if (type == 'Q')
			machine().schedule_exit();
		pos += 3 + len;
	}
	m_bridge_in.erase(m_bridge_in.begin(), m_bridge_in.begin() + pos);

	// salida: audio, LEDs y pantalla
	if (!m_tap->m_pending.empty())
	{
		bridge_send('A', m_tap->m_pending.data(), m_tap->m_pending.size() * sizeof(int16_t));
		m_tap->m_pending.clear();
	}
	int leds = 0;
	for (int i = 0; i < 16; i++)
		if (m_leds[i])
			leds |= 1 << i;
	if (leds != m_leds_sent)
	{
		const uint8_t l[2] = { uint8_t(leds), uint8_t(leds >> 8) };
		bridge_send('E', l, 2);
		m_leds_sent = leds;
	}
	for (int ch = 0; ch < 4; ch++)
		if (!m_midi_sent[ch].empty())
		{
			std::vector<uint8_t> m{ uint8_t(ch) };
			m.insert(m.end(), m_midi_sent[ch].begin(), m_midi_sent[ch].end());
			m_midi_sent[ch].clear();
			bridge_send('O', m.data(), m.size());
		}
	if (m_lcd_dirty)
	{
		uint8_t text[sizeof(m_lcd_text)];
		for (int i = 0; i < int(sizeof(text)); i++)
			text[i] = m_lcdc->space().read_byte(i);
		if (memcmp(text, m_lcd_text, sizeof(text)))
		{
			memcpy(m_lcd_text, text, sizeof(text));
			bridge_send('T', text, sizeof(text));
		}
		bridge_send('L', m_lcd_bits, sizeof(m_lcd_bits));
		m_lcd_dirty = false;
	}
}

TIMER_CALLBACK_MEMBER(mpc3000_state::midi_bit_tick)
{
	// MIDI IN 1 desde el plugin: 31250 baudios, 8N1, igual que el cable MIDI
	if (!m_midi_bits && !m_midi_tx.empty())
	{
		m_midi_shift = uint16_t(m_midi_tx.front()) << 1 | 0x200;
		m_midi_tx.pop_front();
		m_midi_bits = 10;
	}
	if (m_midi_bits)
	{
		m_sio->rx_w<0>(m_midi_shift & 1);
		m_midi_shift >>= 1;
		m_midi_bits--;
	}
}

uint32_t mpc3000_state::screen_update(screen_device &screen, bitmap_ind16 &bitmap, const rectangle &cliprect)
{
	const uint32_t r = m_lcdc->screen_update(screen, bitmap, cliprect);
	if (m_bridge)
	{
		uint8_t bits[sizeof(m_lcd_bits)]{};
		for (int y = cliprect.min_y; y <= std::min(cliprect.max_y, 63); y++)
			for (int x = cliprect.min_x; x <= std::min(cliprect.max_x, 239); x++)
				if (bitmap.pix(y, x))
					bits[(y * 240 + x) >> 3] |= 0x80 >> (x & 7);
		// solo la parte que se acaba de dibujar
		for (int y = cliprect.min_y; y <= std::min(cliprect.max_y, 63); y++)
		{
			uint8_t *dst = &m_lcd_bits[y * 30];
			const uint8_t *src = &bits[y * 30];
			if (memcmp(dst, src, 30))
			{
				memcpy(dst, src, 30);
				m_lcd_dirty = true;
			}
		}
	}
	return r;
}

// conversor A/D de la entrada de sampleo: entrega una palabra por muestra (dos, L y R, en estereo) por el canal 2 del DMA
void mpc3000_state::adc_mode_w(uint8_t data)
{
	if (data == m_adc_mode)
		return;
	m_adc_mode = data;
	m_adc_right = false;
	m_adc_due = 0;
	const int channels = BIT(data, 4) + BIT(data, 5);
	if (BIT(data, 6) && channels)
	{
		const attotime period = attotime::from_ticks(768 / channels, 33.8688_MHz_XTAL);
		m_adc_timer->adjust(period, 0, period);
	}
	else
	{
		m_adc_timer->adjust(attotime::never);
		m_maincpu->dreq_w<2>(0);
	}
}

uint16_t mpc3000_state::adc_dma_r()
{
	m_maincpu->dreq_w<2>(0);
	if (m_adc_due > 0 && --m_adc_due > 0)
		m_maincpu->dreq_w<2>(1);
	const bool stereo = BIT(m_adc_mode, 4) && BIT(m_adc_mode, 5);
	if (!stereo || !m_adc_right)
	{
		// el sonido llega del plugin a trozos: 40 ms de colchon antes de empezar
		if (!m_adc_primed && m_adc_in.size() >= 2 * 1764)
			m_adc_primed = true;
		if (m_adc_primed && m_adc_in.size() >= 2)
		{
			m_adc_hold[0] = m_adc_in[0];
			m_adc_hold[1] = m_adc_in[1];
			m_adc_in.pop_front();
			m_adc_in.pop_front();
		}
		else
		{
			m_adc_hold[0] = m_adc_hold[1] = 0;
			m_adc_primed = false;
		}
	}
	const int ch = stereo ? int(m_adc_right) : BIT(m_adc_mode, 5);
	m_adc_right = !m_adc_right;
	return uint16_t(m_adc_hold[ch]);
}

// los bytes que el sistema escribe en cada canal del TE7774 salen por su MIDI OUT; se copian para el plugin
template <int Ch> void mpc3000_state::sio_w(offs_t offset, uint8_t data)
{
	if (offset == 0 && m_bridge && m_midi_sent[Ch].size() < 8192)
		m_midi_sent[Ch].push_back(data);
	m_sio->write_cs<Ch>(offset, data);
}

void mpc3000_state::mpc3000_map(address_map &map)
{
	map(0x000000, 0x07ffff).mirror(0x80000).rom().region("maincpu", 0);
	map(0x300000, 0x3fffff).ram();  // 2x HM658512 (512Kx8)
	map(0x500000, 0x500fff).ram().share("nvram");
}

void mpc3000_state::mpc3000_io_map(address_map &map)
{
	map(0x0000, 0x0000).w("loledlatch", FUNC(hc259_device::write_nibble_d3));
	map(0x0020, 0x0020).w("hiledlatch", FUNC(hc259_device::write_nibble_d3));
	map(0x0060, 0x006f).m(m_dsp, FUNC(l7a1045_sound_device::map));
	map(0x0080, 0x0087).rw("dioexp", FUNC(i8255_device::read), FUNC(i8255_device::write)).umask16(0x00ff);
	map(0x00a0, 0x00bf).m("spc", FUNC(mb89352_device::map)).umask16(0x00ff);
	map(0x00c0, 0x00c7).r(m_sio, FUNC(te7774_device::read_cs<0>)).umask16(0x00ff);
	map(0x00c0, 0x00c7).w(FUNC(mpc3000_state::sio_w<0>)).umask16(0x00ff);
	map(0x00c8, 0x00cf).r(m_sio, FUNC(te7774_device::read_cs<1>)).umask16(0x00ff);
	map(0x00c8, 0x00cf).w(FUNC(mpc3000_state::sio_w<1>)).umask16(0x00ff);
	map(0x00d0, 0x00d7).r(m_sio, FUNC(te7774_device::read_cs<2>)).umask16(0x00ff);
	map(0x00d0, 0x00d7).w(FUNC(mpc3000_state::sio_w<2>)).umask16(0x00ff);
	map(0x00d8, 0x00df).r(m_sio, FUNC(te7774_device::read_cs<3>)).umask16(0x00ff);
	map(0x00d8, 0x00df).w(FUNC(mpc3000_state::sio_w<3>)).umask16(0x00ff);
	map(0x00e0, 0x00e0).rw(m_lcdc, FUNC(hd61830_device::data_r), FUNC(hd61830_device::data_w)).umask16(0x00ff);
	map(0x00e2, 0x00e2).rw(m_lcdc, FUNC(hd61830_device::status_r), FUNC(hd61830_device::control_w)).umask16(0x00ff);
	map(0x00e8, 0x00eb).m(m_fdc, FUNC(upd72069_device::map)).umask16(0x00ff);
	map(0x00e8, 0x00eb).r(FUNC(mpc3000_state::fdc_hc365_r)).umask16(0xff00);
	map(0x00f0, 0x00f7).rw("synctmr", FUNC(pit8254_device::read), FUNC(pit8254_device::write)).umask16(0x00ff);
	map(0x00f8, 0x00ff).rw("adcexp", FUNC(i8255_device::read), FUNC(i8255_device::write)).umask16(0x00ff);
}

void mpc3000_state::dsp_map(address_map &map)
{
	map(0x0000'0000, 0x01ff'ffff).ram();
}

// bit 0 = ED   1 if disk was not ejected prior to last check,
// bit 1 = /EDD (enhanced density if 0, DD/HD if 1?)
// bit 2 = /HDD (high density if 0, double density if 1)
// bits 3 & 4 = footswitches
uint8_t mpc3000_state::fdc_hc365_r()
{
	const auto imagedev = m_floppy->get_device();
	return (imagedev->floppy_is_hd() ? 0x04 : 0x00) | imagedev->dskchg_r();
}

uint16_t mpc3000_state::dma_mem16r_cb(offs_t offset)
{
	return m_maincpu->space(AS_PROGRAM).read_word(offset << 1);
}

void mpc3000_state::dma_mem16w_cb(offs_t offset, uint16_t data)
{
	m_maincpu->space(AS_PROGRAM).write_word(offset << 1, data);
}

uint8_t mpc3000_state::dma_memr_cb(offs_t offset)
{
	return m_maincpu->space(AS_PROGRAM).read_byte(offset);
}

void mpc3000_state::dma_memw_cb(offs_t offset, uint8_t data)
{
	m_maincpu->space(AS_PROGRAM).write_byte(offset, data);
}

void mpc3000_state::mpc3000_sub_map(address_map &map)
{
	map(0x0000, 0x7fff).rom().region("subcpu", 0);
}

void mpc3000_state::mpc3000_palette(palette_device &palette) const
{
	palette.set_pen_color(0, rgb_t(64, 140, 250));
	palette.set_pen_color(1, rgb_t(230, 240, 250));
}

uint8_t mpc3000_state::subcpu_pa_r()
{
	return m_keys[7 - m_key_scan_row]->read();
}

uint8_t mpc3000_state::subcpu_pb_r()
{
	unsigned hit = 0;
	for (unsigned i = 0; 4 > i; ++i)
	{
		if (!BIT(m_drum_scan_row, 3 - i))
			hit |= m_drums[i]->read();
	}
	return hit;
}

uint8_t mpc3000_state::subcpu_pc_r()
{
	uint8_t rv = 0;

	if (m_count_dial)
	{
		const bool negative = (m_count_dial < 0);

		// MPC2000 schematics have a diagram that indicates that a single positive click of the data entry dial
		// will cause a rising edge on PC4, then a rising edge on PC5, then a falling edge on PC4, and then a falling
		// edge on PC5.  We assume the negative direction swaps which bit rises first as per traditional quadrature.
		// Experimentation shows that the uPD7810 wants the pulse trains to change at most every second read of this
		// port, hence the doubling up of the phases.
		switch (m_quadrature_phase >> 1)
		{
			case 0:
				rv = negative ? BIT5 : BIT4;
				break;

			case 1:
				rv = BIT4 | BIT5;
				break;

			case 2:
				rv = negative ? BIT4 : BIT5;
				break;

			case 3:
				rv = 0;
				break;
		}
		if (!machine().side_effects_disabled())
		{
			m_quadrature_phase++;
			m_quadrature_phase &= 7;

			// generate a complete 4-part pulse train for each single change in the position
			if (m_quadrature_phase == 0)
			{
				if (m_count_dial < 0)
				{
					m_count_dial++;
				}
				else
				{
					m_count_dial--;
				}
			}
		}
	}

	return rv;
}

TIMER_DEVICE_CALLBACK_MEMBER(mpc3000_state::dial_timer_tick)
{
	const int new_dial = m_dataentry->read();

	if (new_dial != m_last_dial)
	{
		int diff = new_dial - m_last_dial;
		if (diff > 0x80)
		{
			diff = 0x100 - diff;
		}
		if (diff < -0x80)
		{
			diff = -0x100 - diff;
		}

		m_count_dial += diff;
		m_last_dial = new_dial;
	}
}

// drum pad row select, active low
void mpc3000_state::subcpu_pb_w(uint8_t data)
{
	m_drum_scan_row = data;
}

uint8_t mpc3000_state::an0_r()
{
	return 0xff;
}

uint8_t mpc3000_state::an1_r()
{
	return 0xff;
}

uint8_t mpc3000_state::an2_r()
{
	return 0xff;
}

uint8_t mpc3000_state::an3_r()
{
	return 0xff;
}

uint8_t mpc3000_state::an4_r()
{
	return m_variation_slider;
}

INPUT_CHANGED_MEMBER(mpc3000_state::variation_changed)
{
	// mpc3000-mame: follow the slider on every move (upstream only latched it when leaving 0)
	// and scale the 0-100 adjuster to the 8-bit ADC range of the uPD78C10.
	m_variation_slider = uint8_t(std::min<int>(255, (int(newval) * 255 + 50) / 100));
}

// main buttons row select (PC1-PC3)
void mpc3000_state::subcpu_pc_w(uint8_t data)
{
	m_key_scan_row = ((data ^ 0xff) >> 1) & 7;
}

void mpc3000_state::floppies(device_slot_interface &device)
{
	device.option_add("35hd", FLOPPY_35_HD); // Akai shipped a Teac FD-235HF-3300 with these
}

static void add_formats(format_registration &fr)
{
	fr.add(FLOPPY_DFI_FORMAT);
	fr.add(FLOPPY_MFM_FORMAT);
	fr.add(FLOPPY_TD0_FORMAT);
	fr.add(FLOPPY_IMD_FORMAT);
	fr.add(FLOPPY_DSK_FORMAT);
	fr.add(FLOPPY_PC_FORMAT);
	fr.add(FLOPPY_IPF_FORMAT);
	fr.add(FLOPPY_HFE_FORMAT);
}

void mpc3000_state::mpc3000(machine_config &config)
{
	V53A(config, m_maincpu, 32_MHz_XTAL);
	m_maincpu->set_addrmap(AS_PROGRAM, &mpc3000_state::mpc3000_map);
	m_maincpu->set_addrmap(AS_IO, &mpc3000_state::mpc3000_io_map);
	m_maincpu->out_hreq_cb().set(m_maincpu, FUNC(v53a_device::hack_w));
	m_maincpu->in_memr_cb().set(FUNC(mpc3000_state::dma_memr_cb));
	m_maincpu->out_memw_cb().set(FUNC(mpc3000_state::dma_memw_cb));
	m_maincpu->in_mem16r_cb().set(FUNC(mpc3000_state::dma_mem16r_cb));
	m_maincpu->out_mem16w_cb().set(FUNC(mpc3000_state::dma_mem16w_cb));
	m_maincpu->out_eop_cb().set("tc", FUNC(input_merger_device::in_w<0>));
	m_maincpu->in_ior_cb<0>().set("spc", FUNC(mb89352_device::dma_r));
	m_maincpu->out_iow_cb<0>().set("spc", FUNC(mb89352_device::dma_w));
	m_maincpu->in_ior_cb<1>().set(m_fdc, FUNC(upd72069_device::dma_r));
	m_maincpu->out_iow_cb<1>().set(m_fdc, FUNC(upd72069_device::dma_w));
	m_maincpu->in_io16r_cb<3>().set(m_dsp, FUNC(l7a1045_sound_device::dma_r16_cb));
	m_maincpu->out_io16w_cb<3>().set(m_dsp, FUNC(l7a1045_sound_device::dma_w16_cb));
	// mpc3000-mame: DAWCK = reloj de palabra del DSP, 33.8688 MHz / 768 = 44,1 kHz. El sistema solo lo usa en el
	// temporizador 2, para retardos (44 cuentas = 1 ms). El secuenciador va con el temporizador 1 a 2 MHz internos.
	m_maincpu->set_tclk(33.8688_MHz_XTAL / 768);
	m_maincpu->tout_handler<0>().set_inputline(m_maincpu, INPUT_LINE_IRQ0);
	m_maincpu->tout_handler<1>().set_inputline(m_maincpu, INPUT_LINE_IRQ1);
	m_maincpu->tout_handler<2>().set_inputline(m_maincpu, INPUT_LINE_IRQ2);

	constexpr XTAL V53_CLKOUT = 32_MHz_XTAL / 2;
	constexpr XTAL V53_PCLKOUT = 32_MHz_XTAL / 4;

	// HC02 gates
	INPUT_MERGER_ANY_HIGH(config, "intp3").output_handler().set_inputline(m_maincpu, INPUT_LINE_IRQ3);
	INPUT_MERGER_ALL_HIGH(config, "tc").output_handler().set(m_fdc, FUNC(upd72069_device::tc_line_w));

	hc259_device &loledlatch(HC259(config, "loledlatch"));
	loledlatch.q_out_cb<0>().set_output("led0").invert(); // Edit Loop
	loledlatch.q_out_cb<1>().set_output("led1").invert(); // Simul Seq
	loledlatch.q_out_cb<2>().set_output("led2").invert(); // Transpose
	loledlatch.q_out_cb<3>().set_output("led3").invert(); // Wait For
	loledlatch.q_out_cb<4>().set_output("led4").invert(); // Count In
	loledlatch.q_out_cb<5>().set_output("led5").invert(); // Auto Punch
	loledlatch.q_out_cb<6>().set_output("led6").invert(); // Rec
	loledlatch.q_out_cb<7>().set_output("led7").invert(); // Over Dub

	hc259_device &hiledlatch(HC259(config, "hiledlatch"));
	hiledlatch.q_out_cb<0>().set_output("led8").invert(); // Play
	hiledlatch.q_out_cb<1>().set_output("led9").invert(); // Bank A
	hiledlatch.q_out_cb<2>().set_output("led10").invert(); // Bank B
	hiledlatch.q_out_cb<3>().set_output("led11").invert(); // Bank C
	hiledlatch.q_out_cb<4>().set_output("led12").invert(); // Bank D
	hiledlatch.q_out_cb<5>().set_output("led13").invert(); // Full Level
	hiledlatch.q_out_cb<6>().set_output("led14").invert(); // 16 Levels
	hiledlatch.q_out_cb<7>().set_output("led15").invert(); // After

	UPD78C10(config, m_subcpu, 12_MHz_XTAL);
	m_subcpu->set_addrmap(AS_PROGRAM, &mpc3000_state::mpc3000_sub_map);
	m_subcpu->txd_func().set(m_sio, FUNC(te7774_device::rx_w<2>));      // 7810 TxD is wire-ORed to channels 2 & 3 RxD
	m_subcpu->txd_func().append(m_sio, FUNC(te7774_device::rx_w<3>));
	m_subcpu->pa_in_cb().set(FUNC(mpc3000_state::subcpu_pa_r));
	m_subcpu->pb_in_cb().set(FUNC(mpc3000_state::subcpu_pb_r));
	m_subcpu->pb_out_cb().set(FUNC(mpc3000_state::subcpu_pb_w));
	m_subcpu->pc_in_cb().set(FUNC(mpc3000_state::subcpu_pc_r));
	m_subcpu->pc_out_cb().set(FUNC(mpc3000_state::subcpu_pc_w));
	m_subcpu->an0_func().set(FUNC(mpc3000_state::an0_r));
	m_subcpu->an1_func().set(FUNC(mpc3000_state::an1_r));
	m_subcpu->an2_func().set(FUNC(mpc3000_state::an2_r));
	m_subcpu->an3_func().set(FUNC(mpc3000_state::an3_r));
	m_subcpu->an4_func().set(FUNC(mpc3000_state::an4_r)); // mpc3000-mame: slider is AN4 (upstream wired it over AN3)

	screen_device &screen(SCREEN(config, "screen").set_lcd());
	screen.set_refresh_hz(80);
	screen.set_screen_update(FUNC(mpc3000_state::screen_update)); // mpc3000-mame: pasa por el puente
	screen.set_size(240, 64);   //6x20, 8x8
	screen.set_visarea(0, 240-1, 0, 64-1);
	screen.set_palette("palette");

	PALETTE(config, "palette", FUNC(mpc3000_state::mpc3000_palette), 2);

	NVRAM(config, "nvram");     // LC3517 2048x8 SRAM with battery backup

	UPD72069(config, m_fdc, V53_CLKOUT); // TODO: upd72069 supports motor control
	m_fdc->intrq_wr_callback().set("intp3", FUNC(input_merger_device::in_w<0>));
	m_fdc->drq_wr_callback().set(m_maincpu, FUNC(v53a_device::dreq_w<1>));

	FLOPPY_CONNECTOR(config, m_floppy, mpc3000_state::floppies, "35hd", add_formats).enable_sound(true);

	pit8254_device &pit(PIT8254(config, "synctmr")); // MB89254
	pit.set_clk<0>(V53_PCLKOUT);
	pit.set_clk<1>(V53_PCLKOUT);
	pit.set_clk<2>(V53_PCLKOUT);

	i8255_device &adcexp(I8255(config, "adcexp")); // MB89255B
	adcexp.out_pc_callback().set(FUNC(mpc3000_state::adc_mode_w));
	m_maincpu->in_io16r_cb<2>().set(FUNC(mpc3000_state::adc_dma_r));
	I8255(config, "dioexp"); // MB89255B

	HD61830(config, m_lcdc, 4.9152_MHz_XTAL / 2 / 2); // LC7981

	// HC4072 gates
	INPUT_MERGER_ANY_HIGH(config, "intp4").output_handler().set_inputline(m_maincpu, INPUT_LINE_IRQ4);
	INPUT_MERGER_ANY_HIGH(config, "intp5").output_handler().set_inputline(m_maincpu, INPUT_LINE_IRQ5);

	TE7774(config, m_sio, V53_PCLKOUT);
	m_sio->txd_handler<0>().set(m_mdout, FUNC(midi_port_device::write_txd));
	// mpc3000-mame: MIDI OUT 2-4 (TXD2-4 of the TE7774, see header comment)
	m_sio->txd_handler<1>().set(m_mdout2[0], FUNC(midi_port_device::write_txd));
	m_sio->txd_handler<2>().set(m_mdout2[1], FUNC(midi_port_device::write_txd));
	m_sio->txd_handler<3>().set(m_mdout2[2], FUNC(midi_port_device::write_txd));
	m_sio->rxrdy_handler<0>().set("intp5", FUNC(input_merger_device::in_w<0>));
	m_sio->rxrdy_handler<1>().set("intp5", FUNC(input_merger_device::in_w<1>));
	m_sio->rxrdy_handler<2>().set("intp5", FUNC(input_merger_device::in_w<2>));
	m_sio->rxrdy_handler<3>().set_inputline(m_maincpu, INPUT_LINE_IRQ7);
	m_sio->txrdy_handler<0>().set("intp4", FUNC(input_merger_device::in_w<0>));
	m_sio->txrdy_handler<1>().set("intp4", FUNC(input_merger_device::in_w<1>));
	m_sio->txrdy_handler<2>().set("intp4", FUNC(input_merger_device::in_w<2>));
	m_sio->txrdy_handler<3>().set("intp4", FUNC(input_merger_device::in_w<3>));

	auto &mdin(MIDI_PORT(config, "mdin"));
	midiin_slot(mdin);
	mdin.rxd_handler().set(m_sio, FUNC(te7774_device::rx_w<0>));

	// mpc3000-mame: MIDI IN 2 is RXD2 of the TE7774
	auto &mdin2(MIDI_PORT(config, "mdin2"));
	midiin_slot(mdin2);
	mdin2.rxd_handler().set(m_sio, FUNC(te7774_device::rx_w<1>));

	midiout_slot(MIDI_PORT(config, "mdout"));
	midiout_slot(MIDI_PORT(config, "mdout2"));
	midiout_slot(MIDI_PORT(config, "mdout3"));
	midiout_slot(MIDI_PORT(config, "mdout4"));

	auto &scsi(NSCSI_BUS(config, "scsi"));
	NSCSI_CONNECTOR(config, "scsi:0", default_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:1", default_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:2", default_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:3", default_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:4", default_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:5", default_scsi_devices, nullptr);
	NSCSI_CONNECTOR(config, "scsi:6", default_scsi_devices, nullptr);

	auto &spc(MB89352(config, "spc", 32_MHz_XTAL / 4));
	scsi.set_external_device(7, spc);
	spc.out_irq_callback().set(":intp3", FUNC(input_merger_device::in_w<1>));
	spc.out_dreq_callback().set(m_maincpu, FUNC(v53a_device::dreq_w<0>));

	SPEAKER(config, "speaker", 2).front();
	SPEAKER(config, "outputs", 8).unknown();

	L7A1045(config, m_dsp, 33.8688_MHz_XTAL); // clock verified by schematic
	m_dsp->set_addrmap(AS_DATA, &mpc3000_state::dsp_map);
	m_dsp->drq_handler_cb().set(m_maincpu, FUNC(v53a_device::dreq_w<3>));
	// mpc3000-mame: el DSP pasa por un "tap" que copia las 10 salidas al puente sin cambiarlas
	MPC3000_AUDIO_TAP(config, m_tap, 33.8688_MHz_XTAL / 768);
	m_dsp->add_route(l7a1045_sound_device::L6028_LEFT, m_tap, 1.0, 0);
	m_dsp->add_route(l7a1045_sound_device::L6028_RIGHT, m_tap, 1.0, 1);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT0, m_tap, 1.0, 2);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT1, m_tap, 1.0, 3);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT2, m_tap, 1.0, 4);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT3, m_tap, 1.0, 5);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT4, m_tap, 1.0, 6);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT5, m_tap, 1.0, 7);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT6, m_tap, 1.0, 8);
	m_dsp->add_route(l7a1045_sound_device::L6028_OUT7, m_tap, 1.0, 9);
	m_tap->add_route(0, "speaker", 1.0, 0);
	m_tap->add_route(1, "speaker", 1.0, 1);
	for (int i = 0; i < 8; i++)
		m_tap->add_route(2 + i, "outputs", 1.0, i);

	TIMER(config, "dialtimer").configure_periodic(FUNC(mpc3000_state::dial_timer_tick), attotime::from_hz(60.0));

	SOFTWARE_LIST(config, "flop_mpc3000").set_original("mpc3000_flop");
	SOFTWARE_LIST(config, "flop_s1000").set_original("s1000_flop");

	config.set_default_layout(layout_mpc3000);
}

static INPUT_PORTS_START( mpc3000 )
	PORT_START("Y0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Pad Bank") PORT_CODE(KEYCODE_ESC)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Full Level") PORT_CODE(KEYCODE_TILDE)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("7") PORT_CODE(KEYCODE_7)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("8") PORT_CODE(KEYCODE_8)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("9") PORT_CODE(KEYCODE_9)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Disk") PORT_CODE(KEYCODE_Q)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Program/Sounds") PORT_CODE(KEYCODE_W)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Mixer/Effects") PORT_CODE(KEYCODE_E)

	PORT_START("Y1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("16 Levels") PORT_CODE(KEYCODE_TAB)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Assign") PORT_CODE(KEYCODE_LSHIFT)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("4") PORT_CODE(KEYCODE_4)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("5") PORT_CODE(KEYCODE_5)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("6") PORT_CODE(KEYCODE_6)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("MIDI") PORT_CODE(KEYCODE_A)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Song") PORT_CODE(KEYCODE_S)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Other") PORT_CODE(KEYCODE_D)

	PORT_START("Y2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("After") PORT_CODE(KEYCODE_LCONTROL)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("1") PORT_CODE(KEYCODE_1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("2") PORT_CODE(KEYCODE_2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("3") PORT_CODE(KEYCODE_3)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Seq Edit") PORT_CODE(KEYCODE_Z)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Step Edit") PORT_CODE(KEYCODE_X)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Edit Loop") PORT_CODE(KEYCODE_C)

	PORT_START("Y3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Soft Key 1") PORT_CODE(KEYCODE_F1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Soft Key 2") PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("0") PORT_CODE(KEYCODE_0)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_STOP) PORT_NAME(".")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_ENTER) PORT_NAME("Enter")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Tempo/Sync") PORT_CODE(KEYCODE_R)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Transpose") PORT_CODE(KEYCODE_T)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Simul Seq") PORT_CODE(KEYCODE_Y)

	PORT_START("Y4")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Soft Key 3") PORT_CODE(KEYCODE_F3)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Soft Key 4") PORT_CODE(KEYCODE_F4)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F5) PORT_NAME("<<")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_F6) PORT_NAME("<")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Auto Punch") PORT_CODE(KEYCODE_F)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Count In") PORT_CODE(KEYCODE_G)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Wait For") PORT_CODE(KEYCODE_H)

	PORT_START("Y5")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_MINUS) PORT_NAME("-")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_EQUALS) PORT_NAME("+")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_LEFT) PORT_NAME("Left Arrow")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_UP) PORT_NAME("Up Arrow")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_DOWN) PORT_NAME("Down Arrow")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_RIGHT) PORT_NAME("Right Arrow")

	PORT_START("Y6")
	PORT_BIT(0x07, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_CODE(KEYCODE_U) PORT_NAME("Erase")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Timing Correct") PORT_CODE(KEYCODE_I)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Tap Tempo") PORT_CODE(KEYCODE_O)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Main Screen") PORT_CODE(KEYCODE_P)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Help") PORT_CODE(KEYCODE_J)

	PORT_START("Y7")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Stop") PORT_CODE(KEYCODE_K)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Play") PORT_CODE(KEYCODE_L)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Play Start") PORT_CODE(KEYCODE_V)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Rec") PORT_CODE(KEYCODE_B)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Over Dub") PORT_CODE(KEYCODE_N)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME("Locate") PORT_CODE(KEYCODE_F7)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME(">") PORT_CODE(KEYCODE_F8)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_KEYBOARD) PORT_NAME(">>") PORT_CODE(KEYCODE_F9)

	PORT_START("PB0")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Hihat Loose") PORT_CODE(KEYCODE_3_PAD)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Hihat Pedal") PORT_CODE(KEYCODE_PLUS_PAD)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Floor Tom") PORT_CODE(KEYCODE_9_PAD)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Ride Bell") PORT_CODE(KEYCODE_ASTERISK)

	PORT_START("PB1")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Hihat Closed") PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Hihat Open") PORT_CODE(KEYCODE_6_PAD)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Low Tom") PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Ride Cymbal") PORT_CODE(KEYCODE_SLASH_PAD)

	PORT_START("PB2")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Bass") PORT_CODE(KEYCODE_1_PAD)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Snare") PORT_CODE(KEYCODE_5_PAD)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Mid Tom") PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Crash2") PORT_CODE(KEYCODE_NUMLOCK)

	PORT_START("PB3")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Side Stick") PORT_CODE(KEYCODE_0_PAD)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Alt Snare") PORT_CODE(KEYCODE_4_PAD)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("High Tom") PORT_CODE(KEYCODE_PGDN)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_KEYBOARD) PORT_NAME("Crash") PORT_CODE(KEYCODE_PGUP)

	PORT_START("VARIATION")
	PORT_ADJUSTER(100, "NOTE VARIATION") PORT_CHANGED_MEMBER(DEVICE_SELF, FUNC(mpc3000_state::variation_changed), 1)

	PORT_START("DATAENTRY")
	PORT_BIT( 0xff, 0x00, IPT_DIAL) PORT_SENSITIVITY(100) PORT_KEYDELTA(0) PORT_CODE_DEC(KEYCODE_F14) PORT_CODE_INC(KEYCODE_F15)
INPUT_PORTS_END

ROM_START( mpc3000 )
	ROM_REGION(0x80000, "maincpu", ROMREGION_ERASE00)   // V53 code
	ROM_DEFAULT_BIOS("mpcsys") // mpc3000-mame: sin EPROMs se arranca desde MPC.SYS; con EPROMs usa -bios default
	ROM_SYSTEM_BIOS(0, "default", "ver 3.12")
	ROMX_LOAD( "mpc312ls.bin", 0x000000, 0x040000, CRC(d4fb6439) SHA1(555d388ed25f8b85638c325e7d9012eaa271ffa0), ROM_SKIP(1) | ROM_BIOS(0) )
	ROMX_LOAD( "mpc312ms.bin", 0x000001, 0x040000, CRC(80ee0ab9) SHA1(b8855118d59b8f73a3af5ff2e824cdaa0a9f564a), ROM_SKIP(1) | ROM_BIOS(0) )

	ROM_SYSTEM_BIOS(1, "vailixi", "ver 3.50")
	ROMX_LOAD( "3.50 vailixi lse.bin", 0x000000, 0x040000, CRC(9f3031b5) SHA1(c270a92f8ed273a1ede16388bb8f30c85ac1faab), ROM_SKIP(1) | ROM_BIOS(1) )
	ROMX_LOAD( "3.50 vailixi mso.bin", 0x000001, 0x040000, CRC(e62ebb26) SHA1(f6d080481de40bea2c94bbc96b222c5f9b7afaf4), ROM_SKIP(1) | ROM_BIOS(1) )

	ROM_SYSTEM_BIOS(2, "v311", "ver 3.11")
	ROMX_LOAD( "mpc311ls.bin", 0x000000, 0x040000, CRC(5a272061) SHA1(87cc8aef3233d95ad1febbd77b42f720d718baa3), ROM_SKIP(1) | ROM_BIOS(2) )
	ROMX_LOAD( "mpc311ms.bin", 0x000001, 0x040000, CRC(a8e177de) SHA1(b63a5c27066c03f7de56659aff183f15d95277c5), ROM_SKIP(1) | ROM_BIOS(2) )

	ROM_SYSTEM_BIOS(3, "v310", "ver 3.10")
	ROMX_LOAD( "mpc3000__ls__v3.10.am27c020__id0197.ic13_ls.bin", 0x000000, 0x040000, CRC(cbd1b3a6) SHA1(5464a57137549d9d9c47f9aafc2b89f4c0af8b31), ROM_SKIP(1) | ROM_BIOS(3) )
	ROMX_LOAD( "mpc3000__ms__v3.10.am27c020__id0197.ic14_ms.bin", 0x000001, 0x040000, CRC(e2ba1904) SHA1(27a9f047c63964fac2b453f2317b77834490983d), ROM_SKIP(1) | ROM_BIOS(3) )

	// mpc3000-mame: arranque desde el archivo del disquete de sistema (MPC.SYS 3.11), sin EPROMs
	ROM_SYSTEM_BIOS(4, "mpcsys", "MPC.SYS (disquete de sistema)")

	ROM_REGION(0x80000, "mpcsys", ROMREGION_ERASE00)
	ROMX_LOAD( "mpc.sys", 0x000000, 459309, CRC(4c6e7100) SHA1(60be4559f5098733a3afd9a1c67a20ab54083ab7), ROM_BIOS(4) )

	ROM_REGION(0x8000, "subcpu", ROMREGION_ERASE00)    // uPD78C10 panel controller code
	// mpc3000-mame: opcional; si falta, el panel se emula (panel_scan_tick)
	ROM_LOAD_OPTIONAL( "mp3000__op_v1.0.am27c256__id0110.ic602.bin", 0x000000, 0x008000, CRC(b0b783d3) SHA1(a60016184fc07ba00dcc19ba4da60e78aceff63c) )
ROM_END

void mpc3000_state::init_mpc3000()
{
}

} // anonymous namespace

CONS( 1994, mpc3000, 0, 0, mpc3000, mpc3000, mpc3000_state, init_mpc3000, "Akai / Roger Linn", "MPC3000", MACHINE_NOT_WORKING )
