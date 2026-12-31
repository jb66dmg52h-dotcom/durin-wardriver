#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>
static int failWrite, failSync;
static ssize_t faultWrite(int fd, const void *buf, size_t len) {
    if (--failWrite == 0)
        return write(fd, buf, len / 2);
    return write(fd, buf, len);
}
static int faultSync(int fd) {
    if (--failSync == 0) {
        errno = EIO;
        return -1;
    }
    return fsync(fd);
}
#define write faultWrite
#define fsync faultSync
#include "../firmware/adv-wardriver/src/node_journal.cpp"
#undef write
#undef fsync

int main() {
    uint8_t ack[2]={CL_DELIVERY_VERSION,CL_QUEUED};
    assert(!cl_delivery_ack(ack,1));
    assert(cl_delivery_ack(ack,2));
    assert(!cl_terminal(CL_QUEUED) && cl_retry_delay_ms(CL_QUEUED)==10000);
    for(uint8_t code=CL_NO_POSITION;code<=CL_INACTIVE;++code)
        assert(!cl_terminal(code) && cl_retry_delay_ms(code)>20);
    assert(cl_terminal(CL_SAVED) && cl_terminal(CL_DUPLICATE));
    assert(!cl_position_expired(359999, 0));
    assert(cl_position_expired(360000, 0));
    const char *base = getenv("TEST_TMPDIR");
    assert(base);
    for (int failure = 0; failure < 8; ++failure) {
        std::string dir = std::string(base) + "/case" + std::to_string(failure);
        NodeWrite j = {};
        j.node = 5;
        j.boot = 37;
        j.seq = 8;
        j.drive = 1;
        j.result = CL_QUEUED;
        strcpy(j.row, "first row\r\n");
        failWrite = failure <= 4 ? failure : 0;
        failSync = failure > 4 ? failure - 4 : 0;
        auto r = persistNodeRow(dir.c_str(), j);
        if (failure)
            assert(r == CL_SD_ERROR);
        else
            assert(r == CL_SAVED);
        failWrite = failSync = 0;
        r = persistNodeRow(dir.c_str(), j);
        assert(r == CL_SAVED || r == CL_DUPLICATE);
        assert(persistNodeRow(dir.c_str(), j) == CL_DUPLICATE);
        assert(recoverNodeWrites(dir.c_str()));
        j.seq++;
        j.result = CL_NO_POSITION;
        assert(persistNodeRow(dir.c_str(), j) == CL_NO_POSITION);
        j.result = CL_QUEUED;
        strcpy(j.row, "second row\r\n");
        assert(persistNodeRow(dir.c_str(), j) == CL_SAVED);
        std::ifstream in(dir + "/CL00000001.CSV", std::ios::binary);
        std::string bytes((std::istreambuf_iterator<char>(in)), {});
        assert(bytes == std::string(headers) + "first row\r\nsecond row\r\n");
        assert(rename((dir + "/CL00000001.CSV").c_str(), (dir + "/rolled.CSV").c_str()) == 0);
        assert(persistNodeRow(dir.c_str(), j) == CL_DUPLICATE);
    }
    puts("Node writer: queued lease, terminal ACK, duplicate retry and torn-write recovery passed");
}
