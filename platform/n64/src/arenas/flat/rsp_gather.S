/* Build this overlay with the shared decoder and its selected DMA kernel. */
#define KI_RSP_STAGE_FAST 1
#define KI_RSP_DOUBLE_READ_BUFFER 1
#include "platform/n64/src/arenas/flat/rsp_stage_decode_base.inc"
#include "platform/n64/src/arenas/flat/rsp_gather_pipeline.inc"
