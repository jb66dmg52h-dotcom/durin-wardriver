#include "device_settings.h"
#include <cassert>

using namespace deviceSettings;

static bool parse(const char *src, Preferences &p) {
    char buf[backupCapacity] = {};
    size_t size = strlen(src);
    assert(size < sizeof(buf));
    memcpy(buf, src, size);
    return decode(buf, size, p);
}

int main() {
    assert(digit("", 2, 1) == 1 && digit(nullptr, 2) == -1 && digit("0", 2) == 0);
    assert(digit("1", 2) == 1 && digit("1 ", 2) == -1 && digit("2", 2) == -1);
    Preferences orig;
    strcpy(orig.ssid, "User=WiFi  !12345678901234567890");
    assert(strlen(orig.ssid) == 32);
    orig.led = 1;
    orig.theme = 4;
    orig.saver = 3;
    orig.display = 2;
    orig.mesh = orig.axon = orig.pickup = 0;
    orig.trip = 1;
    char buf[backupCapacity];
    size_t n = encode(buf, orig);
    assert(n && n < sizeof(buf) && n == strlen(buf));
    assert(!strstr(buf, "password") && !strstr(buf, "wdg"));
    Preferences p;
    for (size_t i = 0; i < n - 1; ++i) {
        char copy[backupCapacity] = {};
        memcpy(copy, buf, i);
        assert(!decode(copy, i, p) && !p.ssid[0] && p.theme == 0);
    }
    assert(decode(buf, n, p));
    assert(!strcmp(p.ssid, orig.ssid) && p.theme == 4 && p.led == 1 && p.saver == 3);
    assert(p.trip == 1 && !p.mesh && !p.pickup && !p.axon && p.display == 2);
    assert(parse("ADV_CONFIG=1\r\nssid=\r\ntheme=1\r\nled=0\r\nsaver=1\r\n", p));
    assert(!p.ssid[0] && p.theme == 1 && p.led == 0 && p.saver == 1 && p.trip == 1 && p.display == 2);
    const char *bad[] = {
        "", "ADV_CONFIG=2\nssid=a\ntheme=2\nled=0\nsaver=1",
        "ADV_CONFIG=1\ntheme=2\nled=0\nsaver=1", "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0",
        "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0\nsaver=x",
        "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0\nsaver=00",
        "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0\nsaver=1\ntrip_beep=yes",
        "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0\nsaver=1\ntrip_beep=2",
        "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0\nsaver=1\ndisplay=3",
        "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0\nsaver=1\nled=1",
        "ADV_CONFIG=1\nssid=a\ntheme=2\nled=0\nsaver=1\npassword=oops",
        "ADV_CONFIG=1\nssid=123456789012345678901234567890123\ntheme=2\nled=0\nsaver=1"
    };
    for (auto s : bad) assert(!parse(s, p) && !p.ssid[0] && p.theme == 1 && p.trip == 1);
    n = encode(buf, orig);
    buf[30] = 0;
    assert(!decode(buf, n, p) && !decode(buf, sizeof(buf), p));
    orig.ssid[0] = '\r';
    assert(encode(buf, orig) == 0);
    memset(orig.ssid, 'x', sizeof(orig.ssid));
    assert(encode(buf, orig) == 0);
    puts("ADV preferences: bounded backup, legacy restore and invalid files PASS");
}
