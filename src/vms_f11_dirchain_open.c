#include "vms_f11_chain.h"

/* Resolve a directory through its complete checked FH2 chain. */
static uint32_t lookup_chain(const struct port_f11_boot_volume *volume,
    const uint8_t header[512],const struct port_dq_dir_fid *directory,
    const char *name,size_t length,uint16_t version,
    struct port_dq_dir_fid *found,uint32_t *found_vbn){
    const uint32_t eof=((uint32_t)port_dq_index_word(header,28u)<<16)|
                       port_dq_index_word(header,30u);
    const uint32_t first_free=port_dq_index_word(header,32u);
    if(!eof||first_free>=512u)return PORT_F11_PATH_HEADER;
    const uint32_t used=eof-(first_free==0u);
    if(!used)return PORT_F11_PATH_MISSING;
    if(used>volume->max_directory_vbn)return PORT_F11_PATH_MAP;
    struct port_f11_chain chain={0};
    const uint32_t collected=port_f11_chain_collect(volume,directory,&chain);
    if(collected==PORT_F11_CHAIN_IO)return PORT_F11_PATH_IO;
    if(collected==PORT_F11_CHAIN_HEADER)return PORT_F11_PATH_HEADER;
    if(collected!=PORT_F11_CHAIN_OK||used>chain.blocks)return PORT_F11_PATH_MAP;
    for(uint32_t vbn=1u;vbn<=used;vbn++){
        uint32_t lbn=0u;
        if(port_f11_chain_lbn(&chain,vbn,&lbn)!=PORT_F11_CHAIN_OK)
            return PORT_F11_PATH_MAP;
        uint8_t block[512];
        if(volume->read_sector(volume->context,lbn,block)!=PORT_DQ_DIR_OK)
            return PORT_F11_PATH_IO;
        struct port_dq_dir_fid result={0};
        const uint32_t status=version?
            port_dq_dir_find(block,name,length,version,&result):
            port_dq_dir_find_latest(block,name,length,&result);
        if(status==PORT_DQ_DIR_OK){
            *found=result;
            *found_vbn=vbn;
            return PORT_F11_PATH_OK;
        }
        if(status!=PORT_DQ_DIR_NOT_FOUND)return PORT_F11_PATH_MAP;
    }
    return PORT_F11_PATH_MISSING;
}

uint32_t port_f11_boot_open_chain(const struct port_f11_boot_volume *volume,
    const char *directory,size_t dir_len,const char *file,size_t file_len,
    uint16_t version,struct port_f11_boot_file *out){
    if(!volume||!volume->home||!volume->index||!volume->mfd||
       !volume->read_sector||!out||!volume->max_directory_vbn||
       volume->max_directory_vbn>65535u||
       port_f11_boot_validate_name(directory,dir_len)!=PORT_F11_PATH_OK||
       port_f11_boot_validate_name(file,file_len)!=PORT_F11_PATH_OK)
        return PORT_F11_PATH_BAD;
    const struct port_dq_dir_fid root={4u,4u,0u};
    if(port_dq_dir_validate_header(volume->mfd,&root)!=PORT_DQ_DIR_OK)
        return PORT_F11_PATH_HEADER;
    struct port_f11_boot_file result={0};
    uint8_t header[512];
    uint32_t status=lookup_chain(volume,volume->mfd,&root,directory,dir_len,1u,
                                  &result.directory,&result.directory_vbn);
    if(status!=PORT_F11_PATH_OK)return status;
    status=port_f11_boot_header(volume,&result.directory,
                                &result.directory_header_lbn,header);
    if(status!=PORT_F11_PATH_OK)return status;
    if(port_dq_dir_validate_header(header,&result.directory)!=PORT_DQ_DIR_OK)
        return PORT_F11_PATH_HEADER;
    status=lookup_chain(volume,header,&result.directory,file,file_len,version,
                        &result.file,&result.file_vbn);
    if(status!=PORT_F11_PATH_OK)return status;
    status=port_f11_boot_header(volume,&result.file,&result.file_header_lbn,
                                result.header);
    if(status!=PORT_F11_PATH_OK)return status;
    *out=result;
    return PORT_F11_PATH_OK;
}
