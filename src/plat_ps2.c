/* PlayStation 2 platform layer (ps2sdk + gsKit).
   - Graphics: the engine's 640x480 8-bit frame is uploaded every frame as a T8 texture with its palette
     (CLUT) and drawn as one sprite scaled to the TV mode (NTSC 640x448 / PAL 640x512).
   - Input: DualShock on port 0 drives a software cursor (left stick or D-pad; Cross = mouse button).
     Start = Enter, Triangle = Esc, Square = Space. Select toggles name entry: D-pad up/down picks a letter,
     right accepts it, left deletes. A USB keyboard works too (ps2kbd).
   - Sound: audsrv, 22050 Hz mono 16-bit, filled from the engine's mixer each frame.
   - Data: read from the folder the ELF was started from, which must hold RSC\ and scripts\ as on the disc;
     the save file 4THADV.DAT is written there too. Devices: USB and MX4SIO (BDM, mass0:..), MMCE
     (mmce0:/mmce1:), the internal HDD (APA partition mounted as pfs0:), cdrom0: and PCSX2's host:. If the
     start folder cannot be used, a folder called CF4PS2 is searched for on every device. */
#include "platform.h"
#include <kernel.h>
#include <sifrpc.h>
#include <iopcontrol.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <libpad.h>
#include <audsrv.h>
#include <libkbd.h>
#include <ps2kbd.h>
#include <libmouse.h>
#include <libcdvd.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <malloc.h>
#include <time.h>
#include <dirent.h>
#include <ctype.h>
#include <math.h>
#define NEWLIB_PORT_AWARE   /* only fileXioInit / fileXioMount / fileXioUmount are used; files go through POSIX */
#include <fileXio_rpc.h>
#include <io_common.h>

/* embedded IOP modules (generated with bin2c in the Makefile). The pad uses ps2sdk's sio2man.irx and
   padman.irx with libpadx: MX4SIO and MMCE need that sio2man, so the BIOS's rom0:SIO2MAN is not used. */
#define IRX(n) extern unsigned char n##_irx[]; extern unsigned int size_##n##_irx
IRX(iomanX); IRX(fileXio); IRX(sio2man); IRX(padman); IRX(libsd); IRX(audsrv); IRX(usbd); IRX(bdm);
IRX(bdmfs_fatfs); IRX(usbmass_bd); IRX(mx4sio_bd); IRX(mmceman); IRX(poweroff); IRX(ps2dev9); IRX(ps2atad);
IRX(ps2hdd); IRX(ps2fs); IRX(ps2kbd);
#undef IRX

#define DATA_FOLDER "CF4PS2"

static GSGLOBAL *g_gs;
static GSTEXTURE g_tex;
static u8 *g_texmem;
static u32 *g_clut;
static char g_padbuf[256] __attribute__((aligned(64)));
static int g_pad_ok, g_audio_ok, g_kbd_ok;
static int g_fill_sema = -1, g_lock_sema = -1;   /* sound thread: g_fill_sema = "it has stopped" */
static volatile int g_audio_stop;                /* set by plat_shutdown; the sound thread then parks */
static plat_audio_fn g_audio;
static int g_cursor_x = 320, g_cursor_y = 240;
static float g_cur_fx = 320, g_cur_fy = 240;
static u16 g_prev_btns;
static int g_stick_ok, g_mouse_ok, g_mouse_btn;

#define EVQ 64
static PlatEvent g_evq[EVQ];
static int g_evr, g_evw;

static void push_event(int type, int x, int y, int key) {
    int n = (g_evw + 1) % EVQ;
    if (n == g_evr) return;
    g_evq[g_evw].type = type; g_evq[g_evw].x = x; g_evq[g_evw].y = y; g_evq[g_evw].key = key; g_evq[g_evw].mods = 0;
    g_evw = n;
}

/* startup log on the TV (drawn once graphics are up), so a stall at boot shows where it stopped */
static void boot_msg(const char *fmt, ...);
static void boot_add(const char *fmt, ...);
static void gfx_init(void);
static int g_gfx_ok;

static int load_irx_args(unsigned char *buf, unsigned int size, const char *name, int arglen, const char *args) {
    int ret = 0, id;
    boot_msg("module %s ...", name);
    id = SifExecModuleBuffer(buf, size, arglen, args, &ret);
    printf("cf4: module %s: id %d ret %d\n", name, id, ret);
    boot_add(id >= 0 && ret != 1 ? " ok" : " failed (%d %d)", id, ret);
    return id >= 0 && ret != 1;
}
static int load_irx(unsigned char *buf, unsigned int size, const char *name) { return load_irx_args(buf, size, name, 0, NULL); }
#define LOAD(n) load_irx(n##_irx, size_##n##_irx, #n)

/* ---------- startup: where the data is ---------- */

static int g_hdd_ok, g_pfs_mounted;

static void wait_ms(int ms) {
    clock_t end = clock() + (clock_t)ms * (CLOCKS_PER_SEC / 1000);
    while (clock() < end) {}
}

/* a folder holds the game when it has RSC (any case; ISO9660 names are upper case with ";1") */
static int has_data(const char *root) {
    char p[600];
    DIR *d;
    if (!strncmp(root, "cdrom", 5)) {
        FILE *f;
        snprintf(p, sizeof p, "%s\\SCRIPTS\\STARTUP.MPS;1", root);
        if ((f = fopen(p, "rb"))) { fclose(f); return 1; }
        return 0;
    }
    snprintf(p, sizeof p, "%s/RSC", root);
    if ((d = opendir(p))) { closedir(d); return 1; }
    snprintf(p, sizeof p, "%s/rsc", root);
    if ((d = opendir(p))) { closedir(d); return 1; }
    return 0;
}

/* Optional storage drivers, loaded only when needed: their probes can stall when the hardware is missing
   (mx4sio_bd never returns in PCSX2, which has no MX4SIO). */
enum { DRV_MMCE = 1, DRV_HDD = 2, DRV_MX4SIO = 4 };
static int g_drv_loaded;

static void load_storage(int which) {
    static const char hdd_args[] = "-o\0" "4\0" "-n\0" "20";
    static const char pfs_args[] = "-o\0" "10\0" "-n\0" "40";
    if ((which & DRV_MMCE) && !(g_drv_loaded & DRV_MMCE)) {
        g_drv_loaded |= DRV_MMCE;
        LOAD(mmceman);
    }
    if ((which & DRV_HDD) && !(g_drv_loaded & DRV_HDD)) {
        g_drv_loaded |= DRV_HDD;
        LOAD(poweroff);
        if (LOAD(ps2dev9) && LOAD(ps2atad) &&
            load_irx_args(ps2hdd_irx, size_ps2hdd_irx, "ps2hdd", sizeof hdd_args, hdd_args) &&
            load_irx_args(ps2fs_irx, size_ps2fs_irx, "ps2fs", sizeof pfs_args, pfs_args))
            g_hdd_ok = 1;
    }
    if ((which & DRV_MX4SIO) && !(g_drv_loaded & DRV_MX4SIO)) {
        g_drv_loaded |= DRV_MX4SIO;
        LOAD(mx4sio_bd);   /* shows up through BDM as another massN: */
    }
}

/* mount an APA partition ("hdd0:__common") as pfs0: */
static int mount_pfs(const char *part) {
    load_storage(DRV_HDD);
    if (!g_hdd_ok) return 0;
    if (g_pfs_mounted) fileXioUmount("pfs0:");
    g_pfs_mounted = fileXioMount("pfs0:", part, FIO_MT_RDWR) >= 0;
    printf("cf4: mount %s as pfs0: %s\n", part, g_pfs_mounted ? "ok" : "failed");
    return g_pfs_mounted;
}

/* the folder the ELF was started from, in the form our drivers use:
     mass:/CF4PS2/CF4.ELF, mass0:/.., mmce0:/.., cdrom0:\CF4.ELF;1, host:..
     hdd0:__common:pfs:/CF4PS2/CF4.ELF (wLaunchELF) -> partition mounted as pfs0:, root pfs0:/CF4PS2 */
static int root_from_argv0(const char *argv0) {
    char *p;
    if (!argv0 || !argv0[0]) return 0;
    if (!strncmp(argv0, "hdd0:", 5)) {
        char part[128];
        const char *pfs = strstr(argv0, ":pfs:");
        if (!pfs) return 0;
        snprintf(part, sizeof part, "%.*s", (int)(pfs - argv0), argv0);
        if (!mount_pfs(part)) return 0;
        snprintf(g_data_root, sizeof g_data_root, "pfs0:%s", pfs + 5);
    } else if (!strncmp(argv0, "pfs", 3)) {
        /* the launcher's mount was lost with the IOP reset; the usual partition is __common */
        if (!mount_pfs("hdd0:__common")) return 0;
        snprintf(g_data_root, sizeof g_data_root, "pfs0:%s", strchr(argv0, ':') + 1);
    } else if (!strncmp(argv0, "mx4sio", 6)) {
        load_storage(DRV_MX4SIO);
        return 0;   /* a launcher-specific name: the card is one of mass0:.. (found by the search) */
    } else if (!strncmp(argv0, "usb", 3) || !strncmp(argv0, "bdm", 3) || !strncmp(argv0, "ata", 3)) {
        return 0;
    } else {
        if (!strncmp(argv0, "mmce", 4)) load_storage(DRV_MMCE);
        snprintf(g_data_root, sizeof g_data_root, "%s", argv0);
        /* "mass:" is mass0: */
        if (!strncmp(g_data_root, "mass:", 5)) {
            memmove(g_data_root + 5, g_data_root + 4, strlen(g_data_root + 4) + 1);
            g_data_root[4] = '0';
        }
    }
    p = strrchr(g_data_root, '/');
    if (!p) p = strrchr(g_data_root, '\\');
    if (p) *p = 0;
    else { p = strchr(g_data_root, ':'); if (p) p[1] = 0; }
    /* "cdrom0:\CF4.ELF;1" -> "cdrom0:" */
    if (!strncmp(g_data_root, "cdrom", 5)) { p = strchr(g_data_root, ':'); if (p) p[1] = 0; }
    return 1;
}

/* look for CF4PS2 on the devices whose drivers are loaded: BDM (USB / MX4SIO), MMCE, the HDD's __common */
static int search_data(void) {
    static const char *const devs[] = { "mass0:", "mass1:", "mass2:", "mass3:", "mass4:", "mmce0:", "mmce1:" };
    size_t i;
    for (i = 0; i < sizeof devs / sizeof devs[0]; i++) {
        if (devs[i][1] == 'm' && !(g_drv_loaded & DRV_MMCE)) continue;
        snprintf(g_data_root, sizeof g_data_root, "%s/" DATA_FOLDER, devs[i]);
        if (has_data(g_data_root)) return 1;
    }
    if (g_hdd_ok && (g_pfs_mounted || mount_pfs("hdd0:__common"))) {
        snprintf(g_data_root, sizeof g_data_root, "pfs0:/" DATA_FOLDER);
        if (has_data(g_data_root)) return 1;
    }
    return 0;
}

/* the start folder, else CF4PS2 anywhere; cards and sticks are mounted a moment after their drivers start,
   so each step retries for up to 'ms' */
static int try_find(int from_argv, const char *start, int ms) {
    int t;
    boot_msg("looking for the game folder ...");
    for (t = 0; t <= ms; t += 200) {
        if (from_argv) {
            snprintf(g_data_root, sizeof g_data_root, "%s", start);
            if (has_data(g_data_root)) break;
        }
        if (search_data()) break;
        wait_ms(200);
    }
    if (t > ms) { boot_add(" not yet"); return 0; }
    boot_add(" found %s", g_data_root);
    return 1;
}

static void find_data(int argc, char **argv) {
    int i, from_argv;
    char start[512];
    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--data") && i + 1 < argc) {
            snprintf(g_data_root, sizeof g_data_root, "%s", argv[i + 1]);
            return;
        }
    /* PCSX2's host: (and a disc) need no extra drivers */
    boot_msg("started as: %s", argc > 0 && argv[0] ? argv[0] : "(no name)");
    if (argc > 0 && argv[0] && (!strncmp(argv[0], "host", 4) || !strncmp(argv[0], "cdrom", 5))) {
        /* the drive is only woken for a disc start: SCECdINIT waits for it */
        if (!strncmp(argv[0], "cdrom", 5)) sceCdInit(SCECdINIT);
        root_from_argv0(argv[0]);
        return;
    }
    from_argv = root_from_argv0(argc > 0 ? argv[0] : NULL);
    snprintf(start, sizeof start, "%s", g_data_root);
    if (from_argv) boot_msg("start folder: %s", start);
    /* a USB stick can take a few seconds to show up after the IOP reset */
    if (try_find(from_argv, start, 8000)) return;
    /* not there: bring up the other devices one at a time, MX4SIO last (its probe is the riskiest) */
    load_storage(DRV_MMCE);
    if (try_find(from_argv, start, 2000)) return;
    load_storage(DRV_HDD);
    if (try_find(from_argv, start, 0)) return;
    load_storage(DRV_MX4SIO);
    if (try_find(from_argv, start, 3000)) return;
    snprintf(g_data_root, sizeof g_data_root, "%s", from_argv ? start : "mass0:/" DATA_FOLDER);
    printf("cf4: no game data found; using %s\n", g_data_root);
    boot_msg("");
    boot_msg("GAME DATA NOT FOUND.");
    boot_msg("put the CF4PS2 folder (CF4.ELF, RSC, scripts)");
    boot_msg("in the root of the USB stick and start it again.");
    for (;;) SleepThread();
}

int plat_init(int argc, char **argv) {

    /* reset the IOP so the modules match the libraries we link; the launcher's drivers are replaced by ours */
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    SifInitRpc(0);
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();

    LOAD(iomanX);
    LOAD(fileXio);
    fileXioInit();          /* the C library's files now go through fileXio (pfs0:, mmce0:, mass0:, host:) */

    /* graphics first, so every later step shows on the TV */
    gfx_init();
    boot_msg("CF4 PS2 starting");
    LOAD(sio2man);
    LOAD(padman);
    LOAD(libsd);
    LOAD(audsrv);
    LOAD(bdm);
    LOAD(bdmfs_fatfs);
    LOAD(usbd);
    LOAD(usbmass_bd);
    LOAD(ps2kbd);
    printf("cf4: IOP modules loaded\n");
    find_data(argc, argv);

    /* pad: open port 0, wait until it is ready and switch a DualShock to analog mode (as the ps2sdk sample) */
    boot_msg("controller ...");
    padInit(0);
    g_pad_ok = padPortOpen(0, 0, g_padbuf) != 0;
    if (g_pad_ok) {
        int tries, st = 0;
        for (tries = 0; tries < 200; tries++) {
            st = padGetState(0, 0);
            if (st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) break;
            { volatile int k; for (k = 0; k < 200000; k++) {} }
        }
        printf("cf4: pad state %d after %d tries\n", st, tries);
        if (padInfoMode(0, 0, PAD_MODECUREXID, 0) > 0) {
            padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            for (tries = 0; tries < 200 && padGetReqState(0, 0) != PAD_RSTAT_COMPLETE; tries++) {
                volatile int k; for (k = 0; k < 200000; k++) {}
            }
        }
    }
    boot_add(g_pad_ok ? " ok" : " none");

    /* keyboard */
    boot_msg("keyboard ...");
    g_kbd_ok = PS2KbdInit() != 0;
    if (g_kbd_ok) { PS2KbdSetReadmode(PS2KBD_READMODE_NORMAL); PS2KbdSetBlockingMode(0); }
    printf("cf4: keyboard init done (%d)\n", g_kbd_ok);
    boot_add(g_kbd_ok ? " ok" : " none");
    /* USB mouse support is disabled: PS2MouseInit() never returned in PCSX2 (it waits for the driver's
       RPC server). g_mouse_ok stays 0. */

    /* audio */
    boot_msg("sound ...");
    if (audsrv_init() == 0) {
        struct audsrv_fmt_t fmt;
        fmt.freq = 22050;
        fmt.bits = 16;
        fmt.channels = 1;
        g_audio_ok = audsrv_set_format(&fmt) == 0;
        audsrv_set_volume(100);
    }
    boot_add(g_audio_ok ? " ok" : " failed");
    printf("cf4: data root %s, pad %d, audio %d, keyboard %d\n", g_data_root, g_pad_ok, g_audio_ok, g_kbd_ok);
    boot_msg("loading the game from %s ...", g_data_root);
    return 0;
}

static void gfx_init(void) {
    g_gs = gsKit_init_global();
    g_gs->PSM = GS_PSM_CT24;
    g_gs->PSMZ = GS_PSMZ_16S;
    g_gs->ZBuffering = GS_SETTING_OFF;
    g_gs->DoubleBuffering = GS_SETTING_ON;
    g_gs->PrimAlphaEnable = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(g_gs);
    gsKit_mode_switch(g_gs, GS_ONESHOT);

    memset(&g_tex, 0, sizeof g_tex);
    g_tex.Width = SCREEN_W;
    g_tex.Height = SCREEN_H;
    g_tex.PSM = GS_PSM_T8;
    g_tex.ClutPSM = GS_PSM_CT32;
    g_tex.Filter = GS_FILTER_LINEAR;
    g_tex.ClutStorageMode = GS_CLUT_STORAGE_CSM1;
    g_texmem = memalign(128, SCREEN_W * SCREEN_H);
    g_clut = memalign(128, 256 * 4);
    g_tex.Mem = (u32 *)g_texmem;
    g_tex.Clut = g_clut;
    g_tex.Vram = gsKit_vram_alloc(g_gs, gsKit_texture_size(SCREEN_W, SCREEN_H, GS_PSM_T8), GSKIT_ALLOC_USERBUFFER);
    g_tex.VramClut = gsKit_vram_alloc(g_gs, gsKit_texture_size(16, 16, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    g_gfx_ok = 1;
}

/* Quitting goes back to the PS2's browser (the memory card screen): returning from main() would just leave
   a black screen, since the launcher is gone after our IOP reset. */
void plat_shutdown(void) {
    static char browser[] = "BootBrowser";
    char *osd_args[] = { browser, NULL };
    if (g_audio_ok) {
        /* The sound thread spends its time inside audsrv_wait_audio, holding audsrv's RPC lock; audsrv_quit
           takes that lock and deletes it, which could leave Quit stuck on the last frame. Park the thread
           first (it notices within one chunk, ~46 ms), and only quit audsrv once it has. */
        int stopped = 1, t;
        if (g_fill_sema >= 0) {
            g_audio_stop = 1;
            stopped = 0;
            for (t = 0; t < 50 && !stopped; t++) {
                if (PollSema(g_fill_sema) >= 0) stopped = 1;
                else wait_ms(10);
            }
        }
        if (stopped) audsrv_quit();
        g_audio_ok = 0;
    }
    if (g_pfs_mounted) { fileXioUmount("pfs0:"); g_pfs_mounted = 0; }   /* flushes the save on the HDD */
    if (g_pad_ok) { padPortClose(0, 0); padEnd(); g_pad_ok = 0; }        /* stop the pad's DMA into g_padbuf */
    SifExitRpc();
    LoadExecPS2("rom0:OSDSYS", 1, osd_args);
}

void plat_vlog(int level, const char *fmt, va_list ap) {
    (void)level;
    vprintf(fmt, ap);
}

/* ISO9660 (cdrom0:) names are upper case with ";1"; FAT and host are tried in the case variants first */
int plat_find_file_ci(const char *subdir, const char *name, char *out, size_t outsz) {
    char up_dir[64], up_name[128];
    size_t i;
    FILE *f;
    DIR *d;
    struct dirent *e;
    for (i = 0; i < sizeof up_dir - 1 && subdir[i]; i++) up_dir[i] = (char)toupper((unsigned char)subdir[i]);
    up_dir[i] = 0;
    for (i = 0; i < sizeof up_name - 1 && name[i]; i++) up_name[i] = (char)toupper((unsigned char)name[i]);
    up_name[i] = 0;
    snprintf(out, outsz, "%s\\%s\\%s;1", g_data_root, up_dir, up_name);
    if ((f = fopen(out, "rb"))) { fclose(f); return 1; }
    snprintf(out, outsz, "%s/%s/%s", g_data_root, subdir, name);
    {
        char dir[600];
        snprintf(dir, sizeof dir, "%s/%s", g_data_root, subdir);
        d = opendir(dir);
        if (!d) return 0;
        while ((e = readdir(d))) {
            if (str_ieq(e->d_name, name)) {
                snprintf(out, outsz, "%s/%s", dir, e->d_name);
                closedir(d);
                return 1;
            }
        }
        closedir(d);
    }
    return 0;
}

int plat_list_dir(const char *subdir, void (*fn)(const char *name, void *ctx), void *ctx) {
    char dir[600];
    DIR *d;
    struct dirent *e;
    int n = 0;
    snprintf(dir, sizeof dir, "%s/%s", g_data_root, subdir);
    d = opendir(dir);
    if (!d) {
        char up[64];
        size_t i;
        for (i = 0; i < sizeof up - 1 && subdir[i]; i++) up[i] = (char)toupper((unsigned char)subdir[i]);
        up[i] = 0;
        snprintf(dir, sizeof dir, "%s/%s", g_data_root, up);
        d = opendir(dir);
    }
    if (!d) return 0;
    while ((e = readdir(d))) {
        char nm[256];
        char *semi;
        if (e->d_name[0] == '.') continue;
        snprintf(nm, sizeof nm, "%s", e->d_name);
        semi = strchr(nm, ';');
        if (semi) *semi = 0;
        fn(nm, ctx);
        n++;
    }
    closedir(d);
    return n;
}

const char *plat_save_path(void) {
    static char p[600];
    snprintf(p, sizeof p, "%s/4THADV.DAT", g_data_root);
    return p;
}

/* ---------- time ---------- */

u32 plat_ticks_ms(void) {
    static u32 last_raw, acc_ms, frac;
    u32 raw = (u32)clock();
    u32 d = raw - last_raw;   /* microseconds, wraps safely */
    last_raw = raw;
    frac += d;
    acc_ms += frac / 1000;
    frac %= 1000;
    return acc_ms;
}

/* Audio runs on its own thread. audsrv keeps replaying its ring buffer when it is not refilled, so feeding
   it from the main loop made the sound loop whenever a frame stalled (file reads, script work). Now audsrv's
   fill callback wakes a higher-priority thread that mixes and queues new samples. */
#define AUDIO_CHUNK 1024   /* frames per refill (2048 bytes, ~46 ms) */
static u8 g_audio_stack[32 * 1024] __attribute__((aligned(16)));
static volatile u32 g_audio_chunks;
extern void *_gp;

/* Same pattern as SDL's PS2 audio driver: block in audsrv_wait_audio until the ring has room for one
   chunk, then mix and queue it. The thread sleeps inside the RPC, so the main loop keeps running. */
static void audio_thread(void *arg) {
    static s16 buf[AUDIO_CHUNK];
    (void)arg;
    for (;;) {
        audsrv_wait_audio(AUDIO_CHUNK * 2);
        if (g_audio_stop) {
            /* out of every audsrv call: audsrv_quit can now take its lock */
            SignalSema(g_fill_sema);
            for (;;) SleepThread();
        }
        WaitSema(g_lock_sema);
        g_audio(buf, AUDIO_CHUNK);
        SignalSema(g_lock_sema);
        audsrv_play_audio((const char *)buf, AUDIO_CHUNK * 2);
        g_audio_chunks++;
    }
}

static void audio_thread_start(void) {
    ee_sema_t s;
    ee_thread_t t;
    int tid;
    memset(&s, 0, sizeof s);
    s.init_count = 0; s.max_count = 1;
    g_fill_sema = CreateSema(&s);
    s.init_count = 1; s.max_count = 1;
    g_lock_sema = CreateSema(&s);
    ChangeThreadPriority(GetThreadId(), 0x40);
    memset(&t, 0, sizeof t);
    t.func = (void *)audio_thread;
    t.stack = g_audio_stack;
    t.stack_size = sizeof g_audio_stack;
    t.gp_reg = &_gp;
    t.initial_priority = 0x30;   /* above the main thread (lower number = higher priority) */
    tid = CreateThread(&t);
    if (tid < 0 || g_fill_sema < 0 || g_lock_sema < 0) { printf("cf4: audio thread failed\n"); g_audio_ok = 0; return; }
    StartThread(tid, NULL);
}

void plat_sleep_ms(int ms) { (void)ms; }

/* ---------- input ---------- */

/* on-screen keyboard: 10 x 4 keys at the top of the screen */
#define OSK_COLS 10
#define OSK_ROWS 4
static int g_text_wanted, g_osk_open, g_osk_x, g_osk_y, g_osk_dirs, g_osk_hold, g_cross_down;
static const char *const g_osk_keys[OSK_COLS * OSK_ROWS] = {
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J",
    "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T",
    "U", "V", "W", "X", "Y", "Z", "0", "1", "2", "3",
    "4", "5", "6", "7", "8", "9", "SPC", "DEL", "OK", "ESC"
};

static void osk_press(int k) {
    const char *key = g_osk_keys[k];
    if (!strcmp(key, "SPC")) push_event(EV_KEYDOWN, 0, 0, KEY_SPACE);
    else if (!strcmp(key, "DEL")) push_event(EV_KEYDOWN, 0, 0, KEY_BACKSPACE);
    /* OK only closes the keyboard: the player then clicks Start Game (Enter would start at once) */
    else if (!strcmp(key, "OK") || !strcmp(key, "ESC")) g_osk_open = 0;
    else push_event(EV_KEYDOWN, 0, 0, (key[0] >= 'A' && key[0] <= 'Z') ? key[0] - 'A' + 'a' : key[0]);
}

/* the keyboard stays hidden until the player clicks the name box (plat_text_open) */
void plat_text_input(int wanted) {
    if (!wanted) g_osk_open = 0;
    g_text_wanted = wanted;
}

void plat_text_open(void) {
    if (!g_text_wanted || g_osk_open) return;
    g_osk_open = 1;
    g_osk_x = g_osk_y = 0;
    g_osk_dirs = 0; g_osk_hold = 0;
}

static int g_engine_cursor;
void plat_cursor_drawn(int drawn) { g_engine_cursor = drawn; }

static void pad_poll(void) {
    struct padButtonStatus st;
    u16 btns, pressed, released;
    int state, dx = 0, dy = 0;
    if (!g_pad_ok) return;
    state = padGetState(0, 0);
    if (state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1) return;
    if (padRead(0, 0, &st) == 0) return;
    btns = (u16)(0xFFFF ^ st.btns);
    pressed = (u16)(btns & ~g_prev_btns);
    released = (u16)(~btns & g_prev_btns);
    g_prev_btns = btns;

    if (pressed & PAD_SELECT) { if (g_text_wanted || g_osk_open) g_osk_open = !g_osk_open; }
    /* the Cross press that clicked the name box opened the keyboard: still send its release */
    if ((released & PAD_CROSS) && g_cross_down) { g_cross_down = 0; push_event(EV_MOUSEUP, g_cursor_x, g_cursor_y, 0); }
    if (g_osk_open) {
        /* on-screen keyboard: D-pad / stick move, Cross types, Square deletes, Start = OK, Triangle closes */
        int dirs = btns & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN), move = 0;
        if ((st.mode >> 4) == 0x7) {
            int lx = st.ljoy_h - 128, ly = st.ljoy_v - 128;
            if (lx < -64) dirs |= PAD_LEFT; else if (lx > 64) dirs |= PAD_RIGHT;
            if (ly < -64) dirs |= PAD_UP; else if (ly > 64) dirs |= PAD_DOWN;
        }
        if (dirs != g_osk_dirs) { move = dirs; g_osk_hold = 0; }
        else if (dirs && ++g_osk_hold > 18 && g_osk_hold % 5 == 0) move = dirs;
        g_osk_dirs = dirs;
        if (move & PAD_LEFT) g_osk_x = (g_osk_x + OSK_COLS - 1) % OSK_COLS;
        if (move & PAD_RIGHT) g_osk_x = (g_osk_x + 1) % OSK_COLS;
        if (move & PAD_UP) g_osk_y = (g_osk_y + OSK_ROWS - 1) % OSK_ROWS;
        if (move & PAD_DOWN) g_osk_y = (g_osk_y + 1) % OSK_ROWS;
        if (pressed & PAD_CROSS) osk_press(g_osk_y * OSK_COLS + g_osk_x);
        if (pressed & (PAD_SQUARE | PAD_CIRCLE)) push_event(EV_KEYDOWN, 0, 0, KEY_BACKSPACE);
        if (pressed & (PAD_START | PAD_TRIANGLE)) g_osk_open = 0;   /* OK: close, then click Start Game */
        return;
    } else {
        /* D-pad: 3 px per frame, speeding up to 9 while held */
        static int hold;
        int sp;
        if (btns & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN)) hold++; else hold = 0;
        sp = 3 + (hold / 10 > 6 ? 6 : hold / 10);
        if (btns & PAD_LEFT) dx -= sp;
        if (btns & PAD_RIGHT) dx += sp;
        if (btns & PAD_UP) dy -= sp;
        if (btns & PAD_DOWN) dy += sp;
    }
    /* analog stick (DualShock in analog mode) with a dead zone. The stick is only used once it has been
       seen resting near the centre: an unmapped stick (PCSX2) can read as pushed to one side and would
       drag the cursor off the screen. */
    {
        /* The stick moves by time, not by frame, so a slow frame doesn't make the cursor stutter; a round
           dead zone and a squared response give fine control on small pushes, ~7 px per 60 Hz frame at full
           tilt. */
        static u32 last_ms;
        u32 now = plat_ticks_ms();
        float dt = last_ms ? (float)(now - last_ms) / (1000.0f / 60.0f) : 1.0f;
        last_ms = now;
        if (dt > 3.0f) dt = 3.0f;   /* after a long stall (loading), don't jump */
        if ((st.mode >> 4) == 0x7) {
            int lx = st.ljoy_h - 128, ly = st.ljoy_v - 128;
            float mag = sqrtf((float)(lx * lx + ly * ly));
            if (!g_stick_ok && mag < 24.0f) g_stick_ok = 1;
            if (g_stick_ok && mag > 24.0f) {
                float n = (mag - 24.0f) / (127.0f - 24.0f), sp;
                if (n > 1.0f) n = 1.0f;
                sp = (0.4f + 6.6f * n * n) * dt;
                g_cur_fx += lx / mag * sp;
                g_cur_fy += ly / mag * sp;
            }
        }
    }
    g_cur_fx += dx; g_cur_fy += dy;
    if (g_cur_fx < 0) g_cur_fx = 0;
    if (g_cur_fy < 0) g_cur_fy = 0;
    if (g_cur_fx > SCREEN_W - 1) g_cur_fx = SCREEN_W - 1;
    if (g_cur_fy > SCREEN_H - 1) g_cur_fy = SCREEN_H - 1;
    if ((int)g_cur_fx != g_cursor_x || (int)g_cur_fy != g_cursor_y) {
        g_cursor_x = (int)g_cur_fx; g_cursor_y = (int)g_cur_fy;
        push_event(EV_MOUSEMOVE, g_cursor_x, g_cursor_y, 0);
    }
    if (pressed & PAD_CROSS) { g_cross_down = 1; push_event(EV_MOUSEDOWN, g_cursor_x, g_cursor_y, 0); }
    if (pressed & PAD_START) push_event(EV_KEYDOWN, 0, 0, KEY_RETURN);
    if (pressed & PAD_TRIANGLE) push_event(EV_KEYDOWN, 0, 0, KEY_ESCAPE);
    if (pressed & PAD_SQUARE) push_event(EV_KEYDOWN, 0, 0, KEY_SPACE);
}

/* USB mouse (ps2mouse.irx): relative movement, left button = click */
static void mouse_poll(void) {
    PS2MouseData d;
    int moved = 0, btn;
    if (!g_mouse_ok) return;
    while (PS2MouseRead(&d) > 0) {
        if (d.x || d.y) {
            g_cur_fx += d.x; g_cur_fy += d.y;
            if (g_cur_fx < 0) g_cur_fx = 0;
            if (g_cur_fy < 0) g_cur_fy = 0;
            if (g_cur_fx > SCREEN_W - 1) g_cur_fx = SCREEN_W - 1;
            if (g_cur_fy > SCREEN_H - 1) g_cur_fy = SCREEN_H - 1;
            moved = 1;
        }
        if (moved) {
            g_cursor_x = (int)g_cur_fx; g_cursor_y = (int)g_cur_fy;
            push_event(EV_MOUSEMOVE, g_cursor_x, g_cursor_y, 0);
            moved = 0;
        }
        btn = d.buttons & PS2MOUSE_BTN1;
        if (btn && !g_mouse_btn) push_event(EV_MOUSEDOWN, g_cursor_x, g_cursor_y, 0);
        if (!btn && g_mouse_btn) push_event(EV_MOUSEUP, g_cursor_x, g_cursor_y, 0);
        g_mouse_btn = btn;
    }
}

static void kbd_poll(void) {
    char c;
    if (!g_kbd_ok) return;
    while (PS2KbdRead(&c) > 0) {
        if ((u8)c == PS2KBD_ESCAPE_KEY) {
            char k;
            if (PS2KbdRead(&k) <= 0) { push_event(EV_KEYDOWN, 0, 0, KEY_ESCAPE); continue; }
            switch ((u8)k) {
            case 0x29: push_event(EV_KEYDOWN, 0, 0, KEY_RIGHT); break;
            case 0x2a: push_event(EV_KEYDOWN, 0, 0, KEY_LEFT); break;
            case 0x2b: push_event(EV_KEYDOWN, 0, 0, KEY_DOWN); break;
            case 0x2c: push_event(EV_KEYDOWN, 0, 0, KEY_UP); break;
            case 0x26: push_event(EV_KEYDOWN, 0, 0, KEY_DELETE); break;
            default: break;
            }
        } else if (c == '\n' || c == '\r') push_event(EV_KEYDOWN, 0, 0, KEY_RETURN);
        else if (c == 8 || c == 0x7f) push_event(EV_KEYDOWN, 0, 0, KEY_BACKSPACE);
        else push_event(EV_KEYDOWN, 0, 0, (unsigned char)c);
    }
}

/* The devices are read once per frame. Reading them again whenever the queue ran empty made a held
   direction produce moves until the cursor hit the screen edge, all inside one frame. */
static int g_polled_this_frame;

int plat_poll_event(PlatEvent *e) {
    if (g_evr == g_evw && !g_polled_this_frame) { g_polled_this_frame = 1; pad_poll(); mouse_poll(); kbd_poll(); }
    if (g_evr == g_evw) return 0;
    *e = g_evq[g_evr];
    g_evr = (g_evr + 1) % EVQ;
    return 1;
}

/* ---------- video ---------- */

/* arrow cursor: 1 = black outline, 2 = white fill */
static const char *g_arrow[] = {
    "1", "11", "121", "1221", "12221", "122221", "1222221", "12222221", "122222221", "1222222221",
    "12222211111", "1221221", "121 1221", "11  1221", "1    1221", "     1221", "      11"
};

static int nearest(const u8 *pal, int r, int g, int b) {
    int i, best = 0, bd = 1 << 30;
    for (i = 0; i < 256; i++) {
        int d = (pal[i * 3] - r) * (pal[i * 3] - r) + (pal[i * 3 + 1] - g) * (pal[i * 3 + 1] - g) + (pal[i * 3 + 2] - b) * (pal[i * 3 + 2] - b);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

/* 5x7 font for the on-screen keyboard and the startup log: A-Z, 0-9, then ' ', ':', '=', '/', '.', '-', '_',
   '(', ')', '\' */
static const u8 g_font57[46][7] = {
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},{0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},{0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},{0x11,0x11,0x11,0x1F,0x11,0x11,0x11},{0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},{0x11,0x12,0x14,0x18,0x14,0x12,0x11},{0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},{0x11,0x11,0x19,0x15,0x13,0x11,0x11},{0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},{0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},{0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},{0x1F,0x04,0x04,0x04,0x04,0x04,0x04},{0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},{0x11,0x11,0x11,0x15,0x15,0x15,0x0A},{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    {0x11,0x11,0x11,0x0A,0x04,0x04,0x04},{0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},{0x1F,0x01,0x02,0x04,0x08,0x08,0x08},{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    {0,0,0,0,0,0,0},{0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00},{0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},{0x01,0x02,0x02,0x04,0x08,0x08,0x10},
    {0,0,0,0,0,0x0C,0x0C},{0,0,0,0x0E,0,0,0},{0,0,0,0,0,0,0x1F},
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02},{0x08,0x04,0x02,0x02,0x02,0x04,0x08},{0x10,0x08,0x08,0x04,0x02,0x02,0x01}
};

static int glyph(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a';
    if (c >= '0' && c <= '9') return 26 + c - '0';
    if (c == ':') return 37;
    if (c == '=') return 38;
    if (c == '/') return 39;
    if (c == '.') return 40;
    if (c == '-') return 41;
    if (c == '_') return 42;
    if (c == '(') return 43;
    if (c == ')') return 44;
    if (c == '\\') return 45;
    return 36;
}

static void fill(int x, int y, int w, int h, u8 c) {
    int yy;
    for (yy = y; yy < y + h; yy++)
        if (yy >= 0 && yy < SCREEN_H && x >= 0 && x + w <= SCREEN_W) memset(g_texmem + yy * SCREEN_W + x, c, (size_t)w);
}

/* text at scale s (each font pixel is s x s) */
static void text(int x, int y, const char *s, int scale, u8 c) {
    for (; *s; s++, x += 6 * scale) {
        const u8 *g = g_font57[glyph(*s)];
        int r, b;
        for (r = 0; r < 7; r++)
            for (b = 0; b < 5; b++)
                if (g[r] & (0x10 >> b)) fill(x + b * scale, y + r * scale, scale, scale, c);
    }
}

static void draw_osk(u8 black, u8 white, u8 hilite) {
    int cw = 60, ch = 26, x0 = (SCREEN_W - OSK_COLS * cw) / 2, y0 = 6, k;
    fill(x0 - 6, y0 - 4, OSK_COLS * cw + 12, OSK_ROWS * ch + 26, black);
    for (k = 0; k < OSK_COLS * OSK_ROWS; k++) {
        int cx = x0 + (k % OSK_COLS) * cw, cy = y0 + (k / OSK_COLS) * ch, sel = k == g_osk_y * OSK_COLS + g_osk_x;
        const char *lbl = g_osk_keys[k];
        int tw = (int)strlen(lbl) * 12 - 2;
        if (sel) fill(cx + 2, cy + 2, cw - 4, ch - 4, hilite);
        text(cx + (cw - tw) / 2, cy + 6, lbl, 2, sel ? black : white);
    }
    text(x0, y0 + OSK_ROWS * ch + 4, "X=TYPE  SQUARE=DELETE  START=OK  SELECT=CLOSE", 1, white);
}

/* send g_tex (8-bit pixels at g_tex.Mem) with its palette to the GS and show it */
static void upload_frame(const u8 *palette) {
    int i;
    /* CLUT for T8 in CSM1 order: entries 8-15 and 16-23 of every 32 are swapped */
    for (i = 0; i < 256; i++) {
        int j = i;
        if ((i & 0x18) == 0x08) j = i + 8;
        else if ((i & 0x18) == 0x10) j = i - 8;
        g_clut[j] = (u32)palette[i * 3] | ((u32)palette[i * 3 + 1] << 8) | ((u32)palette[i * 3 + 2] << 16) | (0x80u << 24);
    }
    FlushCache(0);
    gsKit_texture_upload(g_gs, &g_tex);
    gsKit_clear(g_gs, GS_SETREG_RGBAQ(0, 0, 0, 0x80, 0));
    gsKit_prim_sprite_texture(g_gs, &g_tex, 0.0f, 0.0f, 0.0f, 0.0f, (float)g_gs->Width, (float)g_gs->Height,
                              (float)SCREEN_W, (float)SCREEN_H, 0, GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0));
    gsKit_queue_exec(g_gs);
    gsKit_sync_flip(g_gs);
}

/* ---------- startup log ---------- */

#define BOOT_LINES 26
static char g_boot[BOOT_LINES][72];
static int g_boot_n;

static void boot_draw(void) {
    static u8 pal[768];
    int i;
    if (!g_gfx_ok) return;
    pal[3] = pal[4] = pal[5] = 255;              /* 1: white */
    pal[6] = 255; pal[7] = 200; pal[8] = 0;      /* 2: yellow (title) */
    g_tex.Mem = (u32 *)g_texmem;
    memset(g_texmem, 0, SCREEN_W * SCREEN_H);
    for (i = 0; i < g_boot_n; i++) text(20, 20 + i * 17, g_boot[i], 2, (u8)(i == 0 ? 2 : 1));
    upload_frame(pal);
}

/* a new line */
static void boot_msg(const char *fmt, ...) {
    va_list ap;
    if (!g_gfx_ok) g_boot_n = 0;   /* lines from before the screen was up are only printed */
    if (g_boot_n == BOOT_LINES) {
        /* keep the title line, scroll the rest */
        memmove(g_boot[1], g_boot[2], sizeof g_boot[0] * (BOOT_LINES - 2));
        g_boot_n--;
    }
    va_start(ap, fmt);
    vsnprintf(g_boot[g_boot_n], sizeof g_boot[0], fmt, ap);
    va_end(ap);
    printf("cf4: %s\n", g_boot[g_boot_n]);
    g_boot_n++;
    boot_draw();
}

/* more text on the last line */
static void boot_add(const char *fmt, ...) {
    va_list ap;
    char *l;
    size_t n;
    if (!g_boot_n) return;
    l = g_boot[g_boot_n - 1];
    n = strlen(l);
    va_start(ap, fmt);
    vsnprintf(l + n, sizeof g_boot[0] - n, fmt, ap);
    va_end(ap);
    boot_draw();
}

void plat_present(const u8 *pixels, const u8 *palette) {
    int y, black, white;
    if (!g_osk_open && g_engine_cursor && ((uintptr_t)pixels & 127) == 0) {
        /* nothing to draw over the engine's frame: DMA it to the GS from where it is (no 300 KB copy) */
        g_tex.Mem = (u32 *)pixels;
        goto upload;
    }
    g_tex.Mem = (u32 *)g_texmem;
    memcpy(g_texmem, pixels, SCREEN_W * SCREEN_H);
    black = nearest(palette, 0, 0, 0);
    white = nearest(palette, 255, 255, 255);
    if (g_osk_open) draw_osk((u8)black, (u8)white, (u8)nearest(palette, 255, 200, 0));
    for (y = 0; y < (int)(sizeof g_arrow / sizeof g_arrow[0]) && !g_osk_open && !g_engine_cursor; y++) {
        const char *row = g_arrow[y];
        int x;
        for (x = 0; row[x]; x++) {
            int px = g_cursor_x + x, py = g_cursor_y + y;
            if (px >= SCREEN_W || py >= SCREEN_H || row[x] == ' ') continue;
            g_texmem[py * SCREEN_W + px] = (u8)(row[x] == '1' ? black : white);
        }
    }
upload:
    upload_frame(palette);
    g_polled_this_frame = 0;
    {
        /* every ~5 s: how much audio the thread has fed (22050 Hz / 1024 = ~21.5 chunks per second) */
        static u32 frames, last_chunks;
        if (++frames % 300 == 0) {
            u32 c = g_audio_chunks;
            printf("cf4: audio %u chunks fed (+%u in the last 300 frames, ~108 expected)\n", c, c - last_chunks);
            last_chunks = c;
        }
    }
}

void plat_audio_start(plat_audio_fn fn) {
    g_audio = fn;
    if (g_audio_ok && g_fill_sema < 0) audio_thread_start();
}
void plat_audio_lock(void) { if (g_lock_sema >= 0) WaitSema(g_lock_sema); }
void plat_audio_unlock(void) { if (g_lock_sema >= 0) SignalSema(g_lock_sema); }
int plat_should_quit(void) { return 0; }
