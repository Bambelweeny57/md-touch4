// The serial memory (24Cxx, I2C) of some cartridges, in place of battery memory. Which wires it hangs on,
// and how big it is, differ by publisher and are not in the ROM's header: they go by its serial number.
#include <string.h>
#include "md.h"

typedef struct {
    const char *serial;         // as in the header, from 0x183
    uint16_t size;              // bytes
    uint8_t page;               // written in one go
    uint8_t address;            // bytes of it: 0: in the first byte (X24C01), 1, 2
    uint8_t scl, sda_in, sda_out;   // the bit of the word at 0x200000 for each: 8 to 15 is the even byte
} wiring_t;

static const wiring_t sega = { "", 128, 4, 0, 1, 0, 0 };
static const wiring_t wirings[] = {
    { "T-081326", 256, 8, 1, 1, 0, 1 },         // NBA Jam
    { "T-81033", 256, 8, 1, 1, 0, 1 },          // NBA Jam, Japan
    { "T-081276", 256, 8, 1, 8, 0, 0 },         // NFL Quarterback Club
    { "T-81406", 2048, 16, 1, 8, 0, 0 },        // NBA Jam Tournament Edition
    { "T-81586", 2048, 16, 1, 8, 0, 0 },        // NFL Quarterback Club 96
    { "T-081586", 2048, 16, 1, 8, 0, 0 },
    { "T-81476", 8192, 32, 2, 8, 0, 0 },        // Frank Thomas Big Hurt Baseball
    { "T-81576", 8192, 32, 2, 8, 0, 0 },        // College Slam
    { "T-50176", 128, 4, 0, 6, 7, 7 },          // Rings of Power
    { "T-50396", 128, 4, 0, 6, 7, 7 },          // NHLPA Hockey 93
    { "T-50446", 128, 4, 0, 6, 7, 7 },          // John Madden Football 93
    { "T-50516", 128, 4, 0, 6, 7, 7 },          // the same, Championship Edition
    { "T-50606", 128, 4, 0, 6, 7, 7 },          // Bill Walsh College Football
    { "T-12046", 128, 4, 0, 1, 0, 0 },          // Mega Man The Wily Wars
    { "T-12053", 128, 4, 0, 1, 0, 0 },          // Rockman Mega World
    { "MK-1228", 128, 4, 0, 1, 0, 0 },          // Greatest Heavyweights
    { "MK-1215", 128, 4, 0, 1, 0, 0 },          // Evander Holyfield
    { "G-4060", 128, 4, 0, 1, 0, 0 },           // Wonder Boy in Monster World
};

enum { IDLE, DEVICE, ADDRESS_HIGH, ADDRESS_LOW, WRITE, READ };
static struct {
    const wiring_t *w;
    bool scl, sda;              // as the console holds them
    bool out;                   // what we do with SDA: false pulls it down
    uint8_t state, bits, shift;
    uint16_t at;
    bool reading;               // this byte is ours to send
} e;

bool eeprom_insert(const char *serial, bool serial_memory)
{
    memset(&e, 0, sizeof e);
    e.scl = e.sda = e.out = true;
    while (*serial == ' ') serial++;
    for (size_t i = 0; i < sizeof wirings / sizeof *wirings; i++)
        if (!strncmp(serial, wirings[i].serial, strlen(wirings[i].serial))) e.w = &wirings[i];
    if (!e.w && serial_memory) e.w = &sega;     // the header says so much
    return e.w;
}

static void byte_done(void)
{
    const wiring_t *w = e.w;
    const uint32_t v = e.shift;
    switch (e.state) {
    case DEVICE:
        if (!w->address) {
            e.at = v >> 1 & (w->size - 1);
            e.state = v & 1 ? READ : WRITE;
        } else if (v >> 4 != 10) {
            e.state = IDLE;
        } else if (v & 1) {
            e.state = READ;
        } else {
            e.at = w->address == 1 ? (v >> 1 & 7) << 8 & (w->size - 1) : 0;     // the upper bits come here
            e.state = w->address == 1 ? ADDRESS_LOW : ADDRESS_HIGH;
        }
        break;
    case ADDRESS_HIGH: e.at = v << 8 & (w->size - 1); e.state = ADDRESS_LOW; break;
    case ADDRESS_LOW: e.at = (e.at & 0xff00) | (v & (w->size - 1)); e.state = WRITE; break;
    case WRITE:
        if (md.sram[e.at] != v) { md.sram[e.at] = v; md.sram_dirty = true; }
        e.at = (e.at & ~(w->page - 1)) | ((e.at + 1) & (w->page - 1));
        break;
    }
}

static void lines(bool scl, bool sda)
{
    const bool rise = scl && !e.scl, fall = !scl && e.scl;
    if (scl && e.scl && sda != e.sda) {         // SDA only moves while SCL is high to begin or end
        e.state = sda ? IDLE : DEVICE;
        e.bits = 0;
        e.out = true;
    } else if (e.state != IDLE && rise) {
        if (e.bits < 8) e.shift = e.shift << 1 | sda;
        else if (e.state == READ && sda) e.state = IDLE;    // no acknowledge: enough
        e.bits++;
    } else if (e.state != IDLE && fall) {
        if (e.bits == 0) e.reading = false;       // after the start
        if (e.bits == 8) {
            if (e.reading) e.out = true;          // the console acknowledges
            else { byte_done(); e.out = e.state == IDLE; }
        } else {
            if (e.bits == 9) {
                if (e.reading) e.at = (e.at + 1) & (e.w->size - 1);
                e.bits = 0;
                e.reading = e.state == READ;
            }
            e.out = e.reading ? md.sram[e.at] >> (7 - e.bits) & 1 : true;
        }
    }
    e.scl = scl;
    e.sda = sda;
}

void eeprom_write(uint32_t a, uint32_t v)
{
    const uint32_t first = a & 1 ? 0 : 8;       // the bits this byte has
    bool scl = e.scl, sda = e.sda;
    if (e.w->scl >> 3 == first >> 3) scl = v >> (e.w->scl & 7) & 1;
    if (e.w->sda_in >> 3 == first >> 3) sda = v >> (e.w->sda_in & 7) & 1;
    // Both at once: data goes with the clock low
    if (scl && !e.scl) { lines(false, sda); lines(true, sda); }
    else if (!scl && e.scl) { lines(false, e.sda); lines(false, sda); }
    else lines(scl, sda);
}

uint32_t eeprom_read(uint32_t a)
{
    const uint32_t first = a & 1 ? 0 : 8;
    return e.w->sda_out >> 3 == first >> 3 ? (uint32_t)(e.out && e.sda) << (e.w->sda_out & 7) : 0;
}

void eeprom_state(md_part_t part)
{
    const wiring_t *w = e.w;
    part(&e, sizeof e);
    e.w = w;
}
