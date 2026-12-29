/* Atari 7800+ wrapper for libretro-fceumm. RetroArch on this console runs with the null video driver, so
 * this draws with SDL2 itself and reads the controllers and console switches directly.
 * FCEUmm's own source is not changed: build.sh compiles it with these retro_* functions renamed to fceu_*,
 * and this file supplies the public ones. Licence: GPL version 2 or later, the same as FCEUmm. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <linux/joystick.h>
#include <libretro.h>

/* ---- the few SDL2 declarations needed ---- */
typedef struct { int x, y, w, h; } SDL_Rect;
int SDL_Init(uint32_t); void SDL_Quit(void); int SDL_SetHint(const char *, const char *); const char *SDL_GetError(void);
void *SDL_CreateWindow(const char *, int, int, int, int, uint32_t); void SDL_DestroyWindow(void *);
void *SDL_CreateRenderer(void *, int, uint32_t); void SDL_DestroyRenderer(void *);
void *SDL_CreateTexture(void *, uint32_t, int, int, int); void SDL_DestroyTexture(void *);
int SDL_UpdateTexture(void *, const SDL_Rect *, const void *, int); int SDL_RenderClear(void *);
int SDL_SetRenderDrawColor(void *, uint8_t, uint8_t, uint8_t, uint8_t);
int SDL_RenderCopy(void *, void *, const SDL_Rect *, const SDL_Rect *); void SDL_RenderPresent(void *);
int SDL_ShowCursor(int); void SDL_PumpEvents(void); void SDL_FlushEvents(uint32_t, uint32_t);
#define PF_RGB565 0x15151002u
enum { SCRW = 1280, SCRH = 720, MAXW = 256, MAXH = 240, XS = 4, YS = 3 };

void fceu_set_video_refresh(retro_video_refresh_t); void fceu_set_input_poll(retro_input_poll_t);
void fceu_set_input_state(retro_input_state_t); bool fceu_load_game(const struct retro_game_info *);
void fceu_unload_game(void); void fceu_deinit(void);

/* ---- video: own thread, so vsync never slows the emulation or its sound ---- */
static retro_video_refresh_t front_video;
static pthread_t       vthread;
static pthread_mutex_t vlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  vcond = PTHREAD_COND_INITIALIZER;
static bool     vrunning, vquit, vnew, vwide = true;
static uint16_t vbuf[MAXW * MAXH];
static unsigned vw = MAXW, vh = MAXH;

static void *video_main(void *arg)
{
   static uint16_t local[MAXW * MAXH], big[MAXW * XS * MAXH * YS];
   void *win = NULL, *ren = NULL, *tex = NULL; unsigned tw = 0, th = 0; bool twide = false;
   SDL_SetHint("SDL_NO_SIGNAL_HANDLERS", "1");          /* leave SIGTERM to RetroArch */
   if (SDL_Init(0x20) == 0)
   {
      win = SDL_CreateWindow("nes", 0x1FFF0000, 0x1FFF0000, SCRW, SCRH, 4);
      if (win) ren = SDL_CreateRenderer(win, -1, 6);
      if (win && !ren) ren = SDL_CreateRenderer(win, -1, 1);
   }
   if (!ren) fprintf(stderr, "[plusnes] video failed: %s\n", SDL_GetError());
   else SDL_ShowCursor(0);

   for (;;)
   {
      unsigned w, h; bool wide;
      pthread_mutex_lock(&vlock);
      while (!vnew && !vquit) pthread_cond_wait(&vcond, &vlock);
      if (vquit) { pthread_mutex_unlock(&vlock); break; }
      w = vw; h = vh; wide = vwide; vnew = false;
      memcpy(local, vbuf, w * h * 2);
      pthread_mutex_unlock(&vlock);
      if (!ren) continue;

      /* Same shapes as Atari's 2600/7800 emulators: 16:9 fills the width (5 pixels each), 4:3 is the shape of an
       * old TV (3.75 pixels each). For 4:3 the picture is first enlarged 4x, so its pixels come out even. */
      unsigned xs = wide ? 1 : XS, ys = wide ? 1 : YS;
      if (!tex || w != tw || h != th || wide != twide)
      {
         if (tex) SDL_DestroyTexture(tex);
         SDL_SetHint("SDL_RENDER_SCALE_QUALITY", wide ? "0" : "1");
         tex = SDL_CreateTexture(ren, PF_RGB565, 1, w * xs, h * ys);
         tw = w; th = h; twide = wide;
      }
      if (!tex) continue;
      if (wide) SDL_UpdateTexture(tex, NULL, local, w * 2);
      else
      {
         unsigned x, y, k; uint16_t *o = big; const uint16_t *s = local;
         for (y = 0; y < h; y++)
         {
            uint16_t *row = o;
            for (x = 0; x < w; x++, o += XS) { uint16_t c = *s++; o[0] = o[1] = o[2] = o[3] = c; }
            for (k = 1; k < YS; k++, o += w * XS) memcpy(o, row, w * XS * 2);
         }
         SDL_UpdateTexture(tex, NULL, big, w * XS * 2);
      }
      SDL_Rect dst; dst.w = wide ? w * 5 : w * 15 / 4; dst.h = h * 3;
      dst.x = (SCRW - dst.w) / 2; dst.y = (SCRH - dst.h) / 2;
      SDL_PumpEvents(); SDL_FlushEvents(0, 0xFFFF);
      SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
      SDL_RenderClear(ren);
      SDL_RenderCopy(ren, tex, NULL, &dst);
      SDL_RenderPresent(ren);
   }
   if (tex) SDL_DestroyTexture(tex);
   if (ren) SDL_DestroyRenderer(ren);
   if (win) SDL_DestroyWindow(win);
   SDL_Quit();
   return arg;
}

static void on_video(const void *data, unsigned w, unsigned h, size_t pitch)
{
   if (data && vrunning && w && h && w <= MAXW && h <= MAXH)
   {
      unsigned y;
      pthread_mutex_lock(&vlock);
      for (y = 0; y < h; y++) memcpy(vbuf + y * w, (const uint8_t *)data + y * pitch, w * 2);
      vw = w; vh = h; vnew = true;
      pthread_cond_signal(&vcond);
      pthread_mutex_unlock(&vlock);
   }
   if (front_video) front_video(data, w, h, pitch);
}

/* ---- controllers and console switches ---- */
enum { NPADS = 8 };
struct pad { int fd; int16_t ax[8]; uint32_t btn; };
static struct pad pads[NPADS];
static bool       pads_ready, swap_ab;
static time_t     next_scan;
static unsigned   state[2];                              /* left port, right port */
static retro_input_poll_t front_poll;
#define BIT(id) (1u << RETRO_DEVICE_ID_JOYPAD_##id)

static int read_switches(void)                           /* -1 = not readable */
{
   const char *p = getenv("PLUS_KEYS"); char b[16]; int n, v, fd;
   fd = open(p ? p : "/sys/devices/platform/gpio-keys-polled/keys", O_RDONLY | O_CLOEXEC);
   if (fd < 0) return -1;
   n = (int)read(fd, b, sizeof(b) - 1); close(fd);
   if (n < 1) return -1;
   b[n] = 0; v = atoi(b);
   return v < 0 ? -1 : v;
}

static void pads_scan(void)
{
   const char *dir = getenv("PLUS_JSDIR"); int i; if (!dir) dir = "/dev/input";
   for (i = 0; i < NPADS; i++)
   {
      char path[256], name[128] = ""; int fd;
      if (pads[i].fd >= 0) continue;
      snprintf(path, sizeof(path), "%s/js%d", dir, i);
      if ((fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) continue;
      ioctl(fd, JSIOCGNAME(sizeof(name) - 1), name);
      if (strstr(name, "gpio")) { close(fd); continue; } /* the console's own switches */
      memset(&pads[i], 0, sizeof(pads[i])); pads[i].fd = fd;
   }
}

static unsigned port_state(const struct pad *p, int axis, int button)
{
   unsigned r = 0; bool b0 = p->btn >> button & 1, b1 = p->btn >> (button + 1) & 1;
   if (p->ax[axis] < -16000) r |= BIT(LEFT);
   if (p->ax[axis] >  16000) r |= BIT(RIGHT);
   if (p->ax[axis + 1] < -16000) r |= BIT(UP);
   if (p->ax[axis + 1] >  16000) r |= BIT(DOWN);
   if (swap_ab ? b0 : b1) r |= BIT(A);   /* second fire button is A, first is B; nes_swap_ab reverses them */
   if (swap_ab ? b1 : b0) r |= BIT(B);
   return r;
}

static void on_poll(void)
{
   struct timespec t; int i, k;
   if (front_poll) front_poll();
   if (!pads_ready)
   {
      for (i = 0; i < NPADS; i++) pads[i].fd = -1;
      swap_ab = getenv("NES_SWAP_AB") != NULL; pads_ready = true; next_scan = 0;
   }
   clock_gettime(CLOCK_MONOTONIC, &t);
   if (t.tv_sec >= next_scan) { pads_scan(); next_scan = t.tv_sec + 2; }
   state[0] = state[1] = 0;
   for (i = 0; i < NPADS; i++)
   {
      struct js_event e; int n; struct pad *p = &pads[i];
      if (p->fd < 0) continue;
      while ((n = (int)read(p->fd, &e, sizeof(e))) == (int)sizeof(e))
      {
         int ty = e.type & ~JS_EVENT_INIT;
         if (ty == JS_EVENT_AXIS && e.number < 8) p->ax[e.number] = e.value;
         else if (ty == JS_EVENT_BUTTON && e.number < 32)
         { if (e.value) p->btn |= 1u << e.number; else p->btn &= ~(1u << e.number); }
      }
      if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) { close(p->fd); p->fd = -1; continue; }
      state[0] |= port_state(p, 0, 0);                   /* left port:  axes 0/1, buttons 0/1 */
      state[1] |= port_state(p, 6, 12);                  /* right port: axes 6/7, buttons 12/13 */
   }
   if ((k = read_switches()) < 0) return;
   if (k & 1) state[0] |= BIT(SELECT);                   /* SELECT */
   if (k & 6) state[0] |= BIT(START);                    /* RESET or PAUSE */
   if (vwide != !!(k & 64))                              /* bit 6: set = 16:9, clear = 4:3 */
   {
      pthread_mutex_lock(&vlock);
      vwide = !!(k & 64); vnew = true;
      pthread_cond_signal(&vcond);
      pthread_mutex_unlock(&vlock);
   }
}

static int16_t on_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
   (void)index;
   if (port > 1 || (device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD) return 0;
   if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)state[port];
   return id < 16 ? state[port] >> id & 1 : 0;
}

/* ---- the public functions that differ from FCEUmm's ---- */
static void stop(void)
{
   int i;
   if (vrunning)
   {
      pthread_mutex_lock(&vlock); vquit = true; pthread_cond_signal(&vcond); pthread_mutex_unlock(&vlock);
      pthread_join(vthread, NULL); vrunning = false;
   }
   if (pads_ready) for (i = 0; i < NPADS; i++) if (pads[i].fd >= 0) close(pads[i].fd);
   pads_ready = false;
}
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { front_video = cb; fceu_set_video_refresh(on_video); }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { front_poll = cb; fceu_set_input_poll(on_poll); }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { (void)cb; fceu_set_input_state(on_state); }
RETRO_API bool retro_load_game(const struct retro_game_info *g)
{
   if (!fceu_load_game(g)) return false;
   if (!vrunning) { vquit = vnew = false; vrunning = pthread_create(&vthread, NULL, video_main, NULL) == 0; }
   return true;
}
RETRO_API void retro_unload_game(void) { stop(); fceu_unload_game(); }
RETRO_API void retro_deinit(void) { stop(); fceu_deinit(); }
