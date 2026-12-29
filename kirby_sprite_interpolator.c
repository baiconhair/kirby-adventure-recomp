#include "kirby_sprite_interpolator.h"
#include "kirby_wide_actors.h"
#include "kirby_room_state.h"
#include "kirby_ability_colors.h"
#include "nes_runtime.h"
#include "nes_video.h"
#include "mapper.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

static inline int get_oam_screen_x(int slot) {
    return g_ws_oam_sidecar ? (int)g_oam_x16[slot] : (int)g_ppu_oam[slot * 4 + 3];
}

#define SPAWN_FADE_FRAMES       18
#define GHOST_FADE_FRAMES       10
#define BORDER_THRESHOLD_PX     24
#define MAX_CLUSTERS            32
#define MAX_CLUSTER_SPRITES     16
#define MAX_GHOSTS              16
#define DEBUG_SPAWN_FADE        0

typedef struct {
    int     rel_x;
    int     rel_y;
    uint8_t tile;
    uint8_t attr;
    uint8_t pattern[32]; /* Cached 8x8 (16B) or 8x16 (32B) pattern bitmap */
} CachedSprite;

typedef struct {
    int          active;
    int          spawn_age;     /* 0..SPAWN_FADE_FRAMES */
    int          missed_frames; /* Consecutive frames this cluster was not matched */
    int          screen_x;      /* Center screen X */
    int          screen_y;      /* Center screen Y */
    int          world_x;       /* Center world X */
    int          world_y;       /* Center world Y */
    int          last_screen_x;
    int          sprite_count;
    int          is_player_effect;
    CachedSprite sprites[MAX_CLUSTER_SPRITES];
} TrackedCluster;

typedef struct {
    int          active;
    int          age;           /* 0..GHOST_FADE_FRAMES - 1 */
    float        initial_alpha; /* Alpha of cluster when ghost was spawned */
    int          origin_cluster;/* TrackedCluster index that created this ghost */
    int          world_x;
    int          world_y;
    int          sprite_count;
    CachedSprite sprites[MAX_CLUSTER_SPRITES];
} EnemyGhost;

static int            s_enabled = 0;
static TrackedCluster s_tracked[MAX_CLUSTERS];
static EnemyGhost     s_ghosts[MAX_GHOSTS];
static float          s_slot_alpha[64];
static uint16_t       s_prev_room_id = 0xFFFF;
static uint8_t        s_prev_num_screens = 0;
static int            s_first_room_frame = 4;
static uint64_t       s_last_frame_count = 0;

static int            s_kirby_last_x = 128;
static int            s_kirby_last_y = 120;
static int            s_kirby_valid_frames = 0;

static void clear_all_state(void) {
    memset(s_tracked, 0, sizeof(s_tracked));
    memset(s_ghosts, 0, sizeof(s_ghosts));
    for (int s = 0; s < 64; s++) s_slot_alpha[s] = -1.0f;
    s_kirby_last_x = 128;
    s_kirby_last_y = 120;
    s_kirby_valid_frames = 0;
}

void kirby_sprite_interpolator_init(void) {
    clear_all_state();
    s_prev_room_id = 0xFFFF;
    s_prev_num_screens = 0;
    s_first_room_frame = 4;
    s_last_frame_count = 0;
    ppu_renderer_set_sprite_alpha_hook(kirby_sprite_interpolator_get_alpha, NULL);
}

void kirby_sprite_interpolator_set_enabled(int enabled) {
    int next = enabled ? 1 : 0;
    if (next == s_enabled) return;
    s_enabled = next;
    clear_all_state();
    s_prev_room_id = 0xFFFF;
    s_prev_num_screens = 0;
    s_first_room_frame = 4;
    s_last_frame_count = 0;
}

int kirby_sprite_interpolator_is_enabled(void) {
    return s_enabled;
}

static int is_in_stage(void) {
    if (!s_enabled) return 0;
    return kirby_is_in_active_room();
}

static float cluster_current_alpha(const TrackedCluster *tc) {
    int age = tc->spawn_age;
    if (age >= SPAWN_FADE_FRAMES) return 1.0f;
    float u = (float)age / (float)SPAWN_FADE_FRAMES;
    if (u < 0.0f) u = 0.0f;
    if (u > 1.0f) u = 1.0f;
    return u * u * (3.0f - 2.0f * u); /* smoothstep S-curve */
}

static void spawn_ghost_from_cluster(const TrackedCluster *cluster, int origin_cluster, float current_alpha) {
    if (cluster->sprite_count == 0) return;
    if (cluster->is_player_effect) return;

    /* Find an inactive ghost slot or the oldest one */
    int slot = -1;
    int oldest_age = -1;
    int oldest_slot = 0;

    for (int g = 0; g < MAX_GHOSTS; g++) {
        if (!s_ghosts[g].active) {
            slot = g;
            break;
        }
        if (s_ghosts[g].age > oldest_age) {
            oldest_age = s_ghosts[g].age;
            oldest_slot = g;
        }
    }
    if (slot < 0) {
        slot = oldest_slot;
    }

    EnemyGhost *ghost = &s_ghosts[slot];
    ghost->active = 1;
    ghost->age = 0;
    ghost->initial_alpha = current_alpha;
    ghost->origin_cluster = origin_cluster;
    ghost->world_x = cluster->world_x;
    ghost->world_y = cluster->world_y;
    ghost->sprite_count = cluster->sprite_count;
    memcpy(ghost->sprites, cluster->sprites, sizeof(ghost->sprites));
}

void kirby_sprite_interpolator_update(uint64_t frame_count) {
    if (!s_enabled) return;

    int savestate_jump = (s_last_frame_count != 0 &&
                          (frame_count < s_last_frame_count ||
                           (frame_count - s_last_frame_count) > 30));
    s_last_frame_count = frame_count;

    if (!is_in_stage()) {
        clear_all_state();
        s_prev_room_id = 0xFFFF;
        s_prev_num_screens = 0;
        s_first_room_frame = 4;
        return;
    }

    uint16_t room_id = kirby_current_room_id();
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    if (savestate_jump || room_id != s_prev_room_id || num_screens != s_prev_num_screens) {
        clear_all_state();
        s_prev_room_id = room_id;
        s_prev_num_screens = num_screens;
        s_first_room_frame = 4;
        /* Do not return; proceed to process initial frame so initial enemies are fully opaque */
    }

    int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    int cam_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8)) + (int8_t)g_ram[0x01A4];

    extern uint8_t g_render_irq_ppuctrl_before;
    extern int g_render_irq_fired;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;
    const uint8_t *chr = ppu_renderer_get_pre_irq_chr();
    if (!chr) chr = g_chr_ram;
    int spr_tall = (ppuctrl & 0x20) != 0;
    int spr_chr_base = (ppuctrl & 0x08) ? 0x1000 : 0x0000;

    /* 1. Age existing lingering edge ghosts */
    for (int g = 0; g < MAX_GHOSTS; g++) {
        if (s_ghosts[g].active) {
            s_ghosts[g].age++;
            if (s_ghosts[g].age >= GHOST_FADE_FRAMES) {
                s_ghosts[g].active = 0;
            }
        }
    }

    /* 2. Reset slot alphas to exempt (-1.0f) */
    for (int s = 0; s < 64; s++) {
        s_slot_alpha[s] = -1.0f;
    }

    /* 3. Determine Kirby's position for player exemption with persistence.
     * Prefer exact OAM ownership mask (covers Kirby in slots >= 4, e.g.
     * Warp Star, Goal Game, Kirby Dance) with fallback to slots 0..3. */
    uint64_t kirby_mask = kirby_ability_colors_active_mask();
    int kirby_active = 0;
    int kx_min = 999, kx_max = -999;
    int ky_min = 999, ky_max = -999;
    for (int s = 0; s < 64; s++) {
        if (kirby_mask != 0ULL) {
            if (!((kirby_mask >> s) & 1ULL)) continue;
        } else if (s >= 4) {
            break;
        }
        uint8_t y = g_ppu_oam[s * 4 + 0];
        if (y < 0xEF) {
            int sx = get_oam_screen_x(s);
            int sy = (int)y + 1;
            if (!kirby_active) {
                kirby_active = 1;
                kx_min = sx;
                kx_max = sx + 8;
                ky_min = sy;
                ky_max = sy + 16;
            } else if (abs(sx - kx_min) <= 24 && abs(sy - ky_min) <= 24) {
                if (sx < kx_min) kx_min = sx;
                if (sx + 8 > kx_max) kx_max = sx + 8;
                if (sy < ky_min) ky_min = sy;
                if (sy + 16 > ky_max) ky_max = sy + 16;
            }
        }
    }

    if (kirby_active) {
        s_kirby_last_x = (kx_min + kx_max) / 2;
        s_kirby_last_y = (ky_min + ky_max) / 2;
        s_kirby_valid_frames = 10;
    } else if (s_kirby_valid_frames > 0) {
        s_kirby_valid_frames--;
    }

    /* 4. Collect stage enemy/object sprites */
    int stage_slots[64];
    int stage_slot_count = 0;
    extern int g_render_irq_scanline;
    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0) ? (g_render_irq_scanline + 1) : 184;
    for (int s = 0; s < 64; s++) {
        uint8_t spr_y = g_ppu_oam[s * 4 + 0];
        if (spr_y >= 0xEF) continue; /* Inactive / hidden */
        int sy = (int)spr_y + 1;

        /* Exclude HUD region */
        if (sy >= hud_split_y) continue;

        /* Exclude Kirby's body slots (legacy 0..3 plus exact active mask for Warp Star / special scenes) */
        if (s < 4 || ((kirby_mask >> s) & 1ULL)) continue;

        stage_slots[stage_slot_count++] = s;
    }

    /* 5. Group stage sprites into spatial clusters (connected components) */
    typedef struct {
        int count;
        int slots[MAX_CLUSTER_SPRITES];
        int min_x, max_x, min_y, max_y;
        int center_x, center_y;
        int world_x, world_y;
    } TempCluster;

    TempCluster new_clusters[MAX_CLUSTERS];
    int num_new_clusters = 0;
    int visited[64];
    memset(visited, 0, sizeof(visited));
    int slot_to_cluster[64];
    for (int s = 0; s < 64; s++) slot_to_cluster[s] = -1;

    for (int i = 0; i < stage_slot_count; i++) {
        if (visited[i]) continue;
        if (num_new_clusters >= MAX_CLUSTERS) break;

        TempCluster *tc = &new_clusters[num_new_clusters];
        tc->count = 0;
        tc->min_x = 999; tc->max_x = -999;
        tc->min_y = 999; tc->max_y = -999;

        int queue[64];
        int qhead = 0, qtail = 0;
        queue[qtail++] = i;
        visited[i] = 1;

        while (qhead < qtail) {
            int cur_idx = queue[qhead++];
            int slot = stage_slots[cur_idx];
            slot_to_cluster[slot] = num_new_clusters;
            if (tc->count < MAX_CLUSTER_SPRITES) {
                tc->slots[tc->count++] = slot;
            }
            int sx = get_oam_screen_x(slot);
            int sy = (int)g_ppu_oam[slot * 4 + 0] + 1;
            if (sx < tc->min_x) tc->min_x = sx;
            if (sx + 8 > tc->max_x) tc->max_x = sx + 8;
            if (sy < tc->min_y) tc->min_y = sy;
            if (sy + 16 > tc->max_y) tc->max_y = sy + 16;

            for (int j = 0; j < stage_slot_count; j++) {
                if (visited[j]) continue;
                int os = stage_slots[j];
                int osx = get_oam_screen_x(os);
                int osy = (int)g_ppu_oam[os * 4 + 0] + 1;
                if (abs(sx - osx) <= 16 && abs(sy - osy) <= 20) {
                    visited[j] = 1;
                    queue[qtail++] = j;
                }
            }
        }

        tc->center_x = (tc->min_x + tc->max_x) / 2;
        tc->center_y = (tc->min_y + tc->max_y) / 2;
        tc->world_x  = tc->center_x + cam_x;
        tc->world_y  = tc->center_y + cam_y;
        num_new_clusters++;
    }

    /* 6. Greedy matching of new_clusters to s_tracked clusters using Chebyshev max-norm */
    int matched_tracked[MAX_CLUSTERS];
    int matched_new[MAX_CLUSTERS];
    for (int c = 0; c < num_new_clusters; c++) matched_new[c] = -1;
    for (int t = 0; t < MAX_CLUSTERS; t++) matched_tracked[t] = -1;

    while (1) {
        int best_c = -1, best_t = -1;
        int best_dist = 999999;

        for (int c = 0; c < num_new_clusters; c++) {
            if (matched_new[c] != -1) continue;
            TempCluster *tc = &new_clusters[c];

            for (int t = 0; t < MAX_CLUSTERS; t++) {
                if (!s_tracked[t].active || matched_tracked[t] != -1) continue;

                int dwx = abs(tc->world_x - s_tracked[t].world_x);
                int dwy = abs(tc->world_y - s_tracked[t].world_y);
                int dsx = abs(tc->center_x - s_tracked[t].screen_x);
                int dsy = abs(tc->center_y - s_tracked[t].screen_y);

                int max_d_world = (dwx > dwy) ? dwx : dwy;
                int max_d_screen = (dsx > dsy) ? dsx : dsy;
                int d = (max_d_world < max_d_screen) ? max_d_world : max_d_screen;

                int max_dist = (s_tracked[t].missed_frames > 0 && !s_tracked[t].is_player_effect) ? 48 : 28;
                if (d <= max_dist && d < best_dist) {
                    best_dist = d;
                    best_c = c;
                    best_t = t;
                }
            }
        }

        if (best_c == -1) break;
        matched_new[best_c] = best_t;
        matched_tracked[best_t] = best_c;
    }

    /* 7. Update matched clusters and instantiate new spawns */
    for (int c = 0; c < num_new_clusters; c++) {
        TempCluster *tc = &new_clusters[c];
        int t = matched_new[c];
        if (t != -1) {
            /* Matched an existing tracked cluster */
            if (s_tracked[t].spawn_age < SPAWN_FADE_FRAMES) {
                s_tracked[t].spawn_age++;
            }
            s_tracked[t].missed_frames = 0;
            s_tracked[t].screen_x = tc->center_x;
            s_tracked[t].screen_y = tc->center_y;
            s_tracked[t].world_x  = tc->world_x;
            s_tracked[t].world_y  = tc->world_y;
            s_tracked[t].last_screen_x = tc->center_x;
            s_tracked[t].sprite_count = tc->count;

            /* Reset player effect flag if the cluster has moved away from Kirby */
            if (s_tracked[t].is_player_effect) {
                if (abs(tc->center_x - s_kirby_last_x) > 48 || abs(tc->center_y - s_kirby_last_y) > 48) {
                    s_tracked[t].is_player_effect = 0;
                }
            }

            /* Cancel any lingering ghost spawned from this cluster due to flicker */
            for (int g = 0; g < MAX_GHOSTS; g++) {
                if (s_ghosts[g].active && s_ghosts[g].origin_cluster == t) {
                    s_ghosts[g].active = 0;
                }
            }

            for (int k = 0; k < tc->count && k < MAX_CLUSTER_SPRITES; k++) {
                int s = tc->slots[k];
                s_tracked[t].sprites[k].rel_x = get_oam_screen_x(s) - tc->center_x;
                s_tracked[t].sprites[k].rel_y = ((int)g_ppu_oam[s * 4 + 0] + 1) - tc->center_y;
                uint8_t tile = g_ppu_oam[s * 4 + 1];
                s_tracked[t].sprites[k].tile  = tile;
                s_tracked[t].sprites[k].attr  = g_ppu_oam[s * 4 + 2];

                int tile_base, tile_chr_base;
                if (spr_tall) {
                    tile_chr_base = (tile & 1) ? 0x1000 : 0x0000;
                    tile_base = tile & 0xFE;
                    memcpy(&s_tracked[t].sprites[k].pattern[0],  &chr[tile_chr_base + tile_base * 16], 16);
                    memcpy(&s_tracked[t].sprites[k].pattern[16], &chr[tile_chr_base + (tile_base + 1) * 16], 16);
                } else {
                    tile_chr_base = spr_chr_base;
                    tile_base = tile;
                    memcpy(&s_tracked[t].sprites[k].pattern[0],  &chr[tile_chr_base + tile_base * 16], 16);
                }
            }
        } else {
            /* NEW CLUSTER DETECTED! Allocate free slot */
            int free_t = -1;
            for (int i = 0; i < MAX_CLUSTERS; i++) {
                if (!s_tracked[i].active) {
                    free_t = i;
                    break;
                }
            }
            if (free_t != -1) {
                t = free_t;
                s_tracked[t].active = 1;

                /* PERIMETER GATE: Only fade-in from 0 if entering at the screen boundary.
                 * Clusters appearing in the screen interior (flicker recovery, items, effects)
                 * start fully opaque to prevent oscillation or unwanted transparency!
                 */
                int pad_px = kirby_wide_actors_get_render_pad_px();
                int min_edge_x = -pad_px;
                int max_edge_x = 256 + pad_px;
                int is_outer_edge = (tc->center_x <= min_edge_x + 16 || tc->center_x >= max_edge_x - 16);
                int is_near_kirby = (s_kirby_valid_frames > 0 && !is_outer_edge &&
                                     abs(tc->center_x - s_kirby_last_x) <= 32 &&
                                     abs(tc->center_y - s_kirby_last_y) <= 32);
                int is_perimeter = (tc->center_x <= min_edge_x + 32 || tc->center_x >= max_edge_x - 32 ||
                                    tc->center_y <= 24 || tc->center_y >= 168);

                s_tracked[t].is_player_effect = is_near_kirby;
                s_tracked[t].spawn_age = (s_first_room_frame > 0 || is_near_kirby || !is_perimeter)
                                         ? SPAWN_FADE_FRAMES : 0;
                s_tracked[t].missed_frames = 0;
                s_tracked[t].screen_x = tc->center_x;
                s_tracked[t].screen_y = tc->center_y;
                s_tracked[t].world_x  = tc->world_x;
                s_tracked[t].world_y  = tc->world_y;
                s_tracked[t].last_screen_x = tc->center_x;
                s_tracked[t].sprite_count = tc->count;
                for (int k = 0; k < tc->count && k < MAX_CLUSTER_SPRITES; k++) {
                    int s = tc->slots[k];
                    s_tracked[t].sprites[k].rel_x = get_oam_screen_x(s) - tc->center_x;
                    s_tracked[t].sprites[k].rel_y = ((int)g_ppu_oam[s * 4 + 0] + 1) - tc->center_y;
                    uint8_t tile = g_ppu_oam[s * 4 + 1];
                    s_tracked[t].sprites[k].tile  = tile;
                    s_tracked[t].sprites[k].attr  = g_ppu_oam[s * 4 + 2];

                    int tile_base, tile_chr_base;
                    if (spr_tall) {
                        tile_chr_base = (tile & 1) ? 0x1000 : 0x0000;
                        tile_base = tile & 0xFE;
                        memcpy(&s_tracked[t].sprites[k].pattern[0],  &chr[tile_chr_base + tile_base * 16], 16);
                        memcpy(&s_tracked[t].sprites[k].pattern[16], &chr[tile_chr_base + (tile_base + 1) * 16], 16);
                    } else {
                        tile_chr_base = spr_chr_base;
                        tile_base = tile;
                        memcpy(&s_tracked[t].sprites[k].pattern[0],  &chr[tile_chr_base + tile_base * 16], 16);
                    }
                }
                matched_new[c] = t;
#if DEBUG_SPAWN_FADE
                printf("[SPAWN_FADE] Frame %llu: NEW enemy cluster %d spawned at pos=(%d, %d) count=%d perimeter=%d\n",
                       (unsigned long long)frame_count, t, tc->center_x, tc->center_y, tc->count, is_perimeter);
#endif
            }
        }

        /* Calculate and assign alpha for this cluster */
        float alpha = 1.0f;
        if (t != -1) {
            alpha = cluster_current_alpha(&s_tracked[t]);
        }
        for (int s = 0; s < 64; s++) {
            if (slot_to_cluster[s] == c) {
                s_slot_alpha[s] = alpha;
            }
        }
    }

    if (s_first_room_frame > 0) {
        s_first_room_frame--;
    }

    /* 8. Handle despawned or missed clusters with flicker persistence */
    for (int t = 0; t < MAX_CLUSTERS; t++) {
        if (!s_tracked[t].active || matched_tracked[t] != -1) continue;

        s_tracked[t].missed_frames++;
        if (s_tracked[t].missed_frames == 1) {
            int last_sx = s_tracked[t].last_screen_x;
            int pad_px = kirby_wide_actors_get_render_pad_px();
            int min_edge_x = -pad_px;
            int max_edge_x = 256 + pad_px;
            if (last_sx <= min_edge_x + BORDER_THRESHOLD_PX || last_sx >= max_edge_x - BORDER_THRESHOLD_PX) {
                float alpha = cluster_current_alpha(&s_tracked[t]);
                spawn_ghost_from_cluster(&s_tracked[t], t, alpha);
            }
        }
        /* Expire after 6 continuous dropped frames (~100 ms) */
        if (s_tracked[t].missed_frames >= 6) {
            s_tracked[t].active = 0;
        }
    }
}

float kirby_sprite_interpolator_get_alpha(int oam_slot, int x, int y, void *user) {
    (void)x;
    (void)y;
    (void)user;
    if (!s_enabled || !is_in_stage()) return -1.0f;
    if (oam_slot < 0 || oam_slot >= 64) return -1.0f;
    return s_slot_alpha[oam_slot];
}

void kirby_sprite_interpolator_render_ghosts(uint32_t *out, int out_w, int out_h, int native_x0) {
    if (!s_enabled || !out || out_w <= 0 || out_h <= 0) return;
    if (!is_in_stage()) return;

    int cam_x = (int)(int16_t)(g_ram[0xDD] | (g_ram[0xDE] << 8)) + (int8_t)g_ram[0x01A3];
    int cam_y = (int)(int16_t)(g_ram[0xE0] | (g_ram[0xE1] << 8)) + (int8_t)g_ram[0x01A4];

    extern int g_render_irq_scanline;
    extern int g_render_irq_fired;
    extern uint8_t g_render_irq_ppuctrl_before;
    int hud_split_y = (g_render_irq_fired && g_render_irq_scanline >= 0)
                      ? (g_render_irq_scanline + 1) : 184;
    uint8_t ppuctrl = g_render_irq_fired ? g_render_irq_ppuctrl_before : g_ppuctrl;

    int spr_tall = (ppuctrl & 0x20) != 0;
    int spr_height = spr_tall ? 16 : 8;

    uint32_t bg_color = g_nes_palette[g_ppu_pal[0] & 0x3F];
    uint8_t num_screens = g_sram[0x67EE - 0x6000];
    int total_world_width = (int)num_screens * 256;

    static uint16_t s_pixel_ghost_tag[240 * 1920];
    static uint16_t s_current_ghost_tag = 1;

    for (int g = 0; g < MAX_GHOSTS; g++) {
        if (!s_ghosts[g].active) continue;

        float alpha = s_ghosts[g].initial_alpha * (1.0f - (float)(s_ghosts[g].age + 1) / (float)GHOST_FADE_FRAMES);
        if (alpha <= 0.001f) continue;
        if (alpha > 1.0f) alpha = 1.0f;

        s_current_ghost_tag++;
        if (s_current_ghost_tag == 0) {
            memset(s_pixel_ghost_tag, 0, sizeof(s_pixel_ghost_tag));
            s_current_ghost_tag = 1;
        }
        uint16_t ghost_tag = s_current_ghost_tag;

        for (int s = 0; s < s_ghosts[g].sprite_count; s++) {
            const CachedSprite *cs = &s_ghosts[g].sprites[s];
            int spr_screen_x = (s_ghosts[g].world_x + cs->rel_x) - cam_x;
            int spr_screen_y = (s_ghosts[g].world_y + cs->rel_y) - cam_y;
            int fb_x_base = spr_screen_x + native_x0;

            int flip_h = (cs->attr >> 6) & 1;
            int flip_v = (cs->attr >> 7) & 1;
            int priority = (cs->attr >> 5) & 1;
            int spr_pal = (cs->attr & 0x03) + 4;

            int tile_base = spr_tall ? (cs->tile & 0xFE) : cs->tile;

            for (int row = 0; row < spr_height; row++) {
                int draw_row = flip_v ? (spr_height - 1 - row) : row;
                int py = spr_screen_y + row;
                if (py < 0 || py >= hud_split_y || py >= out_h) continue;

                int tile_row = draw_row;
                int tile_num = tile_base;
                if (spr_tall && tile_row >= 8) {
                    tile_num = tile_base + 1;
                    tile_row -= 8;
                }

                int pat_off = (tile_num - tile_base) * 16 + tile_row;
                uint8_t lo = cs->pattern[pat_off];
                uint8_t hi = cs->pattern[pat_off + 8];

                for (int bit = 7; bit >= 0; bit--) {
                    int chr_bit = flip_h ? (7 - bit) : bit;
                    int px = fb_x_base + (7 - bit);
                    if (px < 0 || px >= out_w) continue;

                    int wx = s_ghosts[g].world_x + cs->rel_x + (7 - bit);
                    if (wx < 0 || wx >= total_world_width) continue;

                    int color_idx = ((lo >> chr_bit) & 1) | (((hi >> chr_bit) & 1) << 1);
                    if (color_idx == 0) continue; /* transparent */

                    size_t off = (size_t)py * out_w + px;
                    if (off < sizeof(s_pixel_ghost_tag) / sizeof(s_pixel_ghost_tag[0])) {
                        if (s_pixel_ghost_tag[off] == ghost_tag) continue;
                        s_pixel_ghost_tag[off] = ghost_tag;
                    }

                    uint32_t bgc = out[off];
                    if (priority && bgc != bg_color) continue; /* Behind BG priority */

                    uint8_t nes_color = g_ppu_pal[(spr_pal * 4 + color_idx) & 0x1F] & 0x3F;
                    uint32_t spc = g_nes_palette[nes_color];

                    /* Blend ghost sprite pixel into output framebuffer */
                    uint32_t r_sp = (spc >> 16) & 0xFF;
                    uint32_t g_sp = (spc >> 8) & 0xFF;
                    uint32_t b_sp = spc & 0xFF;
                    uint32_t r_bg = (bgc >> 16) & 0xFF;
                    uint32_t g_bg = (bgc >> 8) & 0xFF;
                    uint32_t b_bg = bgc & 0xFF;

                    uint32_t r_out = (uint32_t)(alpha * r_sp + (1.0f - alpha) * r_bg + 0.5f);
                    uint32_t g_out = (uint32_t)(alpha * g_sp + (1.0f - alpha) * g_bg + 0.5f);
                    uint32_t b_out = (uint32_t)(alpha * b_sp + (1.0f - alpha) * b_bg + 0.5f);
                    if (r_out > 255) r_out = 255;
                    if (g_out > 255) g_out = 255;
                    if (b_out > 255) b_out = 255;

                    out[off] = 0xFF000000u | (r_out << 16) | (g_out << 8) | b_out;
                }
            }
        }
    }
}
