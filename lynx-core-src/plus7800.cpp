/* Atari 7800+ glue for libretro-handy: draws with SDL2 (RetroArch on this console runs with
 * the null video driver) and reads the console switches and controllers directly.
 * This file is an addition; it is not part of the original Handy / libretro-handy sources. */
#include <stdint.h>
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
#include "plus7800.h"

/* ---- the few SDL2 declarations needed ---- */
extern "C" {
struct SDL_Window; struct SDL_Renderer; struct SDL_Texture;
struct SDL_Rect { int x, y, w, h; };
int SDL_Init(uint32_t); void SDL_Quit(void); int SDL_SetHint(const char *, const char *);
const char *SDL_GetError(void);
SDL_Window *SDL_CreateWindow(const char *, int, int, int, int, uint32_t);
SDL_Renderer *SDL_CreateRenderer(SDL_Window *, int, uint32_t);
SDL_Texture *SDL_CreateTexture(SDL_Renderer *, uint32_t, int, int, int);
int SDL_UpdateTexture(SDL_Texture *, const SDL_Rect *, const void *, int);
int SDL_SetRenderDrawColor(SDL_Renderer *, uint8_t, uint8_t, uint8_t, uint8_t);
int SDL_RenderClear(SDL_Renderer *);
int SDL_RenderCopy(SDL_Renderer *, SDL_Texture *, const SDL_Rect *, const SDL_Rect *);
int SDL_RenderReadPixels(SDL_Renderer *, const SDL_Rect *, uint32_t, void *, int);
void SDL_RenderPresent(SDL_Renderer *);
void SDL_DestroyTexture(SDL_Texture *); void SDL_DestroyRenderer(SDL_Renderer *); void SDL_DestroyWindow(SDL_Window *);
int SDL_ShowCursor(int); void SDL_PumpEvents(void); void SDL_FlushEvents(uint32_t, uint32_t);
}
#define PF_RGB565   0x15151002u
#define PF_ARGB8888 0x16362004u
enum { SCRW = 1280, SCRH = 720, TEX = 160 };

/* ---- video: own thread, so vsync never slows the emulation or its sound ---- */
static pthread_t       vthread;
static pthread_mutex_t vlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  vcond = PTHREAD_COND_INITIALIZER;
static bool     vrunning = false, vquit = false, vnew = false;
static uint16_t vbuf[TEX * TEX];
static unsigned vw = 160, vh = 102;
static bool     vsmall = false;      /* 16:9 / 4:3 switch: 4:3 = smaller picture */
static int      vsize[2] = { 7, 3 }; /* screen pixels per Lynx pixel: 16:9, 4:3 (LYNX_SIZES="7 3") */

static void *video_main(void *)
{
   static uint16_t local[TEX * TEX];
   const char *shot = getenv("PLUS_SHOT");          /* testing only: dump one finished screen */
   int shot_at = shot ? atoi(getenv("PLUS_SHOT_FRAME") ? getenv("PLUS_SHOT_FRAME") : "100") : -1;
   int count = 0;
   SDL_Window *win = NULL; SDL_Renderer *ren = NULL; SDL_Texture *tex = NULL;

   SDL_SetHint("SDL_NO_SIGNAL_HANDLERS", "1");      /* leave SIGTERM to RetroArch */
   if (SDL_Init(0x20) == 0)
   {
      SDL_SetHint("SDL_RENDER_SCALE_QUALITY", "0");
      win = SDL_CreateWindow("lynx", 0x1FFF0000, 0x1FFF0000, SCRW, SCRH, 4);
      if (win) ren = SDL_CreateRenderer(win, -1, 6);
      if (win && !ren) ren = SDL_CreateRenderer(win, -1, 1);
      if (ren) tex = SDL_CreateTexture(ren, PF_RGB565, 1, TEX, TEX);
   }
   if (!tex) fprintf(stderr, "[plus7800] video failed: %s\n", SDL_GetError());
   else SDL_ShowCursor(0);

   for (;;)
   {
      unsigned w, h; bool small;
      pthread_mutex_lock(&vlock);
      while (!vnew && !vquit) pthread_cond_wait(&vcond, &vlock);
      if (vquit) { pthread_mutex_unlock(&vlock); break; }
      memcpy(local, vbuf, sizeof(local)); w = vw; h = vh; small = vsmall; vnew = false;
      pthread_mutex_unlock(&vlock);
      if (!tex) continue;

      int s = SCRW / (int)w; if (SCRH / (int)h < s) s = SCRH / (int)h;   /* largest whole-number size that fits */
      if (vsize[small] < s) s = vsize[small];
      SDL_Rect src = { 0, 0, (int)w, (int)h };
      SDL_Rect dst = { (SCRW - (int)w * s) / 2, (SCRH - (int)h * s) / 2, (int)w * s, (int)h * s };
      SDL_PumpEvents(); SDL_FlushEvents(0, 0xFFFF);
      SDL_UpdateTexture(tex, NULL, local, TEX * 2);
      SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
      SDL_RenderClear(ren);
      SDL_RenderCopy(ren, tex, &src, &dst);
      if (++count == shot_at)
      {
         void *px = malloc(SCRW * SCRH * 4); FILE *f = fopen(shot, "wb");
         if (px && f && SDL_RenderReadPixels(ren, NULL, PF_ARGB8888, px, SCRW * 4) == 0) fwrite(px, 4, SCRW * SCRH, f);
         if (f) fclose(f); free(px);
      }
      SDL_RenderPresent(ren);
   }
   if (tex) SDL_DestroyTexture(tex);
   if (ren) SDL_DestroyRenderer(ren);
   if (win) SDL_DestroyWindow(win);
   SDL_Quit();
   return NULL;
}

void plus_video(const void *data, unsigned w, unsigned h, size_t pitch)
{
   if (!data || !vrunning || !w || !h || w > TEX || h > TEX) return;
   pthread_mutex_lock(&vlock);
   for (unsigned y = 0; y < h; y++)
      memcpy(vbuf + y * TEX, (const uint8_t *)data + y * pitch, w * 2);
   vw = w; vh = h; vnew = true;
   pthread_cond_signal(&vcond);
   pthread_mutex_unlock(&vlock);
}

/* ---- input ---- */
static const char *keys_path(void)
{
   const char *p = getenv("PLUS_KEYS");
   return p ? p : "/sys/devices/platform/gpio-keys-polled/keys";
}

static int read_switches(void)      /* -1 = not readable */
{
   char b[16]; int n, v, fd = open(keys_path(), O_RDONLY | O_CLOEXEC);
   if (fd < 0) return -1;
   n = (int)read(fd, b, sizeof(b) - 1); close(fd);
   if (n < 1) return -1;
   b[n] = 0; v = atoi(b);
   return v < 0 ? -1 : v;
}

enum { NPADS = 8 };
struct pad { int fd; int16_t ax[8]; uint32_t btn; };
static pad  pads[NPADS];
static bool pads_ready = false, swap_ab = false;
static time_t next_scan = 0;

static time_t now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

static void pads_scan(void)
{
   const char *dir = getenv("PLUS_JSDIR"); if (!dir) dir = "/dev/input";
   for (int i = 0; i < NPADS; i++)
   {
      char path[256], name[128] = "";
      if (pads[i].fd >= 0) continue;
      snprintf(path, sizeof(path), "%s/js%d", dir, i);
      int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0) continue;
      ioctl(fd, JSIOCGNAME(sizeof(name) - 1), name);
      if (strstr(name, "gpio")) { close(fd); continue; }   /* the console's own switches */
      memset(&pads[i], 0, sizeof(pads[i])); pads[i].fd = fd;
   }
}

unsigned plus_input(void)   /* returns PLUS_* bits */
{
   unsigned r = 0; int k;
   if (!pads_ready)
   {
      for (int i = 0; i < NPADS; i++) pads[i].fd = -1;
      swap_ab = getenv("LYNX_SWAP_AB") != NULL;
      pads_ready = true; next_scan = 0;
   }
   time_t t = now_s();
   if (t >= next_scan) { pads_scan(); next_scan = t + 2; }

   for (int i = 0; i < NPADS; i++)
   {
      struct js_event e; int n;
      pad &p = pads[i];
      if (p.fd < 0) continue;
      while ((n = (int)read(p.fd, &e, sizeof(e))) == (int)sizeof(e))
      {
         int ty = e.type & ~JS_EVENT_INIT;
         if (ty == JS_EVENT_AXIS && e.number < 8) p.ax[e.number] = e.value;
         else if (ty == JS_EVENT_BUTTON && e.number < 32)
         { if (e.value) p.btn |= 1u << e.number; else p.btn &= ~(1u << e.number); }
      }
      if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) { close(p.fd); p.fd = -1; continue; }
      /* left port: axes 0/1, buttons 0/1.  right port: axes 6/7, buttons 12/13 */
      if (p.ax[0] < -16000 || p.ax[6] < -16000) r |= PLUS_LEFT;
      if (p.ax[0] >  16000 || p.ax[6] >  16000) r |= PLUS_RIGHT;
      if (p.ax[1] < -16000 || p.ax[7] < -16000) r |= PLUS_UP;
      if (p.ax[1] >  16000 || p.ax[7] >  16000) r |= PLUS_DOWN;
      if (p.btn & ((1u << 1) | (1u << 13))) r |= swap_ab ? PLUS_A : PLUS_B;
      if (p.btn & ((1u << 0) | (1u << 12))) r |= swap_ab ? PLUS_B : PLUS_A;
   }
   k = read_switches();
   if (k < 0) return r;
   if (vsmall != !(k & 64))      /* bit 6: set = 16:9, clear = 4:3 (as in Atari's own cores) */
   {
      pthread_mutex_lock(&vlock);
      vsmall = !(k & 64); vnew = true;
      pthread_cond_signal(&vcond);
      pthread_mutex_unlock(&vlock);
   }
   if (k & 1) r |= PLUS_OPT1;    /* SELECT */
   if (k & 2) r |= PLUS_OPT2;    /* RESET  */
   if (k & 4) r |= PLUS_PAUSE;   /* PAUSE  */
   return r;
}

void plus_start(void)
{
   if (vrunning) return;
   int a, b; const char *z = getenv("LYNX_SIZES");
   if (z && sscanf(z, "%d %d", &a, &b) == 2 && a >= 1 && a <= 7 && b >= 1 && b <= 7) { vsize[0] = a; vsize[1] = b; }
   vquit = false; vnew = false;
   vrunning = pthread_create(&vthread, NULL, video_main, NULL) == 0;
}

void plus_stop(void)
{
   if (vrunning)
   {
      pthread_mutex_lock(&vlock); vquit = true; pthread_cond_signal(&vcond); pthread_mutex_unlock(&vlock);
      pthread_join(vthread, NULL); vrunning = false;
   }
   if (pads_ready)
   {
      for (int i = 0; i < NPADS; i++) if (pads[i].fd >= 0) close(pads[i].fd);
      pads_ready = false;
   }
}
