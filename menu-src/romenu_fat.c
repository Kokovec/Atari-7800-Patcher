/* Loaded into the game list program (LD_PRELOAD). It makes the program read a FAT16/FAT32 USB drive quickly, and it filters
 * and records the controllers (at the end of this file).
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
ssize_t read(int fd, void *b, size_t len)
{
   ssize_t n = r_read(fd, b, len); int i, keep = errno; struct js_event *e = b;
   if (fd < 0) return n;
   if (fd == keys_fd && n > 0 && n < 12)
   {
      char t[16]; memcpy(t, b, n); t[n] = 0; i = atoi(t);
      if (i != keys_last) say("console buttons %d\n", keys_last = i);
      return n;
   }
   for (i = 0; i < 8; i++) if (js[i].fd == fd) break;
   if (i == 8) return n;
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
