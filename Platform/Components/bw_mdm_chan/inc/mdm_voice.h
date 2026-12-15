/* 语音业务帧格式；共享环和缓存操作仅在内部头声明。 */
#ifndef MDM_VOICE_H
#define MDM_VOICE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MDM_VOICE_HDR_SIZE 16u
#define MDM_VOICE_MAX_PAYLOAD 112u
#define MDM_VOICE_FLAG_MARKER (1u << 0)
#define MDM_VOICE_FLAG_SID (1u << 1)

/* ---- 语音编码类型 ---- */
typedef enum
{
    MDM_VOICE_CODEC_AMR_NB = 0,
    MDM_VOICE_CODEC_AMR_WB = 1
} mdm_voice_codec_e;

/* ---- 16B 语音帧头（随 AMR 裸帧同槽发送） ---- */
typedef struct
{
    uint32_t timestamp;
    uint16_t seq;
    uint8_t  codec;
    uint8_t  frame_type;
    uint16_t payload_len;
    uint16_t flags;
    uint32_t call_id;
} mdm_voice_hdr_t;


#ifdef __cplusplus
}
#endif
#endif /* MDM_VOICE_H */
