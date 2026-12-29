#if defined(NESRECOMP_HEADLESS) && NESRECOMP_HEADLESS

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <time.h>
#  include <unistd.h>
#endif

int SDL_Init(Uint32 flags) { (void)flags; return 0; }
int SDL_InitSubSystem(Uint32 flags) { (void)flags; return 0; }
Uint32 SDL_WasInit(Uint32 flags) { (void)flags; return 1; }
void SDL_Quit(void) {}

const char *SDL_GetError(void) { return ""; }
SDL_bool SDL_SetHint(const char *name, const char *value) { (void)name; (void)value; return SDL_TRUE; }

/* Timing */
#ifdef _WIN32
Uint64 SDL_GetPerformanceCounter(void) {
    LARGE_INTEGER li;
    QueryPerformanceCounter(&li);
    return (Uint64)li.QuadPart;
}

Uint64 SDL_GetPerformanceFrequency(void) {
    LARGE_INTEGER li;
    QueryPerformanceFrequency(&li);
    return li.QuadPart ? (Uint64)li.QuadPart : 1ULL;
}

Uint32 SDL_GetTicks(void) {
    return (Uint32)((SDL_GetPerformanceCounter() * 1000ULL) / SDL_GetPerformanceFrequency());
}

Uint64 SDL_GetTicks64(void) {
    return (SDL_GetPerformanceCounter() * 1000ULL) / SDL_GetPerformanceFrequency();
}

void SDL_Delay(Uint32 ms) {
    Sleep(ms);
}
#else
Uint64 SDL_GetPerformanceCounter(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (Uint64)ts.tv_sec * 1000000000ULL + (Uint64)ts.tv_nsec;
}

Uint64 SDL_GetPerformanceFrequency(void) {
    return 1000000000ULL;
}

Uint32 SDL_GetTicks(void) {
    return (Uint32)(SDL_GetPerformanceCounter() / 1000000ULL);
}

Uint64 SDL_GetTicks64(void) {
    return SDL_GetPerformanceCounter() / 1000000ULL;
}

void SDL_Delay(Uint32 ms) {
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    nanosleep(&ts, NULL);
}
#endif

/* Window & Display */
int SDL_GetCurrentDisplayMode(int displayIndex, SDL_DisplayMode *mode) {
    (void)displayIndex;
    if (mode) {
        memset(mode, 0, sizeof(*mode));
        mode->w = 1920;
        mode->h = 1080;
        mode->refresh_rate = 60;
    }
    return 0;
}

SDL_Window *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags) {
    (void)title; (void)x; (void)y; (void)w; (void)h; (void)flags;
    return (SDL_Window *)1;
}

void SDL_DestroyWindow(SDL_Window *window) { (void)window; }
void SDL_SetWindowTitle(SDL_Window *window, const char *title) { (void)window; (void)title; }
void SDL_SetWindowSize(SDL_Window *window, int w, int h) { (void)window; (void)w; (void)h; }
void SDL_SetWindowPosition(SDL_Window *window, int x, int y) { (void)window; (void)x; (void)y; }
int SDL_SetWindowFullscreen(SDL_Window *window, Uint32 flags) { (void)window; (void)flags; return 0; }
void SDL_GetWindowSize(SDL_Window *window, int *w, int *h) {
    (void)window;
    if (w) *w = 256;
    if (h) *h = 240;
}
Uint32 SDL_GetWindowFlags(SDL_Window *window) { (void)window; return 0; }

/* Renderer & Texture */
SDL_Renderer *SDL_CreateRenderer(SDL_Window *window, int index, Uint32 flags) {
    (void)window; (void)index; (void)flags;
    return (SDL_Renderer *)1;
}

void SDL_DestroyRenderer(SDL_Renderer *renderer) { (void)renderer; }
int SDL_RenderSetLogicalSize(SDL_Renderer *renderer, int w, int h) { (void)renderer; (void)w; (void)h; return 0; }
int SDL_RenderSetIntegerScale(SDL_Renderer *renderer, SDL_bool enable) { (void)renderer; (void)enable; return 0; }
int SDL_SetRenderDrawColor(SDL_Renderer *renderer, Uint8 r, Uint8 g, Uint8 b, Uint8 a) {
    (void)renderer; (void)r; (void)g; (void)b; (void)a; return 0;
}
int SDL_GetRenderDrawColor(SDL_Renderer *renderer, Uint8 *r, Uint8 *g, Uint8 *b, Uint8 *a) {
    (void)renderer;
    if (r) *r = 0;
    if (g) *g = 0;
    if (b) *b = 0;
    if (a) *a = 255;
    return 0;
}
int SDL_SetRenderDrawBlendMode(SDL_Renderer *renderer, SDL_BlendMode blendMode) {
    (void)renderer; (void)blendMode; return 0;
}
int SDL_GetRenderDrawBlendMode(SDL_Renderer *renderer, SDL_BlendMode *blendMode) {
    (void)renderer;
    if (blendMode) *blendMode = SDL_BLENDMODE_NONE;
    return 0;
}
int SDL_RenderClear(SDL_Renderer *renderer) { (void)renderer; return 0; }
int SDL_RenderDrawRect(SDL_Renderer *renderer, const SDL_Rect *rect) { (void)renderer; (void)rect; return 0; }
int SDL_RenderFillRect(SDL_Renderer *renderer, const SDL_Rect *rect) { (void)renderer; (void)rect; return 0; }
int SDL_RenderCopy(SDL_Renderer *renderer, SDL_Texture *texture, const SDL_Rect *srcrect, const SDL_Rect *dstrect) {
    (void)renderer; (void)texture; (void)srcrect; (void)dstrect; return 0;
}
void SDL_RenderPresent(SDL_Renderer *renderer) { (void)renderer; }
int SDL_GetRendererOutputSize(SDL_Renderer *renderer, int *w, int *h) {
    (void)renderer;
    if (w) *w = 256;
    if (h) *h = 240;
    return 0;
}

SDL_Texture *SDL_CreateTexture(SDL_Renderer *renderer, Uint32 format, int access, int w, int h) {
    (void)renderer; (void)format; (void)access; (void)w; (void)h;
    return (SDL_Texture *)1;
}
void SDL_DestroyTexture(SDL_Texture *texture) { (void)texture; }
int SDL_UpdateTexture(SDL_Texture *texture, const SDL_Rect *rect, const void *pixels, int pitch) {
    (void)texture; (void)rect; (void)pixels; (void)pitch; return 0;
}
int SDL_SetTextureScaleMode(SDL_Texture *texture, SDL_ScaleMode scaleMode) {
    (void)texture; (void)scaleMode; return 0;
}

/* Events & Input */
int SDL_PollEvent(SDL_Event *event) { (void)event; return 0; }
int SDL_PushEvent(SDL_Event *event) { (void)event; return 1; }

static Uint8 s_dummy_keystate[SDL_NUM_SCANCODES] = {0};
const Uint8 *SDL_GetKeyboardState(int *numkeys) {
    if (numkeys) *numkeys = SDL_NUM_SCANCODES;
    return s_dummy_keystate;
}

const char *SDL_GetScancodeName(SDL_Scancode scancode) { (void)scancode; return "Unknown"; }
SDL_Scancode SDL_GetScancodeFromName(const char *name) { (void)name; return SDL_SCANCODE_UNKNOWN; }
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode scancode) { (void)scancode; return 0; }
SDL_Keymod SDL_GetModState(void) { return KMOD_NONE; }
Uint32 SDL_GetMouseState(int *x, int *y) { if (x) *x = 0; if (y) *y = 0; return 0; }
int SDL_ShowCursor(int toggle) { (void)toggle; return 0; }

/* Controller & Joystick */
int SDL_NumJoysticks(void) { return 0; }
SDL_bool SDL_IsGameController(int joystick_index) { (void)joystick_index; return SDL_FALSE; }
SDL_GameController *SDL_GameControllerOpen(int joystick_index) { (void)joystick_index; return NULL; }
void SDL_GameControllerClose(SDL_GameController *gamecontroller) { (void)gamecontroller; }
const char *SDL_GameControllerName(SDL_GameController *gamecontroller) { (void)gamecontroller; return ""; }
SDL_Joystick *SDL_GameControllerGetJoystick(SDL_GameController *gamecontroller) { (void)gamecontroller; return NULL; }
SDL_JoystickID SDL_JoystickInstanceID(SDL_Joystick *joystick) { (void)joystick; return -1; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int device_index) { (void)device_index; return -1; }
SDL_JoystickGUID SDL_JoystickGetGUID(SDL_Joystick *joystick) { (void)joystick; SDL_JoystickGUID g = {{0}}; return g; }
void SDL_JoystickGetGUIDString(SDL_JoystickGUID guid, char *pszGUID, int cbGUID) {
    (void)guid;
    if (pszGUID && cbGUID > 0) pszGUID[0] = '\0';
}
Uint8 SDL_GameControllerGetButton(SDL_GameController *gamecontroller, SDL_GameControllerButton button) {
    (void)gamecontroller; (void)button; return 0;
}
Sint16 SDL_GameControllerGetAxis(SDL_GameController *gamecontroller, SDL_GameControllerAxis axis) {
    (void)gamecontroller; (void)axis; return 0;
}
const char *SDL_GameControllerGetStringForButton(SDL_GameControllerButton button) { (void)button; return ""; }
SDL_GameControllerButton SDL_GameControllerGetButtonFromString(const char *pchString) {
    (void)pchString; return SDL_CONTROLLER_BUTTON_INVALID;
}

/* Memory */
void *SDL_memset(void *dst, int c, size_t len) {
    return memset(dst, c, len);
}

/* Audio */
SDL_AudioDeviceID SDL_OpenAudioDevice(const char *device, int iscapture, const SDL_AudioSpec *desired,
                                      SDL_AudioSpec *obtained, int allowed_changes) {
    (void)device; (void)iscapture; (void)desired; (void)obtained; (void)allowed_changes;
    return 0;
}
void SDL_CloseAudioDevice(SDL_AudioDeviceID dev) { (void)dev; }
void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on) { (void)dev; (void)pause_on; }
int SDL_QueueAudio(SDL_AudioDeviceID dev, const void *data, Uint32 len) {
    (void)dev; (void)data; (void)len; return 0;
}
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID dev) { (void)dev; return 0; }

/* Mutex */
SDL_mutex *SDL_CreateMutex(void) { return (SDL_mutex *)1; }
void SDL_DestroyMutex(SDL_mutex *mutex) { (void)mutex; }
int SDL_LockMutex(SDL_mutex *mutex) { (void)mutex; return 0; }
int SDL_UnlockMutex(SDL_mutex *mutex) { (void)mutex; return 0; }

#endif /* NESRECOMP_HEADLESS */
