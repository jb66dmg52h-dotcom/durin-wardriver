#include "cluster.h"
#include <assert.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonHMAC.h>
#else
#include <openssl/hmac.h>
#endif
#include <stdio.h>
#include <string.h>
static bool mac(const uint8_t key[16], const uint8_t *d, size_t n, uint8_t out[16]) {
    uint8_t digest[32];
#ifdef __APPLE__
    CCHmac(kCCHmacAlgSHA256, key, 16, d, n, digest);
#else
    unsigned len = 0;
    if (!HMAC(EVP_sha256(), key, 16, d, n, digest, &len) || len != 32)
        return false;
#endif
    memcpy(out, digest, 16);
    return true;
}
int main(void) {
    uint8_t key[16] = {1}, badkey[16] = {2}, buf[CL_MAX_FRAME], mutated[CL_MAX_FRAME];
    cl_msg out;
    cl_msg m = {.type = CL_BATCH,
                .node = 4,
                .cluster = 0x12345678,
                .seq = 42,
                .boot = 0xabcdef1234567890ULL,
                .session = 4,
                .time_us = 1234567,
                .length = CL_MAX_PAYLOAD};
    for (unsigned i = 0; i < m.length; i++)
        m.payload[i] = (uint8_t)i;
    size_t n = cl_encode(&m, key, mac, buf);
    assert(n == 240);
    assert(buf[8] == 0x78 && buf[11] == 0x12);
    assert(cl_decode(buf, n, key, mac, &out));
    assert(out.boot == m.boot && out.seq == 42 && out.length == CL_MAX_PAYLOAD &&
           !memcmp(out.payload, m.payload, m.length));
    assert(!cl_decode(buf, n, badkey, mac, &out));
    // New boot reports and legacy transfer ACKs share the envelope, but
    // differ in request sequence and length. Round-trip both over the wire.
    cl_msg report = m;
    report.type = CL_OTA_STATUS;
    report.ack = 1234;
    report.length = CL_BOOT_REPORT_BYTES;
    report.payload[0] = CL_BOOT_VALID;
    size_t boot_bytes = cl_encode(&report, key, mac, mutated);
    assert(boot_bytes == CL_HEADER + CL_BOOT_REPORT_BYTES + CL_TAG);
    assert(cl_decode(mutated, boot_bytes, key, mac, &out));
    assert(out.ack == report.ack && out.length == CL_BOOT_REPORT_BYTES &&
           !memcmp(out.payload, report.payload, out.length));
    report.length = 5;
    report.payload[0] = CL_OTA_COMPLETE;
    boot_bytes = cl_encode(&report, key, mac, mutated);
    assert(cl_decode(mutated, boot_bytes, key, mac, &out) && out.length == 5);
    m.type = CL_OTA_DATA;
    m.length = CL_MAX_PAYLOAD;
    assert(cl_encode(&m, key, mac, buf) == CL_MAX_FRAME);
    assert(cl_decode(buf, CL_MAX_FRAME, key, mac, &out) && out.type == CL_OTA_DATA);
    m.node = 5;
    assert(cl_encode(&m, key, mac, buf) == CL_MAX_FRAME);
    assert(cl_decode(buf, CL_MAX_FRAME, key, mac, &out) && out.node == 5);
    m.node = 4;
    m.type = CL_BATCH;
    for (size_t i = 0; i < n; i++) {
        memcpy(mutated, buf, n);
        mutated[i] ^= 0x80;
        assert(!cl_decode(mutated, n, key, mac, &out));
    }
    for (size_t i = 0; i < n; i++)
        assert(!cl_decode(buf, i, key, mac, &out));
    assert(!cl_decode(buf, 241, key, mac, &out));
    m.length = CL_MAX_PAYLOAD + 1;
    assert(!cl_encode(&m, key, mac, buf));
    m.length = 0;
    m.seq = 0;
    assert(!cl_encode(&m, key, mac, buf));
    assert(cl_new_seq(2, 1) && !cl_new_seq(1, 1) && !cl_new_seq(1, 2) &&
           !cl_new_seq(0, UINT32_MAX));
    for (unsigned o = 0; o < 2000; o++) {
        unsigned slots = 0;
        for (unsigned s = 0; s < 4; s++)
            slots += cl_own_slot(o, s);
        assert(slots == (unsigned)(o >= 1400 && o < 2000));
    }
    assert(cl_window_at(99) == CL_SYNC_WINDOW && cl_window_at(100) == CL_WIFI_WINDOW &&
           cl_window_at(1299) == CL_WIFI_WINDOW && cl_window_at(1300) == CL_GUARD_WINDOW &&
           cl_window_at(1399) == CL_GUARD_WINDOW && cl_window_at(1400) == CL_REPORT_WINDOW &&
           cl_window_at(1999) == CL_REPORT_WINDOW);
    assert(!cl_master_scan_fits(99, 125, 75));
    assert(cl_master_scan_fits(100, 125, 75));
    assert(cl_master_scan_fits(1100, 125, 75));
    assert(!cl_master_scan_fits(1101, 125, 75));
    assert(!cl_master_scan_fits(1300, 0, 0));
    for (uint8_t node = 1; node <= 3; node++) {
        bool seen[12] = {0};
        unsigned visits[12] = {0};
        for (unsigned step = 0; step < 17; step++) {
            uint8_t channel = cl_scan_channel(node, step);
            assert(channel >= 1 && channel <= 11);
            seen[channel] = true;
            visits[channel]++;
        }
        for (unsigned channel = 1; channel <= 11; channel++) assert(seen[channel]);
        assert(visits[1] == 3 && visits[6] == 3 && visits[11] == 3);
        for (unsigned channel = 2; channel <= 10; channel++)
            if (channel != 6) assert(visits[channel] == 1);
    }
    for (uint8_t mask = 1; mask <= CL_2G_NODE_MASK; mask++) {
        for (uint8_t node = 1; node <= 3; node++) {
            if (!(mask & (1u << (node - 1)))) continue;
            bool seen[12] = {0};
            for (unsigned step = 0; step < 17; step++)
                seen[cl_scan_channel_mask(node, step, mask)] = true;
            for (unsigned channel = 1; channel <= 11; channel++) assert(seen[channel]);
        }
        for (unsigned step = 0; step < 17; step++) {
            uint8_t channels[3] = {0};
            for (uint8_t node = 1; node <= 3; node++)
                if (mask & (1u << (node - 1)))
                    channels[node - 1] = cl_scan_channel_mask(node, step, mask);
            for (unsigned a = 0; a < 3; a++)
                for (unsigned b = a + 1; b < 3; b++)
                    assert(!channels[a] || !channels[b] || channels[a] != channels[b]);
        }
    }
    static const uint8_t channels_5g[] = {36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108,
                                          112, 116, 132, 136, 140, 144, 149, 153, 157, 161, 165};
    for (unsigned step = 0; step < sizeof(channels_5g); step++)
        assert(cl_scan_channel(4, step) == channels_5g[step]);
    assert(cl_scan_channel(0, 0) == CL_HOME && cl_scan_channel(5, 0) == CL_HOME);
    /* Deterministic malformed-frame corpus, including authenticated invalid headers. */
    uint32_t rng = 0x749a2345;
    for (unsigned trial = 0; trial < 100000; trial++) {
        for (size_t i = 0; i < sizeof(mutated); i++) {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            mutated[i] = (uint8_t)rng;
        }
        size_t size = trial % 241;
        (void)cl_decode(mutated, size, key, mac, &out);
    }
    m = (cl_msg){.type = CL_HELLO, .node = 1, .cluster = 1, .seq = 1, .boot = 1};
    n = cl_encode(&m, key, mac, buf);
    assert(n == 64);
    buf[3] = 255;
    assert(mac(key, buf, n - 16, buf + n - 16));
    assert(!cl_decode(buf, n, key, mac, &out));
    cl_peer_state peer = {0};
    cl_msg hello = {.type = CL_HELLO, .node = 1, .cluster = 1, .seq = 1, .boot = 10, .length = 8};
    cl_put64(hello.payload, 99);
    assert(cl_peer_hello(&peer, &hello, 100));
    assert(!cl_peer_hello(&peer, &hello, 101));
    hello.seq = 2;
    hello.length = CL_HELLO_HEALTH_BYTES;
    for (unsigned i = 0; i < 5; i++) cl_put32(hello.payload + 8 + i * 4, 10 + i);
    cl_node_health health;
    assert(cl_peer_hello(&peer, &hello, 101));
    assert(cl_hello_health(&hello, &health));
    assert(health.beacons == 10 && health.queue_drops == 11 && health.send_errors == 12 &&
           health.discarded == 13 && health.retries == 14);
    hello.length = CL_HELLO_BASE_BYTES;
    cl_msg batch = {.type = CL_BATCH,
                    .node = 1,
                    .cluster = 1,
                    .seq = 2,
                    .boot = 10,
                    .session = 100,
                    .length = 16};
    assert(cl_peer_batch(&peer, &batch) == 1);
    assert(cl_peer_batch(&peer, &batch) == 2);
    batch.seq = 1;
    assert(!cl_peer_batch(&peer, &batch));
    batch.seq = 2;
    hello.boot = 11;
    assert(cl_peer_hello(&peer, &hello, 200));
    assert(!cl_peer_batch(&peer, &batch));
    /* Replay old HELLO may disrupt liveness, but cannot reopen its old session. */
    hello.boot = 10;
    assert(cl_peer_hello(&peer, &hello, 300));
    assert(!cl_peer_batch(&peer, &batch));
    cl_msg sync = {.type = CL_SYNC, .node = 1, .seq = 5, .boot = 50, .session = 300, .length = 16};
    cl_put64(sync.payload, 10);
    cl_put64(sync.payload + 8, 99);
    assert(cl_sync_matches(&sync, 10, 99, 50, 4));
    assert(!cl_sync_matches(&sync, 10, 99, 50, 5));
    assert(!cl_sync_matches(&sync, 10, 100, 50, 4));
    assert(!cl_sync_matches(&sync, 11, 99, 50, 4));
    assert(!cl_sync_matches(&sync, 10, 0, 50, 4));
    unsigned total_new = 0, total_duplicate = 0;
    for (unsigned node = 1; node <= 4; node++) {
        cl_peer_state state = {0};
        hello =
            (cl_msg){.type = CL_HELLO, .node = (uint8_t)node, .seq = 1, .boot = node, .length = 8};
        cl_put64(hello.payload, 100 + node);
        assert(cl_peer_hello(&state, &hello, 1000 + node));
        for (unsigned seq = 2; seq < 10002; seq++) {
            batch = (cl_msg){.type = CL_BATCH,
                             .node = (uint8_t)node,
                             .boot = node,
                             .session = 1000 + node,
                             .seq = seq,
                             .length = 16};
            cl_put32(batch.payload, seq);
            n = cl_encode(&batch, key, mac, buf);
            assert(n);
            /* Skip the first attempt for deterministic injected loss, then retry identical bytes.
             */
            unsigned first = (seq % 5 == 0) ? 1 : 0;
            bool ack = false;
            for (unsigned attempt = 0; attempt < 3 && !ack; attempt++) {
                if (attempt < first)
                    continue;
                assert(cl_decode(buf, n, key, mac, &out));
                unsigned result = cl_peer_batch(&state, &out);
                assert(result);
                total_new += result == 1;
                total_duplicate += result == 2;
                ack = !(seq % 3 == 0 && attempt == first); /* lose first ACK on every third batch */
            }
            assert(ack);
        }
    }
    assert(total_new == 40000 && total_duplicate > 0);
    printf("PASS four-peer receipt-state simulation: %u unique batches, %u duplicate retries, "
           "injected frame/ACK loss\n",
           total_new, total_duplicate);
    puts("PASS protocol: max frame, serialization, authentication, tamper/truncation, invalid "
         "fields, replay order, schedule, 100000 malformed frames, reboot/session replay, "
         "duplicate batch, sync challenge");
}
