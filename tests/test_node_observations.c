#include "observations.h"
#include "node_led.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    assert(cl_obs_retry_deadline(12345999, 5000) == 12346000);
    assert(cl_obs_retry_deadline(12345999, 0) == 17346000);
    assert(cl_obs_retry_deadline(4294967300000LL, 4999) == 4294967302000LL);
    assert(node_led_pattern(0, NODE_LED_WAITING));
    assert(!node_led_pattern(120, NODE_LED_WAITING));
    assert(node_led_pattern(0, NODE_LED_ONLINE));
    assert(!node_led_pattern(0, NODE_LED_TX));
    assert(node_led_pattern(0, NODE_LED_LOST));
    assert(!node_led_pattern(100, NODE_LED_LOST));
    assert(node_led_pattern(200, NODE_LED_LOST));
    assert(!node_led_pattern(300, NODE_LED_LOST));
    assert(node_led_pattern(0, NODE_LED_ERROR));
    assert(!node_led_pattern(100, NODE_LED_ERROR));
    cl_observation src[3] = {
        {.bssid={2,3,4,5,6,7},.channel=36,.rssi=-63,.ssid_len=4,.auth=255,
         .ssid={'a',',','"',0},.seen_ms=0xfffffff0},
        {.bssid={4,3,4,5,6,7},.channel=1,.rssi=-1,.ssid_len=0,.auth=0},
        {.bssid={6,3,4,5,6,7},.channel=11,.rssi=-127,.ssid_len=32,.auth=255}
    }, dst[3];
    memset(src[2].ssid,'x',32);
    uint8_t wire[CL_MAX_PAYLOAD];
    size_t n=cl_obs_encode(wire,src,3);
    assert(n==140 && n<=CL_MAX_PAYLOAD);
    assert(cl_obs_decode(wire,n,dst)==3);
    cl_peer_state peer={.boot=3,.session=4};
    cl_msg batch={.type=CL_BATCH,.node=1,.seq=1,.boot=3,.session=4,.length=n};
    memcpy(batch.payload,wire,n);
    assert(cl_peer_batch(&peer,&batch)==1);
    assert(cl_peer_batch(&peer,&batch)==2);
    batch.seq=2; batch.payload[0]=0;
    assert(cl_peer_batch(&peer,&batch)==0 && peer.batch_seq==1);
    for (unsigned i=0;i<3;i++) {
        assert(!memcmp(src[i].bssid,dst[i].bssid,6));
        assert(!memcmp(src[i].ssid,dst[i].ssid,src[i].ssid_len));
        assert(src[i].seen_ms==dst[i].seen_ms && src[i].rssi==dst[i].rssi);
    }
    for (size_t size=0;size<n;size++) assert(!cl_obs_decode(wire,size,dst));
    assert(!cl_obs_decode(wire,n+1,dst));
    wire[10]=33; assert(!cl_obs_decode(wire,n,dst));
    assert(!cl_obs_encode(wire,src,4));
    uint8_t beacon[80]={0x80};
    memcpy(beacon+16,src[0].bssid,6);
    beacon[34]=0x10; beacon[36]=0; beacon[37]=4;
    memcpy(beacon+38,"test",4);
    cl_observation o={.channel=6,.rssi=-50};
    assert(cl_obs_ap(beacon,42,&o) && o.auth==255 && o.ssid_len==4);
    beacon[0]=0x50;
    assert(cl_obs_ap(beacon,42,&o) && o.auth==255 && o.ssid_len==4);
    beacon[0]=0x40; assert(!cl_obs_ap(beacon,42,&o));
    beacon[0]=0x80;
    assert(!cl_obs_ap(beacon,41,&o));
    assert(!cl_obs_ap(beacon,43,&o));
    beacon[37]=33; assert(!cl_obs_ap(beacon,71,&o));
    beacon[37]=0; beacon[34]=0;
    assert(cl_obs_ap(beacon,38,&o) && o.auth==0 && !o.ssid_len);
    beacon[16]=1; assert(!cl_obs_ap(beacon,38,&o));
    uint32_t rng=0x12345678;
    for (unsigned t=0;t<100000;t++) {
        for (unsigned i=0;i<sizeof(wire);i++) {
            rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; wire[i]=(uint8_t)rng;
        }
        cl_obs_decode(wire,t%sizeof(wire),dst);
        cl_obs_ap(wire,t%sizeof(wire),&o);
    }
    puts("Node observations: codec, malformed beacon and 100k fuzz cases passed");
}
