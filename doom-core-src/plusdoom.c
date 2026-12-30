/* Atari 7800+ wrapper for PrBoom: Doom, Doom II, Final Doom, Heretic, Hexen, Freedoom and add-on WADs. RetroArch on
 * this console runs with the null video driver, so this draws with SDL2 itself and reads the controllers and console
 * switches directly. It also finds the game that an add-on WAD needs. PrBoom's own source is not changed:
 * build-doom.sh compiles its libretro.c with these retro_* functions renamed to prb_*, and this file supplies the
 * public ones. Licence: GPL version 2 or later, the same as PrBoom. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <limits.h>
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/inotify.h>
#include <poll.h>
#include <sched.h>
#include <linux/joystick.h>
#include <libretro.h>
/* PrBoom: game state, menu state and the keys its own settings give each action */
#include "doomstat.h"
#include "d_event.h"
#include "d_main.h"
#include "p_pspr.h"
#include "r_state.h"
extern int god_health, leveltime;
extern int autorun, render_aspect, messageToPrint;
extern dbool messageNeedsInput;
extern int key_up, key_down, key_left, key_right, key_strafeleft, key_straferight, key_fire, key_use, key_map,
   key_weaponcycleup, key_menu_up, key_menu_down, key_menu_left, key_menu_right, key_menu_enter, key_menu_backspace,
   key_menu_escape, key_inv_left, key_inv_right, key_use_artifact, key_jump, key_fly_up, key_fly_down;
void I_SetAspectRatio(void);
dbool prb_I_StartDisplay(void); int D_MeltRunning(void);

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
enum { SCRW = 1280, SCRH = 720, MAXW = 448, MAXH = 240, SX = 3, SY = 4 };

void prb_set_video_refresh(retro_video_refresh_t); void prb_set_input_poll(retro_input_poll_t);
void prb_set_input_state(retro_input_state_t); bool prb_load_game(const struct retro_game_info *);
void prb_unload_game(void); void prb_deinit(void); void prb_set_environment(retro_environment_t); void prb_set_audio_sample_batch(retro_audio_sample_batch_t); void prb_run(void);

#define SAY(...) dprintf(2, "[plusdoom] " __VA_ARGS__)

/* Four seconds after the start, the console ties RetroArch's main thread, which runs the game, to processor 1. Threads
 * made after that inherit it, and Doom takes longer than that to load, so they would all share one processor. This moves
 * a thread (0 = the calling one) to the other processors, and returns the ones it could use before. */
enum { GAME_CPU = 1 };
static unsigned leave_game_cpu(pid_t tid)
{
   cpu_set_t was, now; unsigned mask = 0; int i;
   if (sched_getaffinity(tid, sizeof(was), &was)) return 0;
   CPU_ZERO(&now);
   for (i = 0; i < 4; i++) { if (CPU_ISSET(i, &was)) mask |= 1u << i; if (i != GAME_CPU) CPU_SET(i, &now); }
   if (sched_setaffinity(tid, sizeof(now), &now)) SAY("cannot move a thread: %s\n", strerror(errno));
   return mask;
}
static void spread_threads(void)                         /* every thread except the one that runs the game */
{
   DIR *d = opendir("/proc/self/task"); struct dirent *e; pid_t me = (pid_t)syscall(SYS_gettid); int n = 0, tied = 0;
   if (!d) return;
   while ((e = readdir(d)))
   {
      pid_t t = (pid_t)atoi(e->d_name);
      if (t <= 0 || t == me) continue;
      n++; if (leave_game_cpu(t) == 1u << GAME_CPU) tied++;
   }
   closedir(d);
   SAY("%d other threads, %d of them were tied to the game's processor\n", n, tied);
}

/* ---- video: own thread, so vsync never slows the game or its sound ---- */
static retro_video_refresh_t front_video;
static pthread_t       vthread;
static pthread_mutex_t vlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  vcond = PTHREAD_COND_INITIALIZER;
static bool     vrunning, vquit, vnew, vready, vwide = true;
static uint16_t vbuf[MAXW * MAXH];
static unsigned vw = 320, vh = 200;

static void *video_main(void *arg)
{
   static uint16_t local[MAXW * MAXH], big[MAXW * SX * MAXH * SY];
   void *win = NULL, *ren = NULL, *tex = NULL; unsigned tw = 0, th = 0; int tsoft = -1;
   SAY("picture thread could use processors %#x\n", leave_game_cpu(0));
   SDL_SetHint("SDL_NO_SIGNAL_HANDLERS", "1");          /* leave SIGTERM to RetroArch */
   if (SDL_Init(0x20) == 0)
   {
      win = SDL_CreateWindow("doom", 0x1FFF0000, 0x1FFF0000, SCRW, SCRH, 4);
      if (win) ren = SDL_CreateRenderer(win, -1, 6);
      if (win && !ren) ren = SDL_CreateRenderer(win, -1, 1);
   }
   if (!ren) dprintf(2, "[plusdoom] video failed: %s\n", SDL_GetError());
   else
   {
      SDL_ShowCursor(0);                                 /* a black picture: this switches the display on */
      SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
      SDL_RenderClear(ren); SDL_RenderPresent(ren);
   }
   pthread_mutex_lock(&vlock); vready = true; pthread_cond_broadcast(&vcond); pthread_mutex_unlock(&vlock);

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

      /* The picture always fills the height. At 16:9 PrBoom draws a wider view, which fills the screen; at 4:3 it is
       * the shape of an old monitor. It is enlarged first (3x across, 4x down), so that its
       * pixels come out even. */
      SDL_Rect dst; dst.w = wide ? SCRW : 960; dst.h = SCRH;
      dst.x = (SCRW - dst.w) / 2; dst.y = (SCRH - dst.h) / 2;
      int soft = dst.w % w || dst.h % h;
      if (!tex || w != tw || h != th || soft != tsoft)
      {
         if (tex) SDL_DestroyTexture(tex);
         SDL_SetHint("SDL_RENDER_SCALE_QUALITY", soft ? "1" : "0");
         tex = SDL_CreateTexture(ren, PF_RGB565, 1, soft ? w * SX : w, soft ? h * SY : h);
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
            for (x = 0; x < w; x++, o += SX) { uint16_t c = *s++; o[0] = o[1] = o[2] = c; }
            for (k = 1; k < SY; k++, o += w * SX) memcpy(o, row, w * SX * 2);
         }
         SDL_UpdateTexture(tex, NULL, big, w * SX * 2);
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

/* When the game falls behind, the sound buffer runs low and the music would slow down. Then every second picture is left
 * out, which saves the time to draw it; the game and its sound carry on at full speed. Never two in a row, and never
 * between levels, where the screen melts. */
static double cpu_time(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static unsigned sound_level = 100, sound_low = 100, skipped; static double draw_from, draw_time;
static void RETRO_CALLCONV on_sound_level(bool active, unsigned percent, bool empty)
{ (void)empty; sound_level = active ? percent : 100; if (sound_level < sound_low) sound_low = sound_level; }
dbool I_StartDisplay(void)                               /* PrBoom asks this before it draws; false = no picture now */
{
   static bool last;
   if (!last && sound_level < 50 && gamestate == GS_LEVEL && wipegamestate == GS_LEVEL && !D_MeltRunning())
   { last = true; skipped++; return false; }
   last = false; draw_from = cpu_time();
   return prb_I_StartDisplay();
}

static void on_video(const void *data, unsigned w, unsigned h, size_t pitch)
{
   if (draw_from > 0) { draw_time += cpu_time() - draw_from; draw_from = 0; }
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
static bool       pads_ready;
static time_t     next_scan;
static retro_input_poll_t front_poll;
enum { UP, DOWN, LEFT, RIGHT, F1, F2, SELECT, RESET, PAUSE, NBTN };      /* what the player can press */
enum { P_USE = NBTN, P_WEAPON, P_MAP, P_MENU, NSRC };                    /* short key presses made by this file */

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
   unsigned r = 0;
   if (p->ax[axis] < -16000) r |= 1u << LEFT;
   if (p->ax[axis] >  16000) r |= 1u << RIGHT;
   if (p->ax[axis + 1] < -16000) r |= 1u << UP;
   if (p->ax[axis + 1] >  16000) r |= 1u << DOWN;
   if (p->btn >> button & 1) r |= 1u << F1;
   if (p->btn >> (button + 1) & 1) r |= 1u << F2;
   return r;
}

/* Every button or short press holds at most one PrBoom key down, and always releases the key that it pressed */
static int held[NSRC], pulse_left[NSRC];
static void post(evtype_t type, int key) { event_t e = {0}; e.type = type; e.data1 = key; D_PostEvent(&e); }
static void bind(int src, int key)
{
   if (held[src] == key) return;
   if (held[src]) post(ev_keyup, held[src]);
   held[src] = key;
   if (key) post(ev_keydown, key);
}
static void pulse(int src, int key) { bind(src, 0); bind(src, key); pulse_left[src] = 4; }  /* at least one game step */

static void controls(unsigned now)
{
   static unsigned was; static bool was_menu, f2_game, f2_moved, sel_used; static int hold[4];
   bool menu = menuactive != mnact_inactive, ask = messageToPrint && messageNeedsInput, sel = now >> SELECT & 1;
   unsigned down = now & ~was, up = was & ~now; int i;
   was = now;
   for (i = P_USE; i < NSRC; i++) if (pulse_left[i] && !--pulse_left[i]) bind(i, 0);
   if (menu != was_menu)                                 /* a button held since before must be pressed again */
   { was_menu = menu; f2_game = false; sel_used = true; for (i = 0; i < NBTN; i++) bind(i, 0); }

   if (down & 1u << PAUSE) pulse(P_MENU, ask ? 'n' : key_menu_escape);
   if (up & 1u << F1) bind(F1, 0);
   if (up & 1u << F2)
   { bind(F2, 0); if (f2_game && !f2_moved) pulse(P_USE, key_use); f2_game = false; }
   if (menu)
   {
      const int mk[4] = { key_menu_up, key_menu_down, key_menu_left, key_menu_right };
      for (i = 0; i < 4; i++)
      {
         if (down >> i & 1) { hold[i] = 0; bind(i, mk[i]); }
         else if (!(now >> i & 1)) bind(i, 0);
         else if (held[i] && ++hold[i] >= 24) { hold[i] = 16; post(ev_keydown, held[i]); }     /* repeats */
      }
      if (down & 1u << F1) bind(F1, ask ? 'y' : key_menu_enter);
      if (down & 1u << F2) bind(F2, ask ? 'n' : key_menu_backspace);
      return;
   }

   if (down & 1u << SELECT) sel_used = false;
   if (down & 1u << RESET) { if (sel) sel_used = true; else pulse(P_MAP, key_map); }  /* both: leaving the game */
   if ((up & 1u << SELECT) && !sel_used) pulse(P_WEAPON, key_weaponcycleup);
   if (sel && raven)                                     /* Heretic and Hexen: SELECT held = items */
   {
      const int sk[4] = { key_fly_up, key_fly_down, key_inv_left, key_inv_right };
      for (i = 0; i < 4; i++) bind(i, now >> i & 1 ? sk[i] : 0);
      if (down & 1u << F1) bind(F1, key_use_artifact);
      if ((down & 1u << F2) && hexen) bind(F2, key_jump);
      if (now & 63) sel_used = true;
      return;
   }
   if (down & 1u << F1) bind(F1, key_fire);
   if (down & 1u << F2) { f2_game = true; f2_moved = false; }
   if (f2_game && (now & (1u << LEFT | 1u << RIGHT))) f2_moved = true;
   bind(UP, now >> UP & 1 ? key_up : 0); bind(DOWN, now >> DOWN & 1 ? key_down : 0);
   bind(LEFT, now >> LEFT & 1 ? (f2_game ? key_strafeleft : key_left) : 0);
   bind(RIGHT, now >> RIGHT & 1 ? (f2_game ? key_straferight : key_right) : 0);
}

/* ---- switches that change the game: left difficulty B = run (A = walk), right difficulty B = god mode, all weapons and unlimited ammunition ---- */
static bool want_run, want_god, want_weapons, had_weapons; static unsigned given; static int last_time;
static bool in_game(int w)                               /* does this game have that weapon? */
{
   if (hexen) return w <= WP_FOURTH;
   if (heretic) return w != HERETIC_WP_BEAK && !(gamemode == shareware && w >= WP_MISSILE && w <= WP_BFG);
   return !((w == WP_PLASMA || w == WP_BFG) && gamemode == shareware) && !(w == WP_SUPERSHOTGUN && gamemode != commercial);
}
static void modes(void)                                  /* before every frame, so it also holds after dying, loading or a new level */
{
   player_t *p = &players[consoleplayer]; int i; bool god = want_god, jump;
   autorun = want_run;
   if (gamestate != GS_LEVEL || !usergame || demoplayback || netgame || !p->mo || p->playerstate != PST_LIVE) return;
   if (p->chickenTics || p->morphTics) return;           /* Heretic and Hexen: wait until the player is no animal */

   /* The last level of Doom's first episode ends only when its floor has nearly killed the player */
   if (!heretic && !hexen && p->mo->subsector->sector->special == 11) god = false;
   if (god != !!(p->cheats & CF_GODMODE))
   {
      p->cheats ^= CF_GODMODE; p->message = god ? "God mode on" : "God mode off";
      if (god && p->health < god_health) p->health = p->mo->health = god_health;
   }

   jump = leveltime < last_time || leveltime > last_time + 1; last_time = leveltime;
   if (jump && leveltime > 5 && !hexen) given = 0;       /* a loaded game: its weapons are the player's own */
   if (want_weapons)
   {
      for (i = 0; i < NUMWEAPONS; i++) if (in_game(i) && !p->weaponowned[i]) { p->weaponowned[i] = true; given |= 1u << i; }
      /* unlimited ammunition: filled up before every frame */
      if (hexen) p->mana[MANA_1] = p->mana[MANA_2] = p->maxmana;
      else for (i = 0; i < NUMAMMO; i++) if (p->ammo[i] < p->maxammo[i]) p->ammo[i] = p->maxammo[i];
      if (!had_weapons) p->message = god ? "God mode, all weapons, unlimited ammo" : "All weapons on";
   }
   else if (had_weapons)                                 /* take back only what the switch gave */
   {
      for (i = 0; i < NUMWEAPONS; i++) if (given >> i & 1) p->weaponowned[i] = false;
      if (p->pendingweapon < NUMWEAPONS && !p->weaponowned[p->pendingweapon]) p->pendingweapon = WP_NOCHANGE;
      if (!p->weaponowned[p->readyweapon] && p->pendingweapon == WP_NOCHANGE)
         p->pendingweapon = hexen ? WP_FIRST : (weapontype_t)P_SwitchWeapon(p);
      given = 0; p->message = "Normal game";
   }
   had_weapons = want_weapons;
}

static void on_poll(void)
{
   struct timespec t; int i, k; unsigned now = 0;
   if (front_poll) front_poll();
   if (!pads_ready) { for (i = 0; i < NPADS; i++) pads[i].fd = -1; pads_ready = true; next_scan = 0; }
   clock_gettime(CLOCK_MONOTONIC, &t);
   if (t.tv_sec >= next_scan) { pads_scan(); next_scan = t.tv_sec + 2; }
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
      now |= port_state(p, 0, 0) | port_state(p, 6, 12); /* one player, with a controller in either port */
   }
   if ((k = read_switches()) >= 0)
   {
      if (k & 1) now |= 1u << SELECT;
      if (k & 2) now |= 1u << RESET;
      if (k & 4) now |= 1u << PAUSE;
      want_run = !(k & 16); want_god = want_weapons = !(k & 32);     /* left and right difficulty: clear = B = on */
      if (vwide != !!(k & 64))                           /* bit 6: set = 16:9, clear = 4:3 */
      {
         pthread_mutex_lock(&vlock);
         vwide = !!(k & 64); vnew = true;
         pthread_cond_signal(&vcond);
         pthread_mutex_unlock(&vlock);
      }
   }
   controls(now);
}
static int16_t on_state(unsigned port, unsigned device, unsigned index, unsigned id)
{ (void)port; (void)device; (void)index; (void)id; return 0; }           /* all input goes through controls() */

static retro_environment_t front_env;
static bool on_env(unsigned cmd, void *data)
{
   if (cmd == RETRO_ENVIRONMENT_GET_CURRENT_SOFTWARE_FRAMEBUFFER || cmd == RETRO_ENVIRONMENT_SET_HW_RENDER) return false;
   if (cmd == RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO)
   {
      /* PrBoom sends this when the picture gets wider. RetroArch would close and reopen its sound output for it, but
       * only this file draws the picture, and the frame and sound rates stay the same. */
      const struct retro_system_av_info *a = data;
      if (a) SAY("picture %ux%u, %g frames and %g samples a second\n", a->geometry.base_width, a->geometry.base_height, a->timing.fps, a->timing.sample_rate);
      return true;
   }
   if (!front_env(cmd, data)) return false;
   /* RetroArch says "no video" because of its null driver */
   if (cmd == RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE && data) *(int *)data |= 1;
   return true;
}

/* ---- finding the files a game needs ---- */
enum { W_BAD, W_IWAD, W_PWAD };                          /* a complete game, or an add-on */
struct wad { int type; bool exmy, mapxx, heretic, hexen, palette; };

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static struct wad wad_info(const char *path)
{
   struct wad w = {0}; uint8_t h[12], e[16]; uint32_t n; FILE *f = fopen(path, "rb");
   if (!f) return w;
   if (fread(h, 1, 12, f) == 12 && !memcmp(h + 1, "WAD", 3) && (h[0] == 'I' || h[0] == 'P')
       && fseek(f, (long)le32(h + 8), SEEK_SET) == 0)
   {
      w.type = h[0] == 'I' ? W_IWAD : W_PWAD;
      for (n = le32(h + 4); n && fread(e, 1, 16, f) == 16; n--)
      {
         char s[9] = {0}; int i;
         for (i = 0; i < 8 && e[8 + i] && e[8 + i] != ' '; i++) s[i] = e[8 + i] >= 'a' && e[8 + i] <= 'z' ? e[8 + i] - 32 : e[8 + i];
#define DIGIT(c) ((c) >= '0' && (c) <= '9')
         if (s[0] == 'E' && DIGIT(s[1]) && s[2] == 'M' && DIGIT(s[3]) && !s[4]) w.exmy = true;
         else if (!strncmp(s, "MAP", 3) && DIGIT(s[3]) && DIGIT(s[4]) && !s[5]) w.mapxx = true;
         else if (!strncmp(s, "MUS_E", 5) || !strcmp(s, "M_HTIC")) w.heretic = true;
         else if (!strcmp(s, "CLUS1MSG")) w.hexen = true;
         else if (!strcmp(s, "PLAYPAL")) w.palette = true;
      }
   }
   fclose(f);
   return w;
}

/* Every .wad, .deh and .bex file on the USB drives, down to five folders */
enum { MAXFILES = 4000 };
static char *files[MAXFILES]; static int nfiles;
static const char *leaf(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static const char *ext(const char *p) { const char *s = strrchr(leaf(p), '.'); return s ? s : ""; }
static bool wanted(const char *p) { return !strcasecmp(ext(p), ".wad") || !strcasecmp(ext(p), ".deh") || !strcasecmp(ext(p), ".bex"); }
static void walk(const char *dir, int depth)
{
   DIR *d = opendir(dir); struct dirent *e; char p[PATH_MAX]; struct stat st;
   if (!d) return;
   while ((e = readdir(d)) && nfiles < MAXFILES)
   {
      if (e->d_name[0] == '.' || !strcasecmp(e->d_name, "System Volume Information") || !strcasecmp(e->d_name, "$RECYCLE.BIN")) continue;
      if (e->d_type == DT_REG && !wanted(e->d_name)) continue;       /* quick, even with thousands of other games */
      if (snprintf(p, sizeof(p), "%s/%s", dir, e->d_name) >= (int)sizeof(p) || stat(p, &st)) continue;
      if (S_ISDIR(st.st_mode)) { if (depth < 5) walk(p, depth + 1); }
      else if (wanted(p)) files[nfiles++] = strdup(p);
   }
   closedir(d);
}
static bool same_dir(const char *p, const char *dir) { size_t n = strlen(dir); return leaf(p) == p + n + 1 && !strncmp(p, dir, n); }

/* A file by its name, in any letter case: in the add-on's own folder if it is there, else anywhere on the drives */
static const char *find_name(const char *name, const char *dir)
{
   const char *r = NULL; int i;
   for (i = 0; i < nfiles; i++)
      if (!strcasecmp(leaf(files[i]), name)) { if (same_dir(files[i], dir)) return files[i]; if (!r) r = files[i]; }
   return r;
}

static const char *find_base(const struct wad *a, const char *dir)
{
   static const char *const d1[] = { "doom.wad", "doomu.wad", "udoom.wad", "bfgdoom.wad", "freedoom1.wad", "freedoom.wad", "doom1.wad", NULL };
   static const char *const d2[] = { "doom2.wad", "doom2f.wad", "bfgdoom2.wad", "plutonia.wad", "tnt.wad", "freedoom2.wad", NULL };
   static const char *const he[] = { "heretic.wad", "heretic1.wad", "blasphem.wad", NULL };
   bool raven_ep = a->exmy && a->heretic; const char *const *l = raven_ep ? he : a->exmy && !a->mapxx ? d1 : d2;
   int pass, i;
   SAY("this add-on is for %s\n", l == he ? "Heretic" : l == d1 ? "Doom" : "Doom II");
   /* an add-on without levels works with either Doom game */
   for (pass = 0; pass < 2; pass++)
   {
      for (; *l; l++) { const char *p = find_name(*l, dir); if (p && wad_info(p).type) return p; }
      if (a->exmy || a->mapxx || pass) break;
      l = d1;
   }
   for (i = 0; i < nfiles; i++)                          /* a game under another file name */
   {
      struct wad w;
      if (strcasecmp(ext(files[i]), ".wad") || (w = wad_info(files[i])).type != W_IWAD || !w.palette) continue;
      if (raven_ep ? w.heretic && w.exmy : a->exmy && !a->mapxx ? w.exmy && !w.heretic : w.mapxx && !w.hexen) return files[i];
   }
   return NULL;
}

/* One line of a text file without its line end, spaces around it or a byte order mark; false at the end */
static bool text_line(FILE *f, char *b, int size)
{
   char *s = b; size_t n;
   if (!fgets(b, size, f)) return false;
   if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
   while (*s == ' ' || *s == '\t') s++;
   n = strlen(s); while (n && strchr(" \t\r\n", s[n - 1])) n--;
   memmove(b, s, n); b[n] = 0;
   for (s = b; *s; s++) if (*s == '\\') *s = '/';
   return true;
}

/* Writes the list of files that PrBoom loads (game first, then add-ons and patches) to `out`. Returns 1 if it did,
 * 0 if PrBoom can load the file by itself, and -1 if something is missing. */
static int make_list(const char *given, char *out, size_t outsize)
{
   enum { MAXLIST = 30 };
   char path[PATH_MAX], dir[PATH_MAX], line[PATH_MAX], p[PATH_MAX + 16], stem[256]; const char *list[MAXLIST], *base = NULL;
   const char *roots = getenv("DOOM_ROOTS"), *tmp = getenv("PLUS_DOOMDIR"); int n = 0, i; struct wad all = {0}, w; FILE *f;
   if (!realpath(given, path)) { SAY("cannot read %s\n", given); return -1; }
   strcpy(dir, path); *strrchr(dir, '/') = 0;
   nfiles = 0; walk(dir, 0);
   while (roots && *roots)
   {
      size_t k = strcspn(roots, " ");
      if (k && k < sizeof(p)) { memcpy(p, roots, k); p[k] = 0; if (strcmp(p, dir)) walk(p, 0); }
      roots += k; roots += strspn(roots, " ");
   }

   if (!strcasecmp(ext(path), ".m3u"))
   {
      if (!(f = fopen(path, "r"))) { SAY("cannot read %s\n", path); return -1; }
      while (n < MAXLIST && text_line(f, line, sizeof(line)))
      {
         const char *q;
         if (!line[0] || line[0] == '#') continue;
         snprintf(p, sizeof(p), "%s/%s", dir, line);
         if (!access(p, R_OK)) q = strdup(p); else q = find_name(leaf(line), dir);
         if (!q) { SAY("MISSING FILE: %s, listed in %s, is not on the USB drive\n", line, leaf(path)); fclose(f); return -1; }
         list[n++] = q;
      }
      fclose(f);
      if (!n) { SAY("%s lists no files\n", leaf(path)); return -1; }
   }
   else list[n++] = path;

   for (i = 0; i < n; i++)
   {
      if (strcasecmp(ext(list[i]), ".wad")) continue;
      w = wad_info(list[i]);
      if (!w.type) { SAY("%s is not a WAD file, or it is damaged\n", leaf(list[i])); return -1; }
      if (w.type == W_IWAD && !base) { base = list[i]; continue; }
      all.exmy |= w.exmy; all.mapxx |= w.mapxx; all.heretic |= w.heretic; all.palette |= w.palette;
   }
   if (!base)
   {
      snprintf(p, sizeof(p), "%.*s.game.txt", (int)(ext(path) - path), path);
      if ((f = fopen(p, "r")))
      {
         while (text_line(f, line, sizeof(line) - 4) && !line[0]) {}
         fclose(f);
         if (line[0])
         {
            if (!*ext(line)) strcat(line, ".wad");
            if (!(base = find_name(leaf(line), dir)) || !wad_info(base).type)
            { SAY("MISSING GAME: %s asks for %s, which is not on the USB drive\n", leaf(p), leaf(line)); return -1; }
         }
      }
   }
   if (!base && !(base = find_base(&all, dir)))
   {
      if (n == 1 && all.palette) { SAY("%s: no other game found, so trying it as a complete game\n", leaf(path)); return 0; }
      SAY("MISSING GAME: %s is an add-on. Put the game it needs (%s) on the USB drive\n", leaf(path),
          all.exmy && all.heretic ? "HERETIC.WAD" : all.exmy && !all.mapxx ? "DOOM.WAD" : "DOOM2.WAD");
      return -1;
   }

   if (!tmp) tmp = "/tmp/plusdoom";
   snprintf(p, sizeof(p), "%s/play", tmp); mkdir(tmp, 0777); mkdir(p, 0777);
   snprintf(stem, sizeof(stem), "%.*s", (int)(ext(given) - leaf(given)), leaf(given));   /* also names the save folder */
   if (snprintf(out, outsize, "%s/%s.m3u", p, stem) >= (int)outsize || !(f = fopen(out, "w"))) { SAY("cannot write %s\n", out); return -1; }
   fprintf(f, "%s\n", base); SAY("game: %s\n", base);
   for (i = 0; i < n; i++) if (list[i] != base) { fprintf(f, "%s\n", list[i]); SAY("with: %s\n", list[i]); }
   if (list[0] == path)                                  /* a patch with the same name as the WAD goes with it */
      for (i = 0; i < 2; i++)
      {
         const char *q; snprintf(line, sizeof(line), "%.*s%s", (int)(ext(path) - leaf(path)), leaf(path), i ? ".bex" : ".deh");
         if ((q = find_name(line, dir)) && same_dir(q, dir)) { fprintf(f, "%s\n", q); SAY("with: %s\n", q); }
      }
   return fclose(f) ? -1 : 1;
}

/* Reads the files once, so that they are in memory and play does not wait for the USB drive. Very large ones only partly:
 * the system drops what it has no room for, and reads it again when needed. */
static void preload(const char *listfile)
{
   static char b[65536]; char p[PATH_MAX]; long left = 64L << 20; ssize_t n; int fd; FILE *f = fopen(listfile, "r");
   if (!f) return;
   while (left > 0 && fgets(p, sizeof(p), f))
   {
      p[strcspn(p, "\n")] = 0;
      if ((fd = open(p, O_RDONLY | O_CLOEXEC)) < 0) continue;
      while (left > 0 && (n = read(fd, b, sizeof(b))) > 0) left -= n;
      close(fd);
   }
   fclose(f);
}

/* Writes a saved game out to the console's memory as soon as it is complete, so that switching off does not lose it.
 * It has its own thread, because the write can take a moment. */
static pthread_t wthread; static bool wrunning; static volatile bool wquit; static char wdir[PATH_MAX + 300];
static void *save_main(void *arg)
{
   int fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK), d = open(wdir, O_RDONLY | O_DIRECTORY | O_CLOEXEC); char b[4096];
   if (fd >= 0 && d >= 0 && inotify_add_watch(fd, wdir, IN_CLOSE_WRITE) >= 0)
      while (!wquit)
      {
         struct pollfd p = { fd, POLLIN, 0 };
         if (poll(&p, 1, 500) <= 0) continue;
         while (read(fd, b, sizeof(b)) > 0) {}
         syncfs(d); SAY("saved game written\n");
      }
   if (fd >= 0) close(fd);
   if (d >= 0) close(d);
   return arg;
}

/* ---- the public functions that differ from PrBoom's ---- */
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
   if (wrunning) { wquit = true; pthread_join(wthread, NULL); wrunning = false; }
}
RETRO_API void retro_set_environment(retro_environment_t cb) { front_env = cb; prb_set_environment(on_env); }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { front_video = cb; prb_set_video_refresh(on_video); }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { front_poll = cb; prb_set_input_poll(on_poll); }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { (void)cb; prb_set_input_state(on_state); }
/* HDMI carries the sound, and on this console it is only set up properly when the display is switched on while the sound
 * is already open. The other way round there is nothing but static. So the first moments are silence, the display is
 * switched on during that, and only then the game starts. */
static retro_audio_sample_batch_t front_batch;
static int boot, boot_ready; static bool booting;
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { front_batch = cb; prb_set_audio_sample_batch(cb); }
static bool start_up(void)                               /* true while the game has to wait */
{
   static const int16_t silence[735 * 2]; bool ready;
   if (!booting) return false;
   if (boot++ == 0) { boot_ready = 0; SAY("sound open\n"); }
   if (boot == 30 && !vrunning)
   {
      vquit = vnew = vready = false;
      vrunning = pthread_create(&vthread, NULL, video_main, NULL) == 0;
   }
   pthread_mutex_lock(&vlock); ready = vready; pthread_mutex_unlock(&vlock);
   if (ready && boot > 30 && !boot_ready) { boot_ready = boot; SAY("display on, after %d frames of silence\n", boot); }
   if ((boot_ready && boot >= boot_ready + 30) || boot >= 600) { booting = false; spread_threads(); return false; }
   if (front_batch) front_batch(silence, 735);           /* one frame of sound, which also keeps the time */
   return true;
}
RETRO_API bool retro_load_game(const struct retro_game_info *g)
{
   static char play[PATH_MAX + 300]; struct retro_game_info mine = {0}; int r;
   if (!g || !g->path || (r = make_list(g->path, play, sizeof(play))) < 0) return false;
   mine.path = r ? play : g->path;
   if (r) preload(play);
   if (!prb_load_game(&mine)) { SAY("PrBoom could not start this game; its reason is above\n"); return false; }
   boot = 0; booting = true; given = 0; had_weapons = false; last_time = -1;
   {
      struct retro_audio_buffer_status_callback b = { on_sound_level };
      sound_level = 100;
      if (!front_env(RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK, &b)) SAY("the sound level is not known\n");
   }
   {
      const char *sd = NULL, *n = leaf(mine.path);
      if (front_env(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &sd) && sd)
      {
         snprintf(wdir, sizeof(wdir), "%s/%.*s", sd, (int)(ext(mine.path) - n), n);
         wquit = false; wrunning = pthread_create(&wthread, NULL, save_main, NULL) == 0;
      }
   }
   return true;
}
/* For the log: how fast the game runs, and how long PrBoom needs for a frame (over 16.7 ms is too slow) */
static double run_first, run_last, run_busy, run_worst; static unsigned run_frames, run_slow;
static double seconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void run_report(void)
{
   if (run_frames > 1 && run_last > run_first)
      SAY("%u frames, %.1f a second; %.1f ms each, longest %.1f ms, %u too slow\n", run_frames,
          (run_frames - 1) / (run_last - run_first), run_busy * 1000 / run_frames, run_worst * 1000, run_slow);
   run_frames = run_slow = 0; run_busy = run_worst = 0;
}
RETRO_API void retro_run(void)
{
   static double part_cpu, part_worst; static unsigned part, lines; double a, b, c;
   if (start_up()) { part = lines = skipped = 0; part_cpu = part_worst = draw_time = 0; sound_low = 100; return; }
   a = seconds(); c = cpu_time();
   if (render_aspect != vwide) { render_aspect = vwide; I_SetAspectRatio(); }   /* 16:9: see more at the sides */
   modes();
   prb_run();
   b = seconds() - a;                                    /* includes any wait for the sound output */
   if (!run_frames++) run_first = a;
   run_last = a; run_busy += b; if (b > run_worst) run_worst = b; if (b > 1 / 60.0) run_slow++;
   c = cpu_time() - c; part_cpu += c; if (c > part_worst) part_worst = c;
   if (++part == 300)                                    /* every 5 seconds: was the game too slow? */
   {
      if (sound_low < 50 && lines++ < 60)
         SAY("slow at %.0f s, map %d-%d: sound down to %u%%, %u of 300 pictures left out; processor %.1f ms a frame (drawing %.1f), longest %.1f\n",
             a - run_first, gameepisode, gamemap, sound_low, skipped, part_cpu * 1000 / part, draw_time * 1000 / part, part_worst * 1000);
      part = skipped = 0; part_cpu = part_worst = draw_time = 0; sound_low = 100;
   }
}
RETRO_API void retro_unload_game(void) { stop(); run_report(); prb_unload_game(); }
RETRO_API void retro_deinit(void) { stop(); prb_deinit(); }
