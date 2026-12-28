#include "battery_level.h"

// On USB the board does not draw on the battery, but charges it with 200 mA: the voltage jumps when the plug goes in (measured: 80 to
// 90 mV with a game running). When it comes out the board loses its power for a moment, and starts afresh
#define JUMP_MV         45              // the backlight changes it by 26
#define CHARGE_MV       30              // what charging adds, and playing takes off: the two together are measured
#define PLAY_MV         60
#define FULL_MV         4170
#define KEPT            256

static int kept[KEPT], count, since_jump, percent = -2;
static bool usb;

static int mean(int ago, int n)         // of n seconds, the last one ago
{
    int sum = 0;
    for (int i = 0; i < n; i++) sum += kept[(count - 1 - ago - i) % KEPT];
    return (sum + n / 2) / n;
}

static int from_voltage(int mv)         // of a lithium cell at rest
{
    static const struct { int mv, percent; } curve[] = {
        { 3300, 0 }, { 3500, 5 }, { 3620, 10 }, { 3690, 20 }, { 3730, 30 }, { 3760, 40 }, { 3790, 50 },
        { 3840, 60 }, { 3900, 70 }, { 3970, 80 }, { 4050, 90 }, { 4140, 100 },
    };
    if (mv <= curve[0].mv) return 0;
    for (int i = 1; i < (int)(sizeof curve / sizeof *curve); i++)
        if (mv < curve[i].mv)
            return curve[i - 1].percent + (curve[i].percent - curve[i - 1].percent) * (mv - curve[i - 1].mv) / (curve[i].mv - curve[i - 1].mv);
    return 100;
}

void battery_level_begin(bool on) { usb = on; }

void battery_level_add(int mv)
{
    if (mv < 0) return;
    if (mv < 2500 || mv > 4400) {       // nothing there
        count = 0;
        percent = -1;
        return;
    }
    kept[count++ % KEPT] = mv;
    if (count == 2 * KEPT) count = KEPT;        // the ring stays where it is
    since_jump++;
    if (count >= 8 && since_jump >= 8) {
        const int jump = mean(0, 3) - mean(5, 3);
        if ((jump > JUMP_MV && !usb) || (jump < -JUMP_MV && usb)) {
            usb = !usb;
            since_jump = 0;
        }
    }
    if (percent >= 0 && since_jump < 8) return;                 // let it settle after a jump
    const int n = count < 10 ? count : 10, v = mean(0, n);
    int is = from_voltage(v + (usb ? -CHARGE_MV : PLAY_MV));
    if (usb) is = v >= FULL_MV ? 100 : is > 99 ? 99 : is;
    if (percent < 0 || (usb ? is > percent : is < percent)) percent = is;     // not up while playing, nor down while charging
}

bool battery_level_usb(void) { return usb; }

int battery_level(bool *charging)
{
    *charging = usb && percent >= 0 && percent < 100;
    return percent;
}
