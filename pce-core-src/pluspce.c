/* Atari 7800+ wrapper for Beetle PCE Fast: TurboGrafx-16 / PC Engine games on HuCard and CD. RetroArch on this console
 * runs with the null video driver, so this draws with SDL2 itself and reads the controllers and console switches directly.
 * The emulator's own source is not changed: build.sh compiles it with these retro_* functions renamed to bpce_*,
 * and this file supplies the public ones. Licence: GPL version 2, the same as Beetle PCE Fast. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <linux/joystick.h>
#include <libretro.h>
#define SAY(...) dprintf(2, "[pluspce] " __VA_ARGS__)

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
enum { SCRW = 1280, SCRH = 720, MAXW = 512, MAXH = 243, SC = 4 };

void bpce_set_video_refresh(retro_video_refresh_t); void bpce_set_input_poll(retro_input_poll_t);
void bpce_set_input_state(retro_input_state_t); bool bpce_load_game(const struct retro_game_info *);
void bpce_unload_game(void); void bpce_deinit(void); void bpce_set_environment(retro_environment_t); void bpce_run(void);
void bpce_set_audio_sample_batch(retro_audio_sample_batch_t);

/* ---- video: own thread, so vsync never slows the emulation or its sound ---- */
static retro_video_refresh_t front_video;
static pthread_t       vthread;
static pthread_mutex_t vlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  vcond = PTHREAD_COND_INITIALIZER;
static bool     vrunning, vquit, vnew, vready, vwide = true;
static uint16_t vbuf[MAXW * MAXH];
static unsigned vw = MAXW, vh = MAXH;

static void *video_main(void *arg)
{
   static uint16_t local[MAXW * MAXH], big[MAXW * SC * SCRH];
   void *win = NULL, *ren = NULL, *tex = NULL; unsigned tw = 0, th = 0;
   SDL_SetHint("SDL_NO_SIGNAL_HANDLERS", "1");          /* leave SIGTERM to RetroArch */
   if (SDL_Init(0x20) == 0)
   {
      win = SDL_CreateWindow("pce", 0x1FFF0000, 0x1FFF0000, SCRW, SCRH, 4);
      if (win) ren = SDL_CreateRenderer(win, -1, 6);
      if (win && !ren) ren = SDL_CreateRenderer(win, -1, 1);
   }
   if (!ren) dprintf(2, "[pluspce] video failed: %s\n", SDL_GetError());
   else
   {
      SDL_ShowCursor(0); SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren); SDL_RenderPresent(ren);
   }
   pthread_mutex_lock(&vlock); vready = true; pthread_mutex_unlock(&vlock);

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

      /* 16:9 fills the width, 4:3 is the shape of an old TV. The 240 lines are exactly 3x, which fills the height. Games
       * have 256, 352 or 512 dots in a line, all the same width on a TV. They are first repeated 4x (2x in 512-dot
       * lines) and only then fitted to the screen, so that they come out even. */
      unsigned sx = w > 400 ? 2 : SC, sy = h * 3 <= SCRH ? 3 : 1, x, y, k; uint16_t *o = big; const uint16_t *p = local;
      SDL_Rect dst; dst.w = wide ? SCRW : 960; dst.h = h * 3 <= SCRH ? h * 3 : SCRH;
      dst.x = (SCRW - dst.w) / 2; dst.y = (SCRH - dst.h) / 2;
      if (!tex || w * sx != tw || h * sy != th)
      {
         if (tex) SDL_DestroyTexture(tex);
         SDL_SetHint("SDL_RENDER_SCALE_QUALITY", "1");
         tw = w * sx; th = h * sy; tex = SDL_CreateTexture(ren, PF_RGB565, 1, tw, th);
      }
      if (!tex) continue;
      for (y = 0; y < h; y++)
      {
         uint16_t *row = o;
         for (x = 0; x < w; x++) { uint16_t c = *p++; for (k = 0; k < sx; k++) *o++ = c; }
         for (k = 1; k < sy; k++, o += tw) memcpy(o, row, tw * 2);
      }
      SDL_UpdateTexture(tex, NULL, big, tw * 2);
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
static bool       pads_ready, swap_12;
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

/* ---- the TurboPad's turbo switches ----
 * PAUSE turns turbo on and off for both buttons on both controllers. The difficulty switches are the pads' speed
 * settings: left for button I, right for button II; B = setting 2, A = setting 3, which is faster. A turbo button is
 * down for a few frames and up for as many. Games read the pads once a frame and some need two frames, so setting 3 is
 * 2 and 2 frames (15 presses a second) and setting 2 is 4 and 4 (7.5). */
static bool     turbo, pause_down;
static unsigned turbo_half[2] = { 4, 4 }, turbo_held[2][2];   /* [button I, II]; frames held [port][button] */
static void turbo_apply(void)
{
   static const unsigned bit[2] = { JOY(A), JOY(B) }; int p, b;
   for (p = 0; p < 2; p++) for (b = 0; b < 2; b++)
   {
      if (!turbo || !(state[p] & bit[b])) { turbo_held[p][b] = 0; continue; }
      if (turbo_held[p][b]++ / turbo_half[b] & 1) state[p] &= ~bit[b];
   }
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
   if (p->ax[axis] < -16000) r |= JOY(LEFT);
   if (p->ax[axis] >  16000) r |= JOY(RIGHT);
   if (p->ax[axis + 1] < -16000) r |= JOY(UP);
   if (p->ax[axis + 1] >  16000) r |= JOY(DOWN);
   if (swap_12 ? b1 : b0) r |= JOY(A);   /* button I = first fire button */
   if (swap_12 ? b0 : b1) r |= JOY(B);   /* button II = second; tg16_swap_12 reverses them */
   return r;
}

static void on_poll(void)
{
   struct timespec t; int i, k;
   if (front_poll) front_poll();
   if (!pads_ready)
   {
      for (i = 0; i < NPADS; i++) pads[i].fd = -1;
      swap_12 = getenv("TG16_SWAP_12") != NULL; pads_ready = true; next_scan = 0;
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
   if ((k = read_switches()) < 0) { turbo_apply(); return; }
   if (k & 1) state[0] |= JOY(SELECT);
   if (k & 2) state[0] |= JOY(START);                    /* RESET = Run; Select + Run restarts, as on the real machine */
   if ((k & 4) && !pause_down) { turbo = !turbo; SAY("turbo %s\n", turbo ? "on" : "off"); }
   pause_down = k & 4;
   turbo_half[0] = k & 16 ? 2 : 4; turbo_half[1] = k & 32 ? 2 : 4;   /* set = A = setting 3 */
   turbo_apply();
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

/* ---- settings ---- */
static const char *bios_dir(void) { const char *e = getenv("PLUS_BIOSDIR"); return e ? e : "/tmp/pluspce_bios"; }
static retro_environment_t front_env;
static bool on_env(unsigned cmd, void *data)
{
   static const char *const fixed[][2] = {               /* the rest have the emulator's usual values */
      { "initial_scanline", "3" }, { "last_scanline", "242" }, { "hoverscan", "352" }, { "frameskip", "disabled" },
      { "turbo_toggling", "disabled" }, { "cdimagecache", "disabled" }, { "cdbios", "System Card 3" },
      { "cdspeed", "1" }, { "cddavolume", "100" }, { "adpcmvolume", "100" }, { "cdpsgvolume", "100" },
      { "default_joypad_type_p1", "2 Buttons" }, { "default_joypad_type_p2", "2 Buttons" } };
   struct retro_variable *v = data; unsigned i;
   if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE && v && v->key && !strncmp(v->key, "pce_fast_", 9))
      for (i = 0; i < sizeof(fixed) / sizeof(*fixed); i++)
         if (!strcmp(v->key + 9, fixed[i][0])) { v->value = fixed[i][1]; return true; }
   if (cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) { *(const char **)data = bios_dir(); return true; }
   /* the game is opened by the path that retro_load_game() below works out */
   if (cmd == RETRO_ENVIRONMENT_GET_GAME_INFO_EXT || cmd == RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE) return false;
   return front_env(cmd, data);
}

/* ---- CD games need the System Card, which is not included: look for the player's own copy on the USB drive ---- */
static int card_score(const char *n, const char *path)   /* 0 = not a System Card; the higher the better */
{
   struct stat st; size_t l = strlen(n); int v;
   if (n[0] == '.' || l < 5 || strcasecmp(n + l - 4, ".pce")) return 0;
   if (strcasestr(n, "syscard")) v = strcasestr(n, "syscard3") ? 3 : 1;
   else if (strcasestr(n, "system card") || strcasestr(n, "cd-rom system") || strcasestr(n, "cd-rom2 system"))
      v = strcasestr(n, "super") || strcasestr(n, "v3") || strcasestr(n, "card 3") ? 3 : 1;
   else return 0;
   return stat(path, &st) == 0 && S_ISREG(st.st_mode) && (st.st_size & ~512L) == 262144 ? v : 0;
}
static void card_find(const char *dir, int depth, char *best, int *score)
{
   DIR *d = opendir(dir); struct dirent *e;
   if (!d) return;
   while (*score < 3 && (e = readdir(d)))
   {
      char p[PATH_MAX]; int v; struct stat st;
      if (e->d_name[0] == '.' || (size_t)snprintf(p, sizeof(p), "%s/%s", dir, e->d_name) >= sizeof(p)) continue;
      if ((v = card_score(e->d_name, p)) > *score) { *score = v; strcpy(best, p); }
      else if (depth > 0 && (e->d_type == DT_DIR || (e->d_type == DT_UNKNOWN && stat(p, &st) == 0 && S_ISDIR(st.st_mode))))
         card_find(p, depth - 1, best, score);
   }
   closedir(d);
}
static bool card_ready(const char *game)
{
   char best[PATH_MAX] = "", dir[PATH_MAX], roots[1024], *s, *save = NULL; int score = 0; const char *e = getenv("PCE_ROOTS");
   snprintf(dir, sizeof(dir), "%s", game);
   if ((s = strrchr(dir, '/'))) { *s = 0; card_find(dir, 1, best, &score); }
   snprintf(roots, sizeof(roots), "%s", e ? e : "");
   for (s = strtok_r(roots, " ", &save); s && score < 3; s = strtok_r(NULL, " ", &save)) card_find(s, 2, best, &score);
   mkdir(bios_dir(), 0755); snprintf(dir, sizeof(dir), "%s/syscard3.pce", bios_dir()); unlink(dir);
   if (!score) { SAY("MISSING SYSTEM CARD: CD games need a file named syscard3.pce on the USB drive\n"); return false; }
   SAY("System Card: %s\n", best);
   return symlink(best, dir) == 0;
}

/* ---- the public functions that differ from the emulator's ---- */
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
RETRO_API void retro_set_environment(retro_environment_t cb) { front_env = cb; bpce_set_environment(on_env); }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { front_video = cb; bpce_set_video_refresh(on_video); }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { front_poll = cb; bpce_set_input_poll(on_poll); }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { (void)cb; bpce_set_input_state(on_state); }
/* HDMI carries the sound, and it is only set up properly when the display is switched on while the sound is already open
 * (the Doom edition gave static the other way round). So the first moments are silence, the display is switched on
 * during that, and only then the game starts. */
static retro_audio_sample_batch_t front_batch;
static int boot, boot_ready; static bool booting;
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { front_batch = cb; bpce_set_audio_sample_batch(cb); }
static bool start_up(void)                               /* true while the game has to wait */
{
   static const int16_t silence[735 * 2]; bool ready;
   if (!booting) return false;
   if (boot++ == 0) boot_ready = 0;
   if (boot == 30 && !vrunning)
   {
      vquit = vnew = vready = false;
      vrunning = pthread_create(&vthread, NULL, video_main, NULL) == 0;
   }
   pthread_mutex_lock(&vlock); ready = vready; pthread_mutex_unlock(&vlock);
   if (ready && boot > 30 && !boot_ready) { boot_ready = boot; SAY("display on, after %d frames of silence\n", boot); }
   if ((boot_ready && boot >= boot_ready + 30) || boot >= 600) { booting = false; return false; }
   if (front_batch) front_batch(silence, 735);           /* one frame of sound, which also keeps the time */
   return true;
}
RETRO_API bool retro_load_game(const struct retro_game_info *g)
{
   static char path[PATH_MAX]; struct retro_game_info mine = {0}; const char *x; int k = read_switches();
   /* the launcher makes a link with a cleaned-up name, which names the save; a disc's tracks are next to the real file */
   if (!g || !g->path || !realpath(g->path, path)) return false;
   x = strrchr(path, '.');
   if (x && strcasecmp(x, ".pce") && !card_ready(path)) return false;
   turbo = false; pause_down = k > 0 && (k & 4); memset(turbo_held, 0, sizeof(turbo_held));
   mine.path = path;
   if (!bpce_load_game(&mine)) { SAY("this game could not be started: %s\n", path); return false; }
   SAY("started %s, switches %d\n", path, k);
   boot = 0; booting = true;
   return true;
}
RETRO_API void retro_run(void) { if (!start_up()) bpce_run(); }
RETRO_API void retro_unload_game(void) { stop(); bpce_unload_game(); }
RETRO_API void retro_deinit(void) { stop(); bpce_deinit(); }
