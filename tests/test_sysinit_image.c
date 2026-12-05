#include "vms_sysinit_image.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"image span line %d: %s\n",__LINE__,#x);return 1;} } while(0)
static void put16(uint8_t *p,uint16_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
static void put32(uint8_t *p,uint32_t x){put16(p,(uint16_t)x);put16(p+2,(uint16_t)(x>>16));}
static void segment(uint8_t *p,uint32_t offset,uint32_t bytes,uint32_t memory){
    put32(p,1);put32(p+4,offset);put32(p+16,bytes);put32(p+20,memory);
}
int main(void){
    uint8_t h[512]={0};h[0]=0x7f;h[1]='E';h[2]='L';h[3]='F';h[4]=h[5]=h[6]=1;
    put16(h+16,2);put16(h+18,3);put32(h+20,1);put32(h+28,52);
    put16(h+40,52);put16(h+42,32);put16(h+44,2);
    segment(h+52,4096,1024,1024);segment(h+84,8192,700,900);
    uint32_t start=99,last=99;
    CHECK(port_sip_native_image_span(h,40,&start,&last)==PORT_SIP_IMAGE_OK);
    CHECK(start==8&&last==18);
    segment(h+52,0,1024,1024);
    CHECK(port_sip_native_image_span(h,40,&start,&last)==PORT_SIP_IMAGE_OK);
    CHECK(start==0&&last==18);
    start=123;last=456;segment(h+52,513,1024,1024);
    CHECK(port_sip_native_image_span(h,40,&start,&last)==PORT_SIP_IMAGE_BAD);
    CHECK(start==123&&last==456);
    segment(h+52,4096,1024,1023);
    CHECK(port_sip_native_image_span(h,40,&start,&last)==PORT_SIP_IMAGE_BAD);
    segment(h+52,4096,1024,1024);segment(h+84,8192,700,900);
    CHECK(port_sip_native_image_span(h,17,&start,&last)==PORT_SIP_IMAGE_BAD);
    put32(h+28,500);
    CHECK(port_sip_native_image_span(h,40,&start,&last)==PORT_SIP_IMAGE_BAD);
    put32(h+28,52);put32(h+52,0);put32(h+84,0);
    CHECK(port_sip_native_image_span(h,40,&start,&last)==PORT_SIP_IMAGE_BAD);
    CHECK(start==123&&last==456);
    puts("native SYSINIT ELF image span checks PASS");return 0;
}
