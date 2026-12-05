#include "vms_boot_files11.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"directory chain line %d: %s\n",__LINE__,#x);return 1;} } while(0)
struct disk {FILE *file;uint32_t fail_lbn;};
static uint32_t disk_read(void *context,uint32_t mode,uint32_t function,
                          uint32_t lbn,uint32_t bytes,void *output){
    struct disk *disk=context;
    if(mode||function!=1u||bytes!=512u||!output||lbn==disk->fail_lbn||
       fseek(disk->file,(long)lbn*512L,SEEK_SET)||
       fread(output,1,512u,disk->file)!=512u)return 0u;
    return 1u;
}
static int block(FILE *file,uint32_t lbn,uint8_t *data,int write){
    return !fseek(file,(long)lbn*512L,SEEK_SET)&&
        (write?fwrite(data,1,512u,file):fread(data,1,512u,file))==512u;
}
static uint16_t get16(const uint8_t *p){return (uint16_t)(p[0]|((uint16_t)p[1]<<8));}
static void put16(uint8_t *p,uint16_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
static void checksum(uint8_t *header){
    uint16_t sum=0u;
    for(unsigned i=0;i<510u;i+=2u)sum=(uint16_t)(sum+get16(header+i));
    put16(header+510u,sum);
}
static int make_directory(FILE *file,int extension){
    uint8_t primary[512],first[512],second[512]={0},map[512],index[512];
    if(!block(file,22u,primary,0)||get16(primary+8u)!=10u||
       !block(file,30u,first,0)||!block(file,25u,map,0)||
       !block(file,12u,index,0))return 0;
    unsigned at=0u;
    while(at+2u<512u){
        uint16_t size=get16(first+at);
        if(size==0xffffu||size<12u||at+size+2u>512u)return 0;
        if(first[at+5u]==7u&&!memcmp(first+at+6u,"SYS.EXE",7u)){
            memcpy(second,first+at,size+2u);put16(second+size+2u,0xffffu);
            memmove(first+at,first+at+size+2u,512u-at-size-2u);
            break;
        }
        at+=size+2u;
    }
    if(at+2u>=512u)return 0;
    const unsigned bit=2100u/3u;
    if(!(map[bit/8u]&(1u<<(bit%8u))))return 0;
    map[bit/8u]&=(uint8_t)~(1u<<(bit%8u));
    put16(primary+24u,0u);put16(primary+26u,2u);
    put16(primary+28u,0u);put16(primary+30u,3u);put16(primary+32u,0u);
    memset(primary+130u,0,380u);put16(primary+130u,0x4000u);put16(primary+132u,30u);
    if(extension){
        uint8_t extra[512];
        if(!block(file,473u,extra,0))return 0;
        for(unsigned i=0;i<512u;i++)if(extra[i])return 0;
        if(index[13u/8u]&(1u<<(13u%8u)))return 0;
        memcpy(extra,primary,512u);put16(extra+8u,14u);put16(extra+10u,14u);
        put16(extra+14u,0u);put16(extra+16u,0u);put16(extra+18u,0u);
        extra[58u]=2u;put16(extra+130u,0x4000u);put16(extra+132u,2100u);checksum(extra);
        if(!block(file,473u,extra,1))return 0;
        index[13u/8u]|=(uint8_t)(1u<<(13u%8u));
        put16(primary+14u,14u);put16(primary+16u,14u);put16(primary+18u,0u);
        primary[58u]=2u;
    }else{
        primary[58u]=4u;put16(primary+134u,0x4000u);put16(primary+136u,2100u);
    }
    checksum(primary);
    return block(file,22u,primary,1)&&block(file,30u,first,1)&&
           block(file,2100u,second,1)&&block(file,25u,map,1)&&
           block(file,12u,index,1)&&!fflush(file);
}
static int run_case(FILE *original,int extension){
    FILE *file=tmpfile();CHECK(file);CHECK(!fseek(original,0,SEEK_SET));
    uint8_t buffer[4096];size_t n;
    while((n=fread(buffer,1,sizeof buffer,original))!=0u)CHECK(fwrite(buffer,1,n,file)==n);
    CHECK(!ferror(original));CHECK(make_directory(file,extension));
    struct disk disk={file,UINT32_MAX};const struct boo_io_driver io={disk_read,&disk,0u};
    struct port_f11_volume volume;CHECK(port_f11_mount(&io,1u,&volume)==PORT_F11_HOME_OK);
    struct port_f11_fid found={0};
    CHECK(port_f11_find_file(&io,1u,&volume,(struct port_f11_fid){10u,10u,0u},
          "SYS.EXE",1u,&found)==PORT_F11_HOME_OK);
    CHECK(found.number==11u&&found.sequence==11u);
    uint8_t header[512];uint32_t lbn=0u,blocks=0u;
    CHECK(port_f11_open_named_file(&io,1u,&volume,"[SYSEXE]SYS.EXE",
          &found,header,&lbn,&blocks)==PORT_F11_HOME_OK);
    CHECK(found.number==11u&&blocks>0u);
    found=(struct port_f11_fid){55u,56u,57u};disk.fail_lbn=2100u;
    CHECK(port_f11_find_file(&io,1u,&volume,(struct port_f11_fid){10u,10u,0u},
          "SYS.EXE",1u,&found)==PORT_F11_MOUNT_DISK_ERROR);
    CHECK(found.number==55u&&found.sequence==56u&&found.volume==57u);
    if(extension){
        disk.fail_lbn=UINT32_MAX;
        struct port_f11_extent extent[1];
        uint32_t used=77u,total=88u,first=99u;
        CHECK(port_f11_collect_file_extents(&io,1u,&volume,
              (struct port_f11_fid){10u,10u,0u},extent,1u,&used,&total,&first)==
              PORT_F11_FILE_BAD_MAP);
        CHECK(used==77u&&total==88u&&first==99u);
        CHECK(block(file,473u,header,0));
        put16(header+14u,10u);put16(header+16u,10u);checksum(header);
        CHECK(block(file,473u,header,1));CHECK(!fflush(file));
        CHECK(port_f11_find_file(&io,1u,&volume,(struct port_f11_fid){10u,10u,0u},
              "SYS.EXE",1u,&found)==PORT_F11_FILE_BAD_MAP);
        CHECK(found.number==55u&&found.sequence==56u&&found.volume==57u);
    }
    CHECK(!fclose(file));return 0;
}
int main(void){
    FILE *file=fopen("portdisk.img","rb");CHECK(file);
    CHECK(!run_case(file,0));CHECK(!run_case(file,1));CHECK(!fclose(file));
    puts("SYSBOOT fragmented and extension-header directory lookup PASS");return 0;
}
