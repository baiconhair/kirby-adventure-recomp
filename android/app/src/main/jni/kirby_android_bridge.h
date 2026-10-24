#pragma once
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void    kirby_android_frame_sync(void);
uint8_t kirby_android_read_buttons(void);

#ifdef __cplusplus
}
#endif
