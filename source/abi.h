#pragma once

// deko3d Shader ABI

#define DK_NUM_UNIFORM_BUFS     16
#define DK_NUM_STORAGE_BUFS     16
#define DK_NUM_TEXTURE_BINDINGS 32
#define DK_NUM_IMAGE_BINDINGS   8

#define DK_UNIFORM_BUF_ALIGNMENT 0x100
#define UAM_STORAGE_BUF_ALIGNMENT 0x10

#define UAM_DRIVER_CBUF      0
#define UAM_DATA_CBUF        1
#define UAM_FIRST_USER_CBUF  2

#define UAM_BUF_DESC_SIZE    0x10
#define UAM_PER_STAGE_SIZE   0x1A0

#define UAM_GFX_BASE_VERTEX_OFFSET   0x000
#define UAM_GFX_BASE_INSTANCE_OFFSET 0x004
#define UAM_GFX_DRAW_ID_OFFSET       0x008
#define UAM_GFX_RES_BASE(_stage)     (0x010 + (_stage)*UAM_PER_STAGE_SIZE)

#define UAM_CS_CTA_SIZE_OFFSET           0x000
#define UAM_CS_GRID_SIZE_OFFSET          0x00C
#define UAM_CS_UNIFORM_ADDR_OFFSET(_id)  (0x020 + (_id)*8)
#define UAM_CS_RES_BASE                  0x0A0

#define UAM_TEXTURE_HANDLE_OFFSET(_id)   ((_id)*4)
#define UAM_IMAGE_HANDLE_OFFSET(_id)     (0x080 + (_id)*4)
#define UAM_STORAGE_DESC_OFFSET(_id)     (0x0A0 + (_id)*UAM_BUF_DESC_SIZE)

#define UAM_CS_NUM_UBO_CBUFS 6
