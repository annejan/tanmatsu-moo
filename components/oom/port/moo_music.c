// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// See moo_music.h.
//
// Master of Orion plays XMIDI through the Miles (AIL 2) AdLib driver, with
// the timbres of FAT.OPL: 128 melodic ones in bank 55 and the drums in bank
// 127, where the patch number is the key and the timbre's "transpose" byte is
// the note to play. All of them have two operators. This file does what that
// driver does with them, in its own way:
//  - a note's level is channel volume x expression x velocity, where the
//    velocity goes through AIL's 16-step table; it scales the carrier's
//    output level, and the modulator's too for an additive timbre;
//  - the pitch bend range is 12 semitones until the tune sets another (RPN 0);
//  - controller 114 selects the timbre bank of a channel.
// The chip is an OPL3 with 18 two-operator voices, twice the AdLib's nine, so
// fewer notes are cut short.

#include "moo_music.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "dbopl_c.h"

#define NUM_VOICES   18
#define NUM_CHANNELS 16
#define DRUM_CHANNEL 9
#define DRUM_BANK    127
#define FADE_FRAMES  44100  // at 44100 Hz: a second

// One timbre of FAT.OPL, after its length word.
typedef struct {
    int8_t  transpose;
    uint8_t mod_avekm, mod_ksltl, mod_ad, mod_sr, mod_ws;
    uint8_t fb_conn;
    uint8_t car_avekm, car_ksltl, car_ad, car_sr, car_ws;
} timbre_t;

typedef struct {
    uint8_t         bank;
    uint8_t         program;
    uint8_t         volume;
    uint8_t         expression;
    uint8_t         modulation;
    uint8_t         bend_range;  // semitones
    int16_t         bend;        // -8192..8191
    bool            sustain;
    uint8_t         rpn_msb, rpn_lsb;
} channel_t;

typedef struct {
    bool            on;         // key is down
    bool            held;       // key is up, the sustain pedal holds it
    uint8_t         channel;
    uint8_t         key;        // the MIDI key that started it
    uint8_t         note;       // what it plays: key + transpose, or the drum's note
    uint8_t         velocity;   // after AIL's table
    uint8_t         reg_b0;     // the block and high F-number bits written last
    uint32_t        stamp;      // when it went on or off: the oldest is taken first
    const timbre_t* timbre;
} voice_t;

static struct {
    dbopl_t*       chip;
    unsigned       rate;
    const uint8_t* bank;
    uint32_t       bank_len;
    uint8_t        default_bank;  // of the melodic timbres

    channel_t channels[NUM_CHANNELS];
    voice_t   voices[NUM_VOICES];
    uint32_t  stamp;

    // The tune
    const uint8_t* smf;
    const uint8_t* track;      // first event
    const uint8_t* track_end;
    const uint8_t* pos;
    bool           loops;
    bool           playing;
    uint8_t        running;    // running status
    unsigned       division;   // ticks a quarter note
    uint32_t       tempo;      // microseconds a quarter note
    double         frames_left;  // until the next event
    int            fade;       // frames left of a fade, 0: none
    int            tail;       // frames to render after the tune stopped
} m;

static int16_t mixbuf[512 * 2];

// AIL: the velocity, in 16 steps, as a level.
static const uint8_t velocity_level[16] = {82, 85, 88, 91, 94, 97, 100, 103, 106, 109, 112, 115, 118, 121, 124, 127};

// --- the chip ---

static const uint8_t op_of_voice[9] = {0x00, 0x01, 0x02, 0x08, 0x09, 0x0a, 0x10, 0x11, 0x12};

static void opl(unsigned reg, unsigned val) {
    dbopl_write(m.chip, reg, val);
}

// A register of voice v: the second nine are in the OPL3's second bank.
static unsigned voice_reg(int v, unsigned base) {
    return (v >= 9 ? 0x100u : 0u) + base + (unsigned)(v % 9);
}

static unsigned op_reg(int v, unsigned base, bool carrier) {
    return (v >= 9 ? 0x100u : 0u) + base + op_of_voice[v % 9] + (carrier ? 3u : 0u);
}

static void chip_reset(void) {
    opl(0x105, 0x01);  // OPL3
    opl(0x104, 0x00);  // no four-operator voices
    opl(0x01, 0x20);   // waveform select
    opl(0x08, 0x00);
    opl(0xbd, 0x00);   // no rhythm mode: the drums are voices
    for (int v = 0; v < NUM_VOICES; v++) {
        opl(voice_reg(v, 0xb0), 0x00);
        opl(op_reg(v, 0x40, false), 0x3f);
        opl(op_reg(v, 0x40, true), 0x3f);
        opl(op_reg(v, 0x80, false), 0xff);  // fastest release
        opl(op_reg(v, 0x80, true), 0xff);
    }
    memset(m.voices, 0, sizeof(m.voices));
}

// --- the timbres ---

static const timbre_t* find_timbre(uint8_t bank, uint8_t patch) {
    for (uint32_t i = 0; i + 6 <= m.bank_len; i += 6) {
        const uint8_t* e = &m.bank[i];
        if (e[1] == 0xff) {
            break;
        }
        if (e[0] == patch && e[1] == bank) {
            const uint32_t off = (uint32_t)e[2] | (uint32_t)e[3] << 8 | (uint32_t)e[4] << 16 | (uint32_t)e[5] << 24;
            if (off + 2 + sizeof(timbre_t) > m.bank_len) {
                return NULL;
            }
            const unsigned len = (unsigned)m.bank[off] | (unsigned)m.bank[off + 1] << 8;
            if (len < 2 + sizeof(timbre_t)) {
                return NULL;
            }
            return (const timbre_t*)&m.bank[off + 2];
        }
    }
    return NULL;
}

// --- voices ---

// AIL's level of a note: 0..127.
static unsigned note_level(const voice_t* voice) {
    const channel_t* ch  = &m.channels[voice->channel];
    unsigned         vol = (unsigned)ch->volume * ch->expression / 127u;
    return vol * voice->velocity / 127u;
}

// An operator's output level: the timbre's own, scaled by the note's level.
static unsigned scaled_ksltl(uint8_t ksltl, unsigned level) {
    const unsigned own = 63u - (ksltl & 0x3fu);  // 63: loudest
    const unsigned out = (own * level + 63u) / 127u;
    return (ksltl & 0xc0u) | (63u - (out > 63u ? 63u : out));
}

static void voice_write_level(int v) {
    const voice_t*  voice = &m.voices[v];
    const timbre_t* t     = voice->timbre;
    const unsigned  level = note_level(voice);
    opl(op_reg(v, 0x40, true), scaled_ksltl(t->car_ksltl, level));
    // An additive timbre: both operators are heard.
    opl(op_reg(v, 0x40, false), (t->fb_conn & 1) ? scaled_ksltl(t->mod_ksltl, level) : t->mod_ksltl);
}

static void voice_write_pitch(int v, bool key_on) {
    voice_t*         voice = &m.voices[v];
    const channel_t* ch    = &m.channels[voice->channel];
    // In semitones, with the bend. Drums are not bent.
    float note = (float)voice->note;
    if (voice->channel != DRUM_CHANNEL) {
        note += (float)ch->bend * (float)ch->bend_range / 8192.0f;
    }
    if (note < 0.0f) {
        note = 0.0f;
    }
    if (note > 127.0f) {
        note = 127.0f;
    }
    // F-number of a C in block 4 (261.63 Hz at 49716 Hz): 344.9. Block b
    // plays the octave of MIDI notes 12 * (b + 1).
    int         block = (int)(note / 12.0f) - 1;
    const float semis = note - (float)(block + 1) * 12.0f;
    float       fnum  = 344.89f * powf(2.0f, semis / 12.0f);
    while (block < 0) {
        block++;
        fnum *= 0.5f;
    }
    while (block > 7) {
        block--;
        fnum *= 2.0f;
    }
    unsigned f = (unsigned)(fnum + 0.5f);
    if (f > 1023u) {
        f = 1023u;
    }
    voice->reg_b0 = (uint8_t)((unsigned)block << 2 | f >> 8);
    opl(voice_reg(v, 0xa0), f & 0xffu);
    opl(voice_reg(v, 0xb0), voice->reg_b0 | (key_on ? 0x20u : 0u));
}

static void voice_write_timbre(int v) {
    const voice_t*   voice = &m.voices[v];
    const timbre_t*  t     = voice->timbre;
    const channel_t* ch    = &m.channels[voice->channel];
    // The modulation wheel past half: vibrato on both operators.
    const unsigned vib = ch->modulation >= 64 ? 0x40u : 0u;
    opl(op_reg(v, 0x20, false), t->mod_avekm | vib);
    opl(op_reg(v, 0x20, true), t->car_avekm | vib);
    opl(op_reg(v, 0x60, false), t->mod_ad);
    opl(op_reg(v, 0x60, true), t->car_ad);
    opl(op_reg(v, 0x80, false), t->mod_sr);
    opl(op_reg(v, 0x80, true), t->car_sr);
    opl(op_reg(v, 0xe0, false), t->mod_ws & 7u);
    opl(op_reg(v, 0xe0, true), t->car_ws & 7u);
    // Both speakers.
    opl(voice_reg(v, 0xc0), (t->fb_conn & 0x0fu) | 0x30u);
}

static void voice_off(int v) {
    voice_t* voice = &m.voices[v];
    if (voice->on || voice->held) {
        opl(voice_reg(v, 0xb0), voice->reg_b0);
        voice->on    = false;
        voice->held  = false;
        voice->stamp = ++m.stamp;
    }
}

// A voice for a new note: one that is off for the longest time, else the
// one that plays for the longest time.
static int voice_take(void) {
    int best = -1;
    for (int v = 0; v < NUM_VOICES; v++) {
        if (!m.voices[v].on && !m.voices[v].held && (best < 0 || m.voices[v].stamp < m.voices[best].stamp)) {
            best = v;
        }
    }
    if (best >= 0) {
        return best;
    }
    best = 0;
    for (int v = 1; v < NUM_VOICES; v++) {
        if (m.voices[v].stamp < m.voices[best].stamp) {
            best = v;
        }
    }
    voice_off(best);
    return best;
}

static void note_off(uint8_t channel, uint8_t key) {
    for (int v = 0; v < NUM_VOICES; v++) {
        voice_t* voice = &m.voices[v];
        if (voice->on && voice->channel == channel && voice->key == key) {
            if (m.channels[channel].sustain) {
                voice->on   = false;
                voice->held = true;
            } else {
                voice_off(v);
            }
        }
    }
}

static void note_on(uint8_t channel, uint8_t key, uint8_t velocity) {
    if (velocity == 0) {
        note_off(channel, key);
        return;
    }
    const channel_t* ch = &m.channels[channel];
    const timbre_t*  t;
    int              note;
    if (channel == DRUM_CHANNEL) {
        t = find_timbre(DRUM_BANK, key);
        if (t == NULL) {
            return;
        }
        note = (uint8_t)t->transpose;
    } else {
        t = find_timbre(ch->bank, ch->program);
        if (t == NULL) {
            t = find_timbre(m.default_bank, ch->program);
        }
        if (t == NULL) {
            return;
        }
        note = key + t->transpose;
    }
    while (note < 0) {
        note += 12;
    }
    while (note > 127) {
        note -= 12;
    }
    // The same key again on this channel: that voice starts over.
    for (int v = 0; v < NUM_VOICES; v++) {
        if ((m.voices[v].on || m.voices[v].held) && m.voices[v].channel == channel && m.voices[v].key == key) {
            voice_off(v);
        }
    }
    const int v     = voice_take();
    voice_t*  voice = &m.voices[v];
    voice->channel  = channel;
    voice->key      = key;
    voice->note     = (uint8_t)note;
    voice->velocity = velocity_level[(velocity & 0x7f) >> 3];
    voice->timbre   = t;
    voice->stamp    = ++m.stamp;
    voice_write_timbre(v);
    voice_write_level(v);
    voice_write_pitch(v, true);
    voice->on   = true;
    voice->held = false;
}

static void all_notes_off(void) {
    for (int v = 0; v < NUM_VOICES; v++) {
        voice_off(v);
    }
}

static void control_change(uint8_t channel, uint8_t controller, uint8_t value) {
    channel_t* ch = &m.channels[channel];
    switch (controller) {
        case 1:
            ch->modulation = value;
            for (int v = 0; v < NUM_VOICES; v++) {
                if ((m.voices[v].on || m.voices[v].held) && m.voices[v].channel == channel) {
                    const timbre_t* t   = m.voices[v].timbre;
                    const unsigned  vib = value >= 64 ? 0x40u : 0u;
                    opl(op_reg(v, 0x20, false), t->mod_avekm | vib);
                    opl(op_reg(v, 0x20, true), t->car_avekm | vib);
                }
            }
            break;
        case 6:  // data entry: the pitch bend range, when RPN 0 is selected
            if (ch->rpn_msb == 0 && ch->rpn_lsb == 0) {
                ch->bend_range = value;
            }
            break;
        case 7:
        case 11:
            if (controller == 7) {
                ch->volume = value;
            } else {
                ch->expression = value;
            }
            for (int v = 0; v < NUM_VOICES; v++) {
                if ((m.voices[v].on || m.voices[v].held) && m.voices[v].channel == channel) {
                    voice_write_level(v);
                }
            }
            break;
        case 64:
            ch->sustain = value >= 64;
            if (!ch->sustain) {
                for (int v = 0; v < NUM_VOICES; v++) {
                    if (m.voices[v].held && m.voices[v].channel == channel) {
                        voice_off(v);
                    }
                }
            }
            break;
        case 100:
            ch->rpn_lsb = value;
            break;
        case 101:
            ch->rpn_msb = value;
            break;
        case 114:  // AIL: the timbre bank
            ch->bank = value;
            break;
        case 121:  // reset all controllers
            ch->modulation = 0;
            ch->expression = 127;
            ch->sustain    = false;
            ch->bend       = 0;
            break;
        case 120:
        case 123:
            for (int v = 0; v < NUM_VOICES; v++) {
                if (m.voices[v].channel == channel) {
                    voice_off(v);
                }
            }
            break;
        default:
            break;  // pan, reverb, chorus, AIL's loop marks
    }
}

static void pitch_bend(uint8_t channel, int bend) {
    m.channels[channel].bend = (int16_t)bend;
    for (int v = 0; v < NUM_VOICES; v++) {
        if ((m.voices[v].on || m.voices[v].held) && m.voices[v].channel == channel) {
            voice_write_pitch(v, m.voices[v].on || m.voices[v].held);
        }
    }
}

static void channels_reset(void) {
    for (int c = 0; c < NUM_CHANNELS; c++) {
        channel_t* ch = &m.channels[c];
        memset(ch, 0, sizeof(*ch));
        ch->bank       = m.default_bank;
        ch->volume     = 127;
        ch->expression = 127;
        ch->bend_range = 12;
        ch->rpn_msb    = 127;
        ch->rpn_lsb    = 127;
    }
}

// --- the MIDI file ---

static uint32_t read_varlen(void) {
    uint32_t value = 0;
    while (m.pos < m.track_end) {
        const uint8_t b = *m.pos++;
        value           = value << 7 | (b & 0x7fu);
        if (!(b & 0x80)) {
            break;
        }
    }
    return value;
}

static double frames_of_ticks(uint32_t ticks) {
    return (double)ticks * (double)m.tempo * (double)m.rate / ((double)m.division * 1e6);
}

static void tune_end(void) {
    if (m.loops) {
        // From the start, with the channels as they are: AIL's loop does not
        // reset them either. Notes that still sound are let go.
        all_notes_off();
        m.pos     = m.track;
        m.running = 0;
        return;
    }
    all_notes_off();
    m.playing = false;
    m.smf     = NULL;
    m.tail    = (int)m.rate;  // a second for the releases
}

// One event, after its delta time. False when the tune stopped.
static bool play_event(void) {
    if (m.pos >= m.track_end) {
        tune_end();
        return m.playing;
    }
    uint8_t status = *m.pos;
    if (status & 0x80) {
        m.pos++;
    } else {
        status = m.running;
        if (!(status & 0x80)) {
            tune_end();  // data without a status: not a file this can play
            return m.playing;
        }
    }
    const uint8_t channel = status & 0x0f;
    switch (status & 0xf0) {
        case 0x80:
            m.running = status;
            if (m.pos + 2 > m.track_end) {
                break;
            }
            note_off(channel, m.pos[0] & 0x7f);
            m.pos += 2;
            return true;
        case 0x90:
            m.running = status;
            if (m.pos + 2 > m.track_end) {
                break;
            }
            note_on(channel, m.pos[0] & 0x7f, m.pos[1] & 0x7f);
            m.pos += 2;
            return true;
        case 0xa0:
            m.running  = status;
            m.pos     += 2;
            return true;
        case 0xb0:
            m.running = status;
            if (m.pos + 2 > m.track_end) {
                break;
            }
            control_change(channel, m.pos[0] & 0x7f, m.pos[1] & 0x7f);
            m.pos += 2;
            return true;
        case 0xc0:
            m.running = status;
            if (m.pos + 1 > m.track_end) {
                break;
            }
            m.channels[channel].program  = m.pos[0] & 0x7f;
            m.pos                       += 1;
            return true;
        case 0xd0:
            m.running  = status;
            m.pos     += 1;
            return true;
        case 0xe0:
            m.running = status;
            if (m.pos + 2 > m.track_end) {
                break;
            }
            pitch_bend(channel, ((m.pos[0] & 0x7f) | (m.pos[1] & 0x7f) << 7) - 8192);
            m.pos += 2;
            return true;
        default:
            break;
    }
    if (status == 0xff) {
        if (m.pos >= m.track_end) {
            tune_end();
            return m.playing;
        }
        const uint8_t  type = *m.pos++;
        const uint32_t len  = read_varlen();
        if (type == 0x2f) {
            tune_end();
            return m.playing;
        }
        if (type == 0x51 && len == 3 && m.pos + 3 <= m.track_end) {
            m.tempo = (uint32_t)m.pos[0] << 16 | (uint32_t)m.pos[1] << 8 | m.pos[2];
        }
        m.pos += len;
        return true;
    }
    if (status == 0xf0 || status == 0xf7) {
        const uint32_t len  = read_varlen();
        m.pos              += len;
        return true;
    }
    tune_end();
    return m.playing;
}

// --- the interface ---

bool moo_music_init(unsigned rate, const uint8_t* bank, uint32_t bank_len) {
    if (m.chip != NULL) {
        return true;
    }
    if (bank == NULL || bank_len < 6) {
        return false;
    }
    m.bank     = bank;
    m.bank_len = bank_len;
    m.rate     = rate;
    // The melodic bank: the first one in the file that is not the drums'.
    m.default_bank = 0;
    for (uint32_t i = 0; i + 6 <= bank_len && bank[i + 1] != 0xff; i += 6) {
        if (bank[i + 1] != DRUM_BANK) {
            m.default_bank = bank[i + 1];
            break;
        }
    }
    m.chip = dbopl_new(rate);
    if (m.chip == NULL) {
        return false;
    }
    chip_reset();
    channels_reset();
    return true;
}

void moo_music_start(const uint8_t* smf, uint32_t len, bool loops) {
    if (m.chip == NULL) {
        return;
    }
    moo_music_stop();
    // "MThd", length 6, format, tracks, division, then "MTrk" and its length.
    if (smf == NULL || len < 22 || memcmp(smf, "MThd", 4) != 0 || memcmp(smf + 14, "MTrk", 4) != 0) {
        return;
    }
    const unsigned division = (unsigned)smf[12] << 8 | smf[13];
    uint32_t       tracklen = (uint32_t)smf[18] << 24 | (uint32_t)smf[19] << 16 | (uint32_t)smf[20] << 8 | smf[21];
    if (division == 0 || (division & 0x8000u)) {
        return;
    }
    if (tracklen > len - 22) {
        tracklen = len - 22;
    }
    chip_reset();
    channels_reset();
    m.smf         = smf;
    m.track       = smf + 22;
    m.track_end   = m.track + tracklen;
    m.pos         = m.track;
    m.loops       = loops;
    m.running     = 0;
    m.division    = division;
    m.tempo       = 500000;
    m.fade        = 0;
    m.tail        = 0;
    m.playing     = true;
    m.frames_left = frames_of_ticks(read_varlen());
}

void moo_music_stop(void) {
    if (m.chip == NULL) {
        return;
    }
    if (m.playing) {
        all_notes_off();
        m.tail = (int)m.rate / 2;
    }
    m.playing = false;
    m.smf     = NULL;
    m.fade    = 0;
}

void moo_music_fadeout(void) {
    if (m.playing && m.fade == 0) {
        m.fade = (int)((uint64_t)FADE_FRAMES * m.rate / 44100u);
    }
}

const uint8_t* moo_music_playing(void) {
    return m.playing ? m.smf : NULL;
}

void moo_music_render(int16_t* out, int frames, int volume) {
    if (m.chip == NULL) {
        return;
    }
    const int fade_total = (int)((uint64_t)FADE_FRAMES * m.rate / 44100u);
    while (frames > 0) {
        if (!m.playing && m.tail <= 0) {
            return;  // silence: the chip rests
        }
        int n = frames > 512 ? 512 : frames;
        if (m.playing) {
            // Every event that is due.
            int guard = 0;
            while (m.playing && m.frames_left < 1.0) {
                if (!play_event()) {
                    break;
                }
                m.frames_left += frames_of_ticks(read_varlen());
                if (++guard > 20000) {
                    // A loop without time in it: not a tune.
                    moo_music_stop();
                    break;
                }
            }
            if (m.playing && (double)n > m.frames_left) {
                n = (int)m.frames_left;
            }
            if (n < 1) {
                n = 1;
            }
            m.frames_left -= n;
        } else {
            if (n > m.tail) {
                n = m.tail;
            }
            m.tail -= n;
        }
        dbopl_generate(m.chip, mixbuf, (unsigned)n);
        int gain = volume * 256 / 128;  // 256: as the chip gives it
        if (m.fade > 0) {
            gain    = (int)((int64_t)gain * m.fade / fade_total);
            m.fade -= n;
            if (m.fade <= 0) {
                moo_music_stop();
                m.tail = 0;
            }
        }
        for (int i = 0; i < n * 2; i++) {
            const int s = out[i] + ((mixbuf[i] * gain) >> 8);
            out[i]      = (int16_t)(s > 32767 ? 32767 : (s < -32768 ? -32768 : s));
        }
        out    += n * 2;
        frames -= n;
    }
}
