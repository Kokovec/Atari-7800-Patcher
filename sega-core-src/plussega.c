/* Atari 7800+ wrapper for Genesis Plus GX: Master System, Game Gear and SG-1000 games. RetroArch on this console runs
 * with the null video driver, so this draws with SDL2 itself and reads the controllers and console switches directly.
 * Genesis Plus GX's own source is not changed: build.sh compiles it with these retro_* functions renamed to gpgx_*,
 * and this file supplies the public ones. Licence: the same as Genesis Plus GX (no commercial use). */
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
#include "shared.h"               /* Genesis Plus GX: config, sram, system_init() and so on */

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
enum { SCRW = 1280, SCRH = 720, MAXW = 320, MAXH = 288, SC = 4 };

void gpgx_set_video_refresh(retro_video_refresh_t); void gpgx_set_input_poll(retro_input_poll_t);
void gpgx_set_input_state(retro_input_state_t); bool gpgx_load_game(const struct retro_game_info *);
void gpgx_unload_game(void); void gpgx_deinit(void); void gpgx_set_environment(retro_environment_t); void gpgx_run(void);

/* ---- video: own thread, so vsync never slows the emulation or its sound ---- */
static retro_video_refresh_t front_video;
static pthread_t       vthread;
static pthread_mutex_t vlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  vcond = PTHREAD_COND_INITIALIZER;
static bool     vrunning, vquit, vnew, vwide = true;
static uint16_t vbuf[MAXW * MAXH];
static unsigned vw = MAXW, vh = MAXH;
enum { GGW = 160, GGH = 144 };
static int      ggsize[2] = { 5, 3 };     /* screen pixels per Game Gear pixel: 16:9, 4:3 (GG_SIZES="5 3") */

static void *video_main(void *arg)
{
   static uint16_t local[MAXW * MAXH], big[MAXW * SC * MAXH * SC];
   void *win = NULL, *ren = NULL, *tex = NULL; unsigned tw = 0, th = 0; int tsoft = -1;
   SDL_SetHint("SDL_NO_SIGNAL_HANDLERS", "1");          /* leave SIGTERM to RetroArch */
   if (SDL_Init(0x20) == 0)
   {
      win = SDL_CreateWindow("sega", 0x1FFF0000, 0x1FFF0000, SCRW, SCRH, 4);
      if (win) ren = SDL_CreateRenderer(win, -1, 6);
      if (win && !ren) ren = SDL_CreateRenderer(win, -1, 1);
   }
   if (!ren) dprintf(2, "[plussega] video failed: %s\n", SDL_GetError());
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

      /* 16:9 fills the width, 4:3 is the shape of an old TV. Pictures of up to 192 lines fill the height; taller ones
       * are 3x. If either enlargement is not a whole number, the picture is first enlarged 4x, so its pixels come
       * out even. Game Gear pictures are whole multiples of its 160x144 screen, and the switch picks the size. */
      SDL_Rect dst; dst.w = wide ? SCRW : 960; dst.h = h <= 192 ? SCRH : h * 3; if (dst.h > SCRH) dst.h = SCRH;
      if (w == GGW && h == GGH) { int z = ggsize[wide ? 0 : 1]; dst.w = GGW * z; dst.h = GGH * z; }
      dst.x = (SCRW - dst.w) / 2; dst.y = (SCRH - dst.h) / 2;
      int soft = dst.w % w || dst.h % h; unsigned sc = soft ? SC : 1;
      if (!tex || w != tw || h != th || soft != tsoft)
      {
         if (tex) SDL_DestroyTexture(tex);
         SDL_SetHint("SDL_RENDER_SCALE_QUALITY", soft ? "1" : "0");
         tex = SDL_CreateTexture(ren, PF_RGB565, 1, w * sc, h * sc);
         tw = w; th = h; tsoft = soft;
      }
      if (!tex) continue;
      if (!soft) SDL_UpdateTexture(tex, NULL, local, w * 2);
      else
      {
         unsigned x, y, k; uint16_t *o = big; const uint16_t *s = local;
         for (y = 0; y < h; y++)
         {
            uint16_t *row = o;
            for (x = 0; x < w; x++, o += SC) { uint16_t c = *s++; o[0] = o[1] = o[2] = o[3] = c; }
            for (k = 1; k < SC; k++, o += w * SC) memcpy(o, row, w * SC * 2);
         }
         SDL_UpdateTexture(tex, NULL, big, w * SC * 2);
      }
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
static bool       pads_ready, swap_12, reset_down, want_restart;
static int        fm_switch = 1, fm_game = 1;            /* what the switch says; what the game was started with */
static time_t     next_scan;
static unsigned   state[2];                              /* left port, right port */
static retro_input_poll_t front_poll;
#define JOY(id) (1u << RETRO_DEVICE_ID_JOYPAD_##id)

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

static int fm_on(int k) { return k < 0 || !(k & 32); }    /* bit 5, right difficulty: clear = B = FM sound */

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
   if (p->ax[axis] < -16000) r |= JOY(LEFT);
   if (p->ax[axis] >  16000) r |= JOY(RIGHT);
   if (p->ax[axis + 1] < -16000) r |= JOY(UP);
   if (p->ax[axis + 1] >  16000) r |= JOY(DOWN);
   if (swap_12 ? b1 : b0) r |= JOY(B);   /* Sega button 1 = first fire button */
   if (swap_12 ? b0 : b1) r |= JOY(A);   /* Sega button 2 = second; sega_swap_12 reverses them */
   return r;
}

static void on_poll(void)
{
   struct timespec t; int i, k;
   if (front_poll) front_poll();
   if (!pads_ready)
   {
      for (i = 0; i < NPADS; i++) pads[i].fd = -1;
      swap_12 = getenv("SEGA_SWAP_12") != NULL; pads_ready = true; next_scan = 0;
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
   if (k & 4) state[0] |= JOY(START);                    /* PAUSE: Pause on Master System, Start on Game Gear */
   if ((k & 2) && !reset_down && !(k & 1)) want_restart = true;   /* RESET alone; with SELECT it leaves the game */
   reset_down = k & 2;
   fm_switch = fm_on(k);                                 /* takes effect at the next restart */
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

/* ---- FM sound and restart ---- */
static retro_environment_t front_env;
static bool on_env(unsigned cmd, void *data)
{
   struct retro_variable *v = data;
   if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE && v && v->key && !strcmp(v->key, "genesis_plus_gx_ym2413"))
   { v->value = fm_game ? "enabled" : "disabled"; return true; }
   if (!front_env(cmd, data)) return false;
   /* RetroArch says "no video" because of its null driver, and Genesis Plus GX would then stop drawing */
   if (cmd == RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE && data) *(int *)data |= 1;
   return true;
}

/* Like switching the Sega off and on, but battery saves are kept. Games look for the FM chip only when they start. */
static void restart(void)
{
   static uint8_t keep[sizeof(sram.sram)];
   memcpy(keep, sram.sram, sizeof(keep));
   if (fm_game != fm_switch) { fm_game = fm_switch; config.ym2413 = fm_game; get_region(NULL); }
   system_init(); system_reset();
   memcpy(sram.sram, keep, sizeof(keep));
   dprintf(2, "[plussega] restarted, FM sound %s\n", fm_game ? "on" : "off");
}

/* ---- the public functions that differ from Genesis Plus GX's ---- */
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
RETRO_API void retro_set_environment(retro_environment_t cb) { front_env = cb; gpgx_set_environment(on_env); }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { front_video = cb; gpgx_set_video_refresh(on_video); }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { front_poll = cb; gpgx_set_input_poll(on_poll); }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { (void)cb; gpgx_set_input_state(on_state); }
RETRO_API bool retro_load_game(const struct retro_game_info *g)
{
   int k = read_switches(), a, b; const char *z = getenv("GG_SIZES");
   if (z && sscanf(z, "%d %d", &a, &b) == 2 && a >= 1 && a <= 5 && b >= 1 && b <= 5) { ggsize[0] = a; ggsize[1] = b; }
   fm_game = fm_switch = fm_on(k); want_restart = false; reset_down = k > 0 && (k & 2);
   if (!gpgx_load_game(g)) return false;
   dprintf(2, "[plussega] switches %d, FM sound %s\n", k, fm_game ? "on" : "off");
   if (!vrunning) { vquit = vnew = false; vrunning = pthread_create(&vthread, NULL, video_main, NULL) == 0; }
   return true;
}
RETRO_API void retro_run(void) { if (want_restart) { want_restart = false; restart(); } gpgx_run(); }
RETRO_API void retro_unload_game(void) { stop(); gpgx_unload_game(); }
RETRO_API void retro_deinit(void) { stop(); gpgx_deinit(); }
