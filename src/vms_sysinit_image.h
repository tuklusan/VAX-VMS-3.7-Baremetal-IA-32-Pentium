#ifndef VMS_SYSINIT_IMAGE_H
#define VMS_SYSINIT_IMAGE_H
#include <stdint.h>
/* Derive the file-backed load span of a native ELF32 IA-32 image.
 * The caller must still interpret the program headers when mapping it. */
enum { PORT_SIP_IMAGE_OK=1u, PORT_SIP_IMAGE_BAD=2u };
uint32_t port_sip_native_image_span(const uint8_t header[512],
    uint32_t file_blocks,uint32_t *header_blocks,uint32_t *last_vbn);
#endif
