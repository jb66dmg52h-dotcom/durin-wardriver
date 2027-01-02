#include "node_writer.h"
#include <errno.h>
#include <esp_crc.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr char headers[] = "WigleWifi-1.6,appRelease=ADVWardriver,model=M5Stack Cardputer "
                           "ADV,release=0.1,device=ADVWardriver,display=ST7789,board=ESP32-S3,"
                           "brand=M5Stack,star=Sol,body=3,subBody=0\r\n"
                           "MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,"
                           "CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\r\n";
// Checkpoint records occupy separate sectors. The old valid slot survives a
// short write to its replacement. Only the writer task advances these files.
constexpr off_t slotSize=4096;
struct Receipt { uint32_t generation,seq,crc; };
struct Intent {
    uint64_t boot;
    uint32_t generation,seq,drive,offset;
    uint8_t node;
    char row[320];
    uint32_t crc;
};
template<typename T> uint32_t checksum(const T &s) {
    return esp_crc32_le(0,reinterpret_cast<const uint8_t *>(&s),offsetof(T,crc));
}
template<typename T> bool load(const char *path,T &latest) {
    int fd=open(path,O_RDONLY);
    if(fd<0) return errno==ENOENT;
    bool ok=true;
    for(unsigned i=0;i<2;++i) {
        T slot{};
        if(lseek(fd,i*slotSize,SEEK_SET)<0) { ok=false; break; }
        ssize_t size=read(fd,&slot,sizeof(slot));
        if(size<0) { ok=false; break; }
        if(size==sizeof(slot) && slot.generation && slot.crc==checksum(slot) &&
           slot.generation>latest.generation) latest=slot;
    }
    return close(fd)==0 && ok;
}
template<typename T> bool checkpoint(const char *path,T &record) {
    static_assert(sizeof(T)<slotSize,"checkpoint must fit a slot");
    ++record.generation;
    record.crc=checksum(record);
    int fd=open(path,O_CREAT|O_RDWR,0666);
    if(fd<0) return false;
    off_t offset=((record.generation-1)%2)*slotSize;
    bool ok=lseek(fd,offset,SEEK_SET)==offset &&
        write(fd,&record,sizeof(record))==sizeof(record) && fsync(fd)==0;
    return close(fd)==0 && ok;
}
void receiptPath(char (&path)[256],const char *dir,uint8_t node,uint64_t boot) {
    // One two-slot receipt journal per node boot. It is intentionally retained
    // across master reboot and CSV rollover so a lost SAVED ACK remains safe.
    snprintf(path,sizeof(path),"%s/N%u_%016llx.ACK",dir,node,(unsigned long long)boot);
}
void csvPath(char (&path)[256],const char *dir,uint32_t drive) {
    snprintf(path,sizeof(path),"%s/CL%08lx.CSV",dir,(unsigned long)drive);
}
bool finishIntent(const char *dir,const Intent &intent,bool &recovered,
                  const Receipt *known=nullptr,NodeFault *fault=nullptr) {
    if(!intent.generation) return true;
    char ackPath[256],path[256];
    receiptPath(ackPath,dir,intent.node,intent.boot);
    Receipt receipt{};
    // Only the writer advances receipts. A receipt just read for this
    // exact job remains current while we checkpoint its intent.
    if(known) receipt=*known;
    else if(!load(ackPath,receipt)) return false;
    if(receipt.generation && receipt.seq>=intent.seq) return true;
    if(fault) *fault=NodeFault::Row;
    csvPath(path,dir,intent.drive);
    bool first=intent.offset==sizeof(headers)-1;
    int fd=open(path,O_RDWR|(first?O_CREAT:0),0666);
    if(fd<0) return false;
    struct stat st{};
    const off_t position=static_cast<off_t>(intent.offset);
    bool ok=position>=0 && fstat(fd,&st)==0 && (first || st.st_size>=position);
    size_t len=strnlen(intent.row,sizeof(intent.row));
    if(first && ok) ok=write(fd,headers,sizeof(headers)-1)==sizeof(headers)-1;
    ok=ok && len && len<sizeof(intent.row) && lseek(fd,position,SEEK_SET)==position &&
        write(fd,intent.row,len)==(ssize_t)len && fsync(fd)==0;
    if(close(fd)!=0 || !ok) return false;
    receipt.seq=intent.seq;
    if(fault) *fault=NodeFault::Confirm;
    recovered=checkpoint(ackPath,receipt);
    if(recovered && fault) *fault=NodeFault::None;
    return recovered;
}
}
bool recoverNodeWrites(const char *dir) {
    char path[256];
    snprintf(path,sizeof(path),"%s/DURIN.WAL",dir);
    Intent last{};
    bool recovered=false;
    return load(path,last) && finishIntent(dir,last,recovered);
}
NodeResult persistNodeRow(const char *dir,NodeWrite &j,JournalStamp *last) {
    // Idle packets have no data to save. Do not contend with the operator
    // browsing files or checking storage while the trip is stopped.
    if(j.result==CL_INACTIVE || j.result==CL_SD_ERROR) return (NodeResult)j.result;
    auto fail=[&](NodeFault fault) {
        j.fault=fault;
        if(last) *last={};
        return CL_SD_ERROR;
    };
    j.fault=NodeFault::None;
    const bool warm=last && last->generation && last->drive==j.drive;
    if(!warm && mkdir(dir,0777) && errno!=EEXIST) return fail(NodeFault::Directory);
    char journal[256],path[256];
    snprintf(journal,sizeof(journal),"%s/DURIN.WAL",dir);
    Intent intent{};
    bool recovered=false;
    if(!load(journal,intent)) return fail(NodeFault::Recovery);
    // Read the actual WAL every time. Skip only the preceding receipt
    // lookup when this writer has just synced that exact intent and ACK.
    if(!warm || intent.drive!=last->drive || intent.generation!=last->generation ||
       intent.crc!=last->crc) {
        if(!finishIntent(dir,intent,recovered)) return fail(NodeFault::Recovery);
        if(last) *last={};
    }
    if(recovered && intent.node==j.node && intent.boot==j.boot && intent.seq==j.seq) return CL_SAVED;
    receiptPath(path,dir,j.node,j.boot);
    Receipt receipt{};
    if(!load(path,receipt)) return fail(NodeFault::Receipt);
    if(receipt.generation && j.seq<=receipt.seq) return CL_DUPLICATE;
    if(j.result==CL_DUPLICATE) {
        receipt.seq=j.seq;
        return checkpoint(path,receipt)?CL_DUPLICATE:fail(NodeFault::Confirm);
    }
    if(j.result!=CL_QUEUED) return (NodeResult)j.result;
    csvPath(path,dir,j.drive);
    struct stat st{};
    if(stat(path,&st)!=0 && errno!=ENOENT) return fail(NodeFault::Size);
    intent.offset=st.st_size ? st.st_size : sizeof(headers)-1;
    intent.boot=j.boot; intent.node=j.node; intent.seq=j.seq; intent.drive=j.drive;
    memcpy(intent.row,j.row,sizeof(intent.row));
    if(!checkpoint(journal,intent)) return fail(NodeFault::Intent);
    if(!finishIntent(dir,intent,recovered,&receipt,&j.fault)) return fail(j.fault);
    if(last) *last={intent.drive,intent.generation,intent.crc};
    return CL_SAVED;
}
