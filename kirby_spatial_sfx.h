#pragma once

void kirby_spatial_sfx_init(void);
void kirby_spatial_sfx_reset(void);

void kirby_spatial_sfx_set_enabled(int enabled);
int  kirby_spatial_sfx_is_enabled(void);

void kirby_spatial_sfx_set_width(int width_pct);
int  kirby_spatial_sfx_get_width(void);

/* Dispatch hooks invoked from generated/kirby_dispatch.c */
void kirby_spatial_sfx_on_entity_loop_enter(void);
void kirby_spatial_sfx_on_entity_loop_exit(void);
void kirby_spatial_sfx_pre_alloc(void);
void kirby_spatial_sfx_on_slot_init(int slot);
void kirby_spatial_sfx_post_alloc(void);
void kirby_spatial_sfx_post_tick(void);
