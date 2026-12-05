#include "vms_sysinit_image.h"
#include <limits.h>

static uint16_t read16(const uint8_t *p){
    return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));
}
static uint32_t read32(const uint8_t *p){
    return (uint32_t)read16(p)|((uint32_t)read16(p+2)<<16);
}
uint32_t port_sip_native_image_span(const uint8_t header[512],
    uint32_t file_blocks,uint32_t *header_blocks,uint32_t *last_vbn){
    if(!header||!file_blocks||!header_blocks||!last_vbn||
       header[0]!=0x7fu||header[1]!='E'||header[2]!='L'||header[3]!='F'||
       header[4]!=1u||header[5]!=1u||header[6]!=1u||
       read16(header+16)!=2u||read16(header+18)!=3u||
       read32(header+20)!=1u||read16(header+40)!=52u||
       read16(header+42)!=32u)
        return PORT_SIP_IMAGE_BAD;
    const uint32_t table=read32(header+28);
    const uint32_t count=read16(header+44);
    if(!count||count>8u||table<52u||table>512u-count*32u)
        return PORT_SIP_IMAGE_BAD;
    uint32_t first=UINT32_MAX,last=0u;
    for(uint32_t i=0u;i<count;i++){
        const uint8_t *program=header+table+i*32u;
        if(read32(program)!=1u)continue;
        const uint32_t offset=read32(program+4),bytes=read32(program+16);
        if(bytes>read32(program+20))return PORT_SIP_IMAGE_BAD;
        if(!bytes)continue;
        if((offset&511u)||offset>UINT32_MAX-bytes||
           (uint64_t)offset+bytes>(uint64_t)file_blocks*512u)
            return PORT_SIP_IMAGE_BAD;
        if(offset<first)first=offset;
        const uint32_t end=offset+bytes;
        const uint32_t end_vbn=(end/512u)+((end%512u)!=0u);
        if(end_vbn>last)last=end_vbn;
    }
    if(first==UINT32_MAX||first/512u>=last)return PORT_SIP_IMAGE_BAD;
    *header_blocks=first/512u;
    *last_vbn=last;
    return PORT_SIP_IMAGE_OK;
}
