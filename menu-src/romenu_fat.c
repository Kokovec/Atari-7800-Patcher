/* Loaded into the game list program (LD_PRELOAD). It makes the program read a FAT16/FAT32 USB drive quickly, and it filters
 * and records the controllers, and lets the player delete a game (both at the end of this file).
 *
 * The list program opens every game only to learn its size. For each open, Linux searches the folder from its beginning,
 * so a folder with 2000 games needs millions of steps (15 seconds on the console for 4000 games). The sizes are also in the
 * folder tables on the drive, next to the names: this reads them from there, through the same cache that Linux uses, and
 * answers the open, lseek and close calls itself. The names still come from Linux. Whatever isn't found here (other file
 * systems, names with unusual characters, a table that makes no sense) is opened the normal way, only slower. So are files with size 0: that is what the table says about
 * a file that Linux has not finished writing. The launcher runs sync first, so the sizes on the drive are current. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/joystick.h>
#include <pthread.h>
#include <time.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#define FAKE 0x6ffffff0            /* the "file" that the program holds while it asks for a size */
#define MAXDIR (65536 * 32)        /* FAT's limit for one folder, in bytes */
typedef struct { char *name; uint32_t size, cluster; int dir; } entry;
typedef struct drive { char dev[256], mp[256]; int fd, fat16; uint32_t sec, clus, fat, data, root, rootlen, nclus; } drive;
typedef struct table { struct table *next; DIR *d; char *path; drive v; entry *e; unsigned n, mask; int top; } table;
static table *open_tables; static uint32_t fake_size; static int quick, slow;
static DIR *(*r_opendir)(const char *); static int (*r_closedir)(DIR *), (*r_open)(const char *, int, ...), (*r_close)(int); static off_t (*r_lseek)(int, off_t, int);
static ssize_t (*r_read)(int, void *, size_t); static void (*r_exit)(int); static void pads_init(void);

__attribute__((constructor)) static void init(void)
{
   r_opendir = dlsym(RTLD_NEXT, "opendir"); r_closedir = dlsym(RTLD_NEXT, "closedir");
   r_open = dlsym(RTLD_NEXT, "open"); r_close = dlsym(RTLD_NEXT, "close"); r_lseek = dlsym(RTLD_NEXT, "lseek");
   r_read = dlsym(RTLD_NEXT, "read"); r_exit = dlsym(RTLD_NEXT, "_exit"); pads_init();
}
static uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }
static int rd(drive *v, void *b, uint32_t n, uint64_t at) { return pread64(v->fd, b, n, at) == (ssize_t)n; }

static int drive_open(drive *v, const char *path)          /* is this folder the top of a mounted FAT drive? */
{
   const char *mounts = getenv("ROMENU_MOUNTS"); char line[1024], type[32]; uint8_t b[512]; int found = 0;
   FILE *f = fopen(mounts ? mounts : "/proc/mounts", "r");
   if (!f) return 0;
   while (fgets(line, sizeof line, f))
      if (sscanf(line, "%255s %255s %31s", v->dev, v->mp, type) == 3 && !strcmp(v->mp, path)) found = !strcmp(type, "vfat");   /* the last one is on top */
   fclose(f);
   if (!found || (v->fd = r_open(v->dev, O_RDONLY | O_LARGEFILE | O_CLOEXEC)) < 0) return 0;
   if (rd(v, b, 512, 0) && b[510] == 0x55 && b[511] == 0xaa)
   {
      uint32_t spc = b[13], fats = b[16], ents = le16(b + 17), fsz = le16(b + 22), total = le16(b + 19), first;
      v->sec = le16(b + 11); v->clus = v->sec * spc; v->fat = le16(b + 14);
      if (!fsz) fsz = le32(b + 36);
      if (!total) total = le32(b + 32);
      if (v->sec >= 512 && v->sec <= 4096 && !(v->sec & (v->sec - 1)) && spc && !(spc & (spc - 1)) && fats && fsz && v->fat)
      {
         v->root = v->fat + fats * fsz; v->rootlen = ents * 32; first = v->root + (v->rootlen + v->sec - 1) / v->sec;
         v->data = first; v->nclus = total > first ? (total - first) / spc : 0; v->fat16 = ents != 0;
         if (!v->fat16) v->root = le32(b + 44);            /* FAT32: the top folder is an ordinary chain of clusters */
         if (v->fat16 ? v->nclus >= 4085 && v->nclus < 65525 : v->nclus > 0) return 1;       /* FAT12 is not handled */
      }
   }
   r_close(v->fd); return 0;
}

static uint8_t *folder_read(drive *v, uint32_t c, int top, uint32_t *len)      /* all of a folder's table */
{
   uint8_t *b = NULL, *nb, q[4]; uint32_t n = 0;
   if (top && v->fat16)
   {
      if ((b = malloc(v->rootlen)) && rd(v, b, v->rootlen, (uint64_t)v->root * v->sec)) { *len = v->rootlen; return b; }
      free(b); return NULL;
   }
   for (;;)
   {
      if (c < 2 || c >= v->nclus + 2 || n + v->clus > MAXDIR + v->clus || !(nb = realloc(b, n + v->clus))) break;
      b = nb;
      if (!rd(v, b + n, v->clus, (uint64_t)v->data * v->sec + (uint64_t)(c - 2) * v->clus)) break;
      n += v->clus;
      if (!rd(v, q, v->fat16 ? 2 : 4, (uint64_t)v->fat * v->sec + (uint64_t)c * (v->fat16 ? 2 : 4))) break;
      c = v->fat16 ? le16(q) : le32(q) & 0x0fffffff;
      if (c >= (v->fat16 ? 0xfff8u : 0x0ffffff8u)) { *len = n; return b; }
   }
   free(b); return NULL;
}

static unsigned hash(const char *s) { unsigned h = 2166136261u; while (*s) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }
static entry *find(table *t, const char *name)
{
   unsigned h;
   if (!t->e) return NULL;
   for (h = hash(name) & t->mask; t->e[h].name; h = (h + 1) & t->mask) if (!strcmp(t->e[h].name, name)) return &t->e[h];
   return NULL;
}

static void folder_parse(table *t, const uint8_t *b, uint32_t len)
{
   static const uint8_t at[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
   uint32_t i, size = 256; int k, want = 0, bad = 1, sum = 0; char ln[261], sn[14]; const uint8_t *p;
   while (size < len / 32 * 2) size *= 2;
   if (!(t->e = calloc(size, sizeof *t->e))) return;
   t->mask = size - 1; ln[0] = 0;
   for (i = 0; i + 32 <= len; i += 32)
   {
      p = b + i;
      if (!p[0]) break;
      if (p[0] == 0xe5) { ln[0] = 0; want = 0; bad = 1; continue; }
      if ((p[11] & 0x3f) == 0x0f)                          /* 13 characters of a long name; the last part comes first */
      {
         int o = p[0] & 0x1f;
         if (p[0] & 0x40) { memset(ln, 0, sizeof ln); want = o; bad = !o || o > 20; sum = p[13]; }
         if (bad || o != want || p[13] != sum) { bad = 1; continue; }
         for (k = 0; k < 13; k++)
         {
            uint32_t u = le16(p + at[k]);
            if (!u) break;
            if (u > 0xff) { want = -100; break; }          /* Linux shows "?" here, so it could not be found anyway */
            ln[(o - 1) * 13 + k] = u;
         }
         want--; continue;
      }
      if (!(p[11] & 8))
      {
         const char *name = NULL; int s = 0, n = 0, high = 0; unsigned h; entry *e;
         for (k = 0; k < 11; k++) s = (((s & 1) << 7) + (s >> 1) + p[k]) & 0xff;
         if (!bad && want == 0 && s == sum && ln[0]) name = ln;
         else if (bad || s != sum)                         /* only a short name; two bits say that a part is in small letters */
         {
            for (k = 0; k < 11; k++)
            {
               int c = p[k], low = p[12] & (k < 8 ? 8 : 16);
               if (k == 8 && p[8] != ' ') sn[n++] = '.';
               if (c == ' ') { if (k < 8) k = 7; else break; continue; }
               if (c >= 0x80 || c == 5) high = 1;
               sn[n++] = low && c >= 'A' && c <= 'Z' ? c + 32 : c;
            }
            sn[n] = 0; if (!high) name = sn;
         }
         if (name && (name = strdup(name)))
         {
            for (h = hash(name) & t->mask; t->e[h].name; h = (h + 1) & t->mask) ;
            e = &t->e[h]; e->name = (char *)name; e->size = le32(p + 28); e->dir = p[11] & 16;
            e->cluster = le16(p + 26) | (t->v.fat16 ? 0 : le16(p + 20) << 16); t->n++;
         }
      }
      ln[0] = 0; want = 0; bad = 1;
   }
}

static table *parent(const char *path, const char **name)  /* the open folder that holds this path */
{
   const char *s = strrchr(path, '/'); table *t;
   if (!s) return NULL;
   *name = s + 1;
   for (t = open_tables; t; t = t->next) if (strlen(t->path) == (size_t)(s - path) && !memcmp(t->path, path, s - path)) return t;
   return NULL;
}

DIR *opendir(const char *path)
{
   DIR *d = r_opendir(path); int keep = errno; table *t, *up; const char *name; entry *e; uint8_t *b; uint32_t len, c = 0;
   if (!d || !(t = calloc(1, sizeof *t))) return d;
   if ((up = parent(path, &name)) && (e = find(up, name)) && e->dir) { t->v = up->v; c = e->cluster; }
   else if (!up && drive_open(&t->v, path)) { t->top = 1; c = t->v.root; }
   else { free(t); errno = keep; return d; }
   t->d = d; t->path = strdup(path);
   if ((b = folder_read(&t->v, c, t->top, &len))) { folder_parse(t, b, len); free(b); }
   t->next = open_tables; open_tables = t; errno = keep; return d;
}

int closedir(DIR *d)
{
   table **p, *t; unsigned i;
   for (p = &open_tables; (t = *p); p = &t->next) if (t->d == d)
   {
      *p = t->next;
      if (t->top) { fprintf(stderr, "[fat] %s: %d sizes from the folder tables, %d files opened. ", t->v.mp, quick, slow); r_close(t->v.fd); quick = slow = 0; }
      if (t->e) for (i = 0; i <= t->mask; i++) free(t->e[i].name);
      free(t->e); free(t->path); free(t); break;
   }
   return r_closedir(d);
}

/* ---- controllers ----
 * After some games one press of a fire button reached the menu as several. A press that follows the button's last release
 * within GAP milliseconds is not a new press by a person: leave it out. The times are the kernel's, so they are right even if
 * the menu is busy. ROMENU_PADLOG names a file that gets every event, also those left out, and the console's own buttons;
 * a thread writes it once a second and makes sure that it is on the drive, because the console may be switched off any time. */
enum { GAP = 60, MAXLOG = 60000 };
static struct { int fd, n; uint32_t up[32]; uint32_t seen; } js[8]; static int keys_fd = -1, keys_last = -1, log_fd = -1;
static char lbuf[8192]; static unsigned llen, ltotal; static pthread_mutex_t llock = PTHREAD_MUTEX_INITIALIZER;
static void say(const char *f, ...)
{
   char b[128]; va_list a; int n; struct timespec t;
   if (log_fd < 0) return;
   clock_gettime(CLOCK_MONOTONIC, &t); n = snprintf(b, sizeof b, "%ld.%03ld ", (long)t.tv_sec, t.tv_nsec / 1000000);
   va_start(a, f); n += vsnprintf(b + n, sizeof b - n, f, a); va_end(a);
   pthread_mutex_lock(&llock);
   if (ltotal + n < MAXLOG && llen + n < sizeof lbuf) { memcpy(lbuf + llen, b, n); llen += n; ltotal += n; }
   pthread_mutex_unlock(&llock);
}
static void flush(void)
{
   char b[sizeof lbuf]; unsigned n;
   pthread_mutex_lock(&llock); n = llen; memcpy(b, lbuf, n); llen = 0; pthread_mutex_unlock(&llock);
   if (n && write(log_fd, b, n) == (ssize_t)n) fdatasync(log_fd);
}
static void *writer(void *a) { for (;;) { sleep(1); flush(); } return a; }
static void pads_init(void)
{
   const char *p = getenv("ROMENU_PADLOG"); pthread_t t; int i;
   for (i = 0; i < 8; i++) js[i].fd = -1;
   if (!p || !*p || (log_fd = r_open(p, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644)) < 0) return;
   say("menu started\n"); if (!pthread_create(&t, NULL, writer, NULL)) pthread_detach(t);
}
static void pads_opened(const char *path, int fd)
{
   const char *n = strrchr(path, '/'); char name[100] = "?"; int i;
   if (fd < 0 || !n) return;
   if (!strcmp(n, "/keys")) { keys_fd = fd; return; }     /* the menu opens and closes this each time */
   if (strncmp(n, "/js", 3) || n[3] < '0' || n[3] > '9') return;
   for (i = 0; i < 8; i++) if (js[i].fd < 0)
   {
      memset(&js[i], 0, sizeof js[i]); js[i].fd = fd; js[i].n = atoi(n + 3);
      ioctl(fd, JSIOCGNAME(sizeof name - 1), name); say("js%d opened: %s\n", js[i].n, name); return;
   }
}
static void pads_closed(int fd)
{
   int i;
   if (fd == keys_fd) keys_fd = -1;
   for (i = 0; i < 8; i++) if (js[i].fd == fd && fd >= 0) { say("js%d closed\n", js[i].n); js[i].fd = -1; }
}
/* ---- deleting a game ----
 * Pause on a game asks whether to delete it: Reset deletes it from the drive, Pause cancels. All of it happens inside the
 * program's own read of the console's buttons, so the program stands still meanwhile. It is always loaded at the same address
 * (see dev/tools/patchmenu.py), so its list and its functions for drawing are used directly. */
enum { SELECT = 1, RESET = 2, PAUSE = 4, GAME = 3, MAXTRACKS = 100 };
typedef struct { char *dir, *name, *path; const char *type; } game;
typedef struct { int kind; char name[300]; char tag[16]; int game; char path[600]; } row;           /* one line on the screen */
_Static_assert(sizeof(void *) != 4 || sizeof(row) == 0x39c, "the program's own layout");
#define V(type, at) (*(type *)(uintptr_t)(at))
#define P_KEYS V(const char *, 0x44884)
#define P_NG V(int, 0x44978)
#define P_GAMES V(game *, 0x4497c)
#define P_ROOT ((char *)0x44980)
#define P_REN V(void *, 0x44b84)
#define P_BIG V(void *, 0x44b88)
#define P_MID V(void *, 0x44b8c)
#define P_SMALL V(void *, 0x44b90)
#define P_SEL V(int, 0x44b98)
#define P_CUR ((char *)0x44da4)
#define P_ROWS V(row *, 0x44fa4)
#define P_NROWS V(int, 0x44fac)
#define p_enter ((void (*)(const char *, const char *))0x22320)      /* show a folder, with this line chosen */
#define p_draw ((void (*)(void))0x22cb0)
#define p_text ((void (*)(void *, const char *, uint32_t, int, int, int, int))0x23fec)      /* font, text, colour, x, y, widest, 1 = centred */
static enum { NONE, ASK, BUSY, FAILED } box; static const char *box_name, *box_more, *box_why;
static int prog_ok = -1, prev = -1, hide; static uint32_t let_go[8], centred[8];
static char tracks[MAXTRACKS][256]; static int ntracks;

static int prog(void)
{
   if (prog_ok < 0) prog_ok = !strcmp(program_invocation_short_name, "romenu.bin") && V(uint32_t, 0x22320) == 0xe92d4ff0 && V(uint32_t, 0x22cb0) == 0xe92d4ff0 && V(uint32_t, 0x23fec) == 0xe92d4ff0;
   return prog_ok;
}
void SDL_RenderPresent(void *r)                            /* the message goes on top of the finished picture */
{
   static void (*next)(void *); static int (*colour)(void *, uint8_t, uint8_t, uint8_t, uint8_t), (*fill)(void *, const int *);
   static const int edge[4] = { 136, 196, 1008, 328 }, in[4] = { 140, 200, 1000, 320 };
   if (!next) { next = dlsym(RTLD_NEXT, "SDL_RenderPresent"); colour = dlsym(RTLD_NEXT, "SDL_SetRenderDrawColor"); fill = dlsym(RTLD_NEXT, "SDL_RenderFillRect"); }
   if (box != NONE && prog())
   {
      colour(r, 0xd0, 0x48, 0x30, 255); fill(r, edge); colour(r, 0x1a, 0x19, 0x22, 255); fill(r, in);
      p_text(P_BIG, box == ASK ? "Delete this game from the USB drive?" : box == BUSY ? "Deleting..." : "The game could not be deleted", 0xfff5f5f5, 640, 228, 940, 1);
      p_text(P_MID, box_name, 0xff78c8ff, 640, 310, 940, 1);
      if (box == ASK && box_more) p_text(P_SMALL, box_more, 0xffb4aaaa, 640, 364, 940, 1);
      if (box == FAILED) p_text(P_SMALL, box_why, 0xffb4aaaa, 640, 364, 940, 1);
      if (box != BUSY) p_text(P_MID, box == ASK ? "PAUSE: Cancel          RESET: Delete" : "PAUSE: Back", 0xfff5f5f5, 640, 440, 940, 1);
   }
   next(r);
}
static int buttons(void)                                   /* -1: could not be read */
{
   char b[16]; int f = r_open(P_KEYS, O_RDONLY | O_CLOEXEC), n;
   if (f < 0) return -1;
   n = r_read(f, b, sizeof b - 1); r_close(f);
   if (n <= 0) return -1;
   b[n] = 0; return atoi(b);
}
static int wait_press(int accept, int held)                /* a button that was already down has to be let go first */
{
   struct js_event e; int i, v; void (*pump)(void) = dlsym(RTLD_DEFAULT, "SDL_PumpEvents"); int (*has)(uint32_t) = dlsym(RTLD_DEFAULT, "SDL_HasEvent");
   for (;;)
   {
      usleep(20000); pump();
      if (has(0x100)) return PAUSE;                        /* SDL_QUIT: the program has to end; it sees that itself afterwards */
      /* what happens on the controllers meanwhile is dropped, except that a button or direction was let go */
      for (i = 0; i < 8; i++) while (js[i].fd >= 0 && r_read(js[i].fd, &e, sizeof e) == sizeof e)
         if (e.number < 32)
         {
            uint32_t bit = 1u << e.number; int axis = e.type & JS_EVENT_AXIS; uint32_t *m = axis ? centred : let_go;
            if (axis ? e.value > -16000 && e.value < 16000 : !e.value) m[i] |= bit;
         }
      if ((v = buttons()) < 0) continue;
      if (v != keys_last) say("console buttons %d\n", keys_last = v);
      if ((i = v & ~held & accept)) { if (i != (i & -i)) { held = v; continue; } return i; }      /* both at once: neither */
      held = v;
   }
}
static int cue_files(const char *cue, char (*out)[256], int max)      /* the files in the same folder that a .cue names */
{
   char line[600], *a, *b; int n = 0; FILE *f = fopen(cue, "r");
   if (!f) return 0;
   while (n < max && fgets(line, sizeof line, f))
   {
      for (a = line; *a == ' ' || *a == '\t' || (uint8_t)*a >= 0x80; a++) ;
      if (strncasecmp(a, "FILE", 4) || (a[4] != ' ' && a[4] != '\t')) continue;
      for (a += 4; *a == ' ' || *a == '\t'; a++) ;
      if (*a == '"') b = strchr(++a, '"'); else b = strpbrk(a, " \t\r\n");
      if (!b || b == a || b - a > 255) continue;
      *b = 0;
      if (strpbrk(a, "/\\") || !strcmp(a, ".") || !strcmp(a, "..")) continue;
      strcpy(out[n++], a);
   }
   fclose(f); return n;
}
static int is_cue(const char *s) { size_t n = strlen(s); return n > 4 && !strcasecmp(s + n - 4, ".cue"); }
static void find_tracks(const game *g)                     /* what goes with a CD game; not files that another .cue needs too */
{
   static char other[MAXTRACKS][256]; char p[1400]; struct dirent *d; DIR *dir; int i, j, k, n; const char *own = strrchr(g->path, '/') + 1; struct stat st;
   ntracks = 0;
   if (!is_cue(g->path)) return;
   ntracks = cue_files(g->path, tracks, MAXTRACKS);
   if (!(dir = r_opendir(g->dir))) { ntracks = 0; return; }
   while ((d = readdir(dir))) if (is_cue(d->d_name) && strcmp(d->d_name, own))
   {
      snprintf(p, sizeof p, "%s/%s", g->dir, d->d_name); n = cue_files(p, other, MAXTRACKS);
      for (i = 0; i < n; i++) for (j = 0; j < ntracks; j++) if (!strcasecmp(other[i], tracks[j])) tracks[j][0] = 0;
   }
   r_closedir(dir);
   for (i = k = 0; i < ntracks; i++)                       /* each one once, and only if it is there */
   {
      for (j = 0; j < k && strcasecmp(tracks[i], tracks[j]); j++) ;
      snprintf(p, sizeof p, "%s/%s", g->dir, tracks[i]);
      if (!tracks[i][0] || j < k || !strcasecmp(tracks[i], own) || stat(p, &st) || !S_ISREG(st.st_mode)) continue;
      if (i != k) strcpy(tracks[k], tracks[i]);
      k++;
   }
   ntracks = k;
}
static void unlist(const char *path)
{
   int i;
   for (i = 0; i < P_NG; i++) if (!strcasecmp(P_GAMES[i].path, path))
   {
      memmove(&P_GAMES[i], &P_GAMES[i + 1], (P_NG - i - 1) * sizeof(game)); P_NG--; return;
   }
}
static int inside(const char *dir)                         /* games left in this folder and the folders in it */
{
   int i, n = 0; size_t l = strlen(dir);
   for (i = 0; i < P_NG; i++) if (!strncmp(P_GAMES[i].dir, dir, l) && (!P_GAMES[i].dir[l] || P_GAMES[i].dir[l] == '/')) n++;
   return n;
}
static void delete_game(int held)
{
   row *r = &P_ROWS[P_SEL]; game g = P_GAMES[r->game]; char more[100], p[1400], dir[512], go[600] = ""; struct stat st; int i, f, key, lost = 0; char *s;
   find_tracks(&g); box_name = strrchr(g.path, '/') + 1; box_more = NULL;
   if (ntracks) { snprintf(more, sizeof more, ntracks == 1 ? "Its CD track file is deleted too" : "Its %d CD track files are deleted too", ntracks); box_more = more; }
   box = ASK; p_draw(); key = wait_press(RESET | PAUSE, held);
   if (key == RESET)
   {
      box = BUSY; p_draw(); errno = 0;
      if (lstat(g.path, &st) || (!S_ISREG(st.st_mode) && (errno = EINVAL)) || unlink(g.path))
      {
         box_why = strerror(errno); fprintf(stderr, "\n[delete] FAILED %s: %s\n", g.path, box_why); say("delete failed\n");
         box = FAILED; p_draw(); wait_press(RESET | PAUSE, RESET | PAUSE);
      }
      else
      {
         fprintf(stderr, "\n[delete] %s\n", g.path); say("game deleted\n");
         for (i = 0; i < ntracks; i++)
         {
            snprintf(p, sizeof p, "%s/%s", g.dir, tracks[i]);
            if (unlink(p)) lost++; else unlist(p);
         }
         if (ntracks) fprintf(stderr, "[delete] %d track files, %d could not be deleted\n", ntracks - lost, lost);
         if ((f = r_open(g.dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) { syncfs(f); r_close(f); }      /* the console may be switched off any time */
         /* stay at the same place in the list: on the next line, or the one before if this was the last */
         i = P_SEL + 1 < P_NROWS ? P_SEL + 1 : P_SEL - 1;
         if (i >= 0) snprintf(go, sizeof go, "%s", P_ROWS[i].path);
         unlist(g.path); snprintf(dir, sizeof dir, "%s", P_CUR);
         while (strcmp(dir, P_ROOT) && !inside(dir) && (s = strrchr(dir, '/')) && s > dir) { *s = 0; go[0] = 0; }      /* an empty folder isn't shown */
         i = P_SEL; p_enter(dir, go[0] ? go : NULL);
         if (!P_SEL && i > 0 && go[0] && strcmp(P_ROWS[0].path, go)) P_SEL = i < P_NROWS ? i : P_NROWS - 1;      /* that line has gone as well */
      }
   }
   box = NONE; p_draw();
}
static int keys_seen(int v)                                /* what the program gets to see of the console's buttons */
{
   int was = prev;
   prev = v;
   if (was >= 0 && (v & PAUSE) && !(was & PAUSE) && !(v & (SELECT | RESET)) && prog() && P_REN && P_ROWS && P_SEL >= 0 && P_SEL < P_NROWS && P_ROWS[P_SEL].kind == GAME)
   {
      delete_game(v);
      if ((was = buttons()) >= 0) v = was;
      prev = v; hide = v & (SELECT | RESET | PAUSE);       /* Reset also means Play: not until it is pressed again */
   }
   hide &= v; return v & ~hide;
}
ssize_t read(int fd, void *b, size_t len)
{
   ssize_t n = r_read(fd, b, len); int i, keep = errno; struct js_event *e = b;
   if (fd < 0) return n;
   if (fd == keys_fd && n > 0 && n < 12)
   {
      char t[16]; memcpy(t, b, n); t[n] = 0; i = atoi(t);
      if (i != keys_last) say("console buttons %d\n", keys_last = i);
      if (keys_seen(i) != i) { i = prev & ~hide; n = snprintf(t, sizeof t, "%d\n", i); if ((size_t)n > len) n = len; memcpy(b, t, n); }
      return n;
   }
   for (i = 0; i < 8; i++) if (js[i].fd == fd) break;
   if (i == 8) return n;
   if (n != sizeof *e && len >= sizeof *e && (let_go[i] | centred[i]))      /* let go while the message was on the screen */
   {
      uint32_t *m = let_go[i] ? let_go : centred; int bit = __builtin_ctz(m[i]);
      m[i] &= m[i] - 1; memset(e, 0, sizeof *e); e->type = m == let_go ? JS_EVENT_BUTTON : JS_EVENT_AXIS; e->number = bit; return sizeof *e;
   }
   for (; n == sizeof *e; n = r_read(fd, b, len), keep = errno)
   {
      int skip = 0; uint32_t bit = 1u << (e->number & 31);
      if (e->type == JS_EVENT_BUTTON && e->number < 32)
      {
         if (e->value) skip = (js[i].seen & bit) && e->time - js[i].up[e->number] < GAP;
         else { js[i].up[e->number] = e->time; js[i].seen |= bit; }
      }
      say("js%d %s%s %d = %d at %u%s\n", js[i].n, e->type & JS_EVENT_INIT ? "start " : "", e->type & JS_EVENT_BUTTON ? "button" : "axis", e->number, e->value, e->time, skip ? " LEFT OUT" : "");
      if (!skip) break;
   }
   errno = keep; return n;
}
void _exit(int rc) { say("menu ends, result %d\n", rc); if (log_fd >= 0) flush(); r_exit(rc); __builtin_unreachable(); }

int open(const char *path, int flags, ...)
{
   va_list a; int mode, fd; table *t; const char *name; entry *e;
   va_start(a, flags); mode = va_arg(a, int); va_end(a);
   if (!flags && open_tables && (t = parent(path, &name)))
   {
      if ((e = find(t, name)) && !e->dir && e->size) { quick++; fake_size = e->size; return FAKE; }
      slow++;
   }
   fd = r_open(path, flags, mode); mode = errno; pads_opened(path, fd); errno = mode; return fd;
}
off_t lseek(int fd, off_t at, int how) { return fd != FAKE ? r_lseek(fd, at, how) : how != SEEK_END ? at : fake_size > 0x7fffffff ? 0x7fffffff : (off_t)fake_size; }
int close(int fd) { if (fd == FAKE) return 0; pads_closed(fd); return r_close(fd); }
