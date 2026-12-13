/*
 * libredwood-bb12.dylib (iOS 12, inside backboardd through /etc/inject.conf).
 *
 * CoreAnimation takes a surface back for a new frame only when IOMobileFramebufferSurfaceIsReplaceable()
 * says so. In 16G102 that asks the kernel (framebuffer selector 49), which the port's driver does not
 * answer ("selector 49 not implemented"): the answer was always no, every frame came in a new surface
 * and none went away until backboardd did -- 3.3 GB, then jetsam killed SpringBoard over and over.
 *
 * Here the exported wrappers SwapSetLayer, SwapEnd and SurfaceIsReplaceable are patched (copy-on-write of
 * their page) to come through this library. It keeps the surfaces of the swap on the screen and answers:
 * a surface is replaceable unless it is on the screen. (The driver puts a swap on the panel when it is
 * made, so the one before is done with.)
 * Built without an SDK: everything is found with dlsym.
 */
typedef unsigned long size_t;
typedef long ssize_t;
typedef unsigned int uint32_t;
typedef unsigned long uintptr_t;

extern ssize_t write(int, const void *, size_t);
extern void *dlsym(void *, const char *);
extern void *dlopen(const char *, int);
#define RTLD_DEFAULT ((void *)-2)

static void say(const char *s)
{
	size_t n = 0;
	while (s[n])
		n++;
	write(2, s, n);
}

static void num(const char *label, long v)
{
	char b[128];
	int n = 0;
	while (label[n] && n < 100) { b[n] = label[n]; n++; }
	if (v < 0) { b[n++] = '-'; v = -v; }
	char d[24];
	int k = 0;
	do { d[k++] = '0' + v % 10; v /= 10; } while (v);
	while (k) b[n++] = d[--k];
	b[n++] = '\n';
	write(2, b, n);
}

/* "redwood: tl <tag> a b c d e": one line of the swap timeline (mach_absolute_time ticks, 19.2 MHz) */
static void tl(const char *tag, unsigned long a, unsigned long b, unsigned long c, unsigned long d, unsigned long e)
{
	char buf[160];
	int n = 0;
	const char *pre = "redwood: tl ";
	while (*pre) buf[n++] = *pre++;
	while (*tag) buf[n++] = *tag++;
	unsigned long v[5] = { a, b, c, d, e };
	for (int i = 0; i < 5; i++) {
		char t[24];
		int k = 0;
		unsigned long x = v[i];
		buf[n++] = ' ';
		do { t[k++] = '0' + x % 10; x /= 10; } while (x);
		while (k) buf[n++] = t[--k];
	}
	buf[n++] = '\n';
	write(2, buf, n);
}
static unsigned long (*AbsTime)(void);
/* the timeline is written from 125 to 200 s after this library started (the kernel started some 15 s
 * before it): around the screen recording's window (rec_start=150 counts from the kernel's start) */
static unsigned long started;
static int in_window(unsigned long now) { return started && now >= started + 125UL * 19200000 && now <= started + 200UL * 19200000; }

static int (*GetUseCount)(void *);
static int (*IsInUse)(void *);
static void (*DecrementUseCount)(void *);
static unsigned (*GetID)(void *);
static const void *(*Retain)(const void *);
static void (*Release)(const void *);

#define LAYERS 4
/* the display is off: CoreAnimation took layer 0 away (and stopped swapping); read by touch12.c's tap-to-wake */
volatile int redwood_display_off;
#define RING 6
/*
 * The display never gets CoreAnimation's own surfaces. Each layer has a ring of surfaces of ours; at
 * SwapEnd the frame CoreAnimation drew is copied whole into the next one of them, and that is what the
 * driver is given. The driver puts a swap on the panel from a thread of its own, later; CoreAnimation
 * takes a surface back as soon as it may and draws the next frame into it. With the surfaces shared,
 * the panel got frames half drawn (bands of black, flicker). Now what the driver reads is not written
 * again until two more swaps have gone by, and CoreAnimation may have its surfaces back at once.
 */
static void *building[LAYERS];          /* CoreAnimation's surface for each layer of the swap being built (retained) */
static void *mine[LAYERS][RING];        /* ours */
static int next_mine[LAYERS];
static void *given[LAYERS];             /* which of ours the driver was told for the swap being built */
static int given_k[LAYERS];
static int told;

static void *(*SurfaceCreate)(void *);
static void *(*GetBase)(void *);
static size_t (*GetAllocSize)(void *);
static size_t (*GetWidth)(void *), (*GetHeight)(void *), (*GetBytesPerRow)(void *), (*GetBytesPerElement)(void *);
static unsigned (*GetPixelFormat)(void *);
static void *(*DictCreate)(void *, long, const void *, const void *);
static void (*DictSet)(void *, const void *, const void *);
static void *(*NumberCreate)(void *, long, const void *);
static void *(*Memcpy)(void *, const void *, size_t);

static void *make_like(void *model)
{
	const void **keys[5] = { dlsym(RTLD_DEFAULT, "kIOSurfaceWidth"), dlsym(RTLD_DEFAULT, "kIOSurfaceHeight"),
		dlsym(RTLD_DEFAULT, "kIOSurfaceBytesPerElement"), dlsym(RTLD_DEFAULT, "kIOSurfaceBytesPerRow"),
		dlsym(RTLD_DEFAULT, "kIOSurfacePixelFormat") };
	long values[5] = { (long)GetWidth(model), (long)GetHeight(model), (long)GetBytesPerElement(model),
		(long)GetBytesPerRow(model), (long)GetPixelFormat(model) };
	void *props = DictCreate(0, 0, dlsym(RTLD_DEFAULT, "kCFTypeDictionaryKeyCallBacks"),
	    dlsym(RTLD_DEFAULT, "kCFTypeDictionaryValueCallBacks"));
	for (int i = 0; i < 5; i++) {
		if (!keys[i])
			return 0;
		void *n = NumberCreate(0, 10 /* kCFNumberLongType */, &values[i]);
		DictSet(props, *keys[i], n);
		Release(n);
	}
	void *s = SurfaceCreate(props);
	Release(props);
	return s;
}

static void *ours_for(int layer, void *model)
{
	int k = next_mine[layer];
	void *s = mine[layer][k];
	if (s && (GetWidth(s) != GetWidth(model) || GetHeight(s) != GetHeight(model) ||
	    GetBytesPerRow(s) != GetBytesPerRow(model) || GetPixelFormat(s) != GetPixelFormat(model))) {
		Release(s);
		s = 0;
	}
	if (!s) {
		static int made;
		s = make_like(model);
		mine[layer][k] = s;
		if (made++ < 24) {
			num("redwood: backboardd: a display surface of ours for layer ", layer);
			num("redwood: backboardd:   id ", s ? GetID(s) : 0);
			num("redwood: backboardd:   width ", (long)GetWidth(model));
			num("redwood: backboardd:   height ", (long)GetHeight(model));
			num("redwood: backboardd:   bytes per row ", (long)GetBytesPerRow(model));
			num("redwood: backboardd:   format ", (long)GetPixelFormat(model));
		}
	}
	if (s) {
		given_k[layer] = k;
		next_mine[layer] = (k + 1) % RING;
	}
	return s;
}

typedef int (*set_layer_fn)(void *, int, void *, double, double, double, double, double, double, double, double, int);
typedef int (*swap_end_fn)(void *);

/*
 * Register access through the patched kernel (kernel/mmio-patch.py): framebuffer selector 120,
 * [op 0 = read32 / 1 = write32, physical address, value] -> the value read (after the write).
 */
static unsigned fb_conn;
static int (*CallScalar)(unsigned, unsigned, const unsigned long *, unsigned, unsigned long *, unsigned *);

static unsigned long kcall(unsigned long op, unsigned long a, unsigned long v, int *ok)
{
	unsigned long in[3] = { op, a, v }, out[1] = { 0 };
	unsigned n = 1;
	int kr = (fb_conn && CallScalar) ? CallScalar(fb_conn, 120, in, 3, out, &n) : -1;
	if (ok)
		*ok = kr == 0;
	return out[0];
}

/* physical 4 KB pages mapped so far (a mapping cannot be undone: keep each one) */
static struct { unsigned long phys, va; } maps[16];

unsigned long redwood_mmio(int write, unsigned long phys, unsigned long value, int *ok)
{
	unsigned long page = phys & ~0xfffUL, va = 0;
	for (int i = 0; i < 16 && maps[i].phys; i++)
		if (maps[i].phys == page)
			va = maps[i].va;
	if (!va) {
		int i;
		for (i = 0; i < 16 && maps[i].phys; i++)
			;
		if (i == 16) {
			if (ok)
				*ok = 0;
			return 0;
		}
		va = kcall(2, page, 0x1000, ok);
		if (!va || (ok && !*ok))
			return 0;
		maps[i].phys = page;
		maps[i].va = va;
	}
	return kcall(write ? 1 : 0, va + (phys & 0xfff), value, ok);
}

#define DSI0 0xae94000UL
/*
 * A DCS short write (no parameter) to the panel through DSI0's command DMA, as Linux's msm dsi_host does
 * (dsi_cmd_dma_add/dsi_cmd_dma_tx): the packet in memory as [cmd, 0, data type 0x05, 0x80 = last], its
 * address and length into DMA_BASE/DMA_LEN, a write of 1 to TRIG_DMA, then CMD_DMA_DONE in INTR_CTRL.
 * The boot loader left the controller set for this (CMD_DMA_CTRL 0x14000000: from memory, low power;
 * TRIG_CTRL DMA trigger = software). Register offsets are Linux's dsi.xml.h + 4 (DSI_6G_REG_SHIFT).
 * The buffer: the last page of the firmware's "Display Reserved" region (0x9c000000, 36 MB), past the
 * two 1440x3200 frames the driver keeps there.
 */
/* the buffer the boot loader itself sent its panel commands from (DMA_BASE at hand-over): DSI0 can reach it,
 * and it lies in no region of the UEFI's memory map (between PIL Reserved and Sched Heap), so not in XNU's RAM.
 * (The first try, the spare end of "Display Reserved" at 0x9e3ff000, did nothing on the panel.) */
#define DSI_DMA_BUF 0x9b07f000UL
static int panel_verbose;     /* 1: every DSI step written down (the tests that found how) */
static int panel_packet(unsigned long word, int read);
static int panel_packet2(unsigned long word, unsigned long word2, unsigned len, int read);
static void hexline(const char *label, unsigned long v);

static int panel_dcs(unsigned cmd)
{
	return panel_packet(0x80050000UL | (cmd & 0xff), 0);
}

/* DCS read of one byte (0x0A: power mode -- bit 2 display on, bit 4 sleep out, bit 7 booster on) */
static long panel_read(unsigned cmd)
{
	int ok = 1;
	redwood_mmio(1, DSI0 + 0x1d4, 1, &ok);                                  /* RDBK_DATA_CTRL: clear */
	redwood_mmio(1, DSI0 + 0x1d4, 0, &ok);
	if (panel_packet(0xa0060000UL | (cmd & 0xff), 1) != 0)
		return -1;
	hexline("redwood: panel:   rdbk_ctrl          ", redwood_mmio(0, DSI0 + 0x1d4, 0, &ok));
	for (int i = 0; i < 4; i++)
		hexline("redwood: panel:   rdbk_data          ", redwood_mmio(0, DSI0 + 0x06c + 4 * i, 0, &ok));
	return (long)(redwood_mmio(0, DSI0 + 0x06c, 0, &ok));
}

static void hexline(const char *label, unsigned long v)
{
	char line[96];
	int n = 0;
	while (*label) line[n++] = *label++;
	for (int sh = 28; sh >= 0; sh -= 4) line[n++] = "0123456789abcdef"[(v >> sh) & 15];
	line[n++] = '\n';
	write(2, line, n);
}

/*
 * One packet through the command DMA, every step written down: INTR_CTRL (status bits even, their
 * enables odd: CMD_DMA_DONE 0x1/0x2, CMD_MDP_DONE 0x100/0x200, BTA_DONE 0x100000/0x200000) and STATUS0
 * before, after clearing, and 0/1/5/20 ms after the trigger. The enables of CMD_DMA_DONE and BTA_DONE are
 * turned on: the status may latch only while they are.
 */
static int panel_packet(unsigned long word, int read)
{
	return panel_packet2(word, 0, 4, read);
}

static int panel_packet2(unsigned long word, unsigned long word2, unsigned len, int read)
{
	unsigned cmd = word & 0xff;
	int ok = 1;
	int (*Usleep)(unsigned) = dlsym(RTLD_DEFAULT, "usleep");
	unsigned long intr = redwood_mmio(0, DSI0 + 0x110, 0, &ok);
	if (!ok)
		return -1;
	if (panel_verbose) num(read ? "redwood: panel: DCS read " : "redwood: panel: DCS command ", cmd);
	if (panel_verbose) hexline("redwood: panel:   intr before        ", intr);
	redwood_mmio(1, DSI_DMA_BUF, word, &ok);                                /* the packet */
	if (len > 4)
		redwood_mmio(1, DSI_DMA_BUF + 4, word2, &ok);
	unsigned long en = (intr & 0x02222222UL) | 0x200002;                    /* enables kept, + DMA and BTA */
	redwood_mmio(1, DSI0 + 0x110, en | 0x01110101UL, &ok);                  /* clear every status */
	if (panel_verbose) hexline("redwood: panel:   intr after clear   ", redwood_mmio(0, DSI0 + 0x110, 0, &ok));
	if (panel_verbose) hexline("redwood: panel:   status0 before     ", redwood_mmio(0, DSI0 + 0x008, 0, &ok));
	redwood_mmio(1, DSI0 + 0x048, DSI_DMA_BUF, &ok);                        /* DMA_BASE */
	redwood_mmio(1, DSI0 + 0x04c, len, &ok);                                /* DMA_LEN */
	if (panel_verbose) hexline("redwood: panel:   dma base/len set   ", redwood_mmio(0, DSI0 + 0x048, 0, &ok));
	redwood_mmio(1, DSI0 + 0x090, 1, &ok);                                  /* TRIG_DMA */
	static const unsigned waits[4] = { 0, 1000, 4000, 15000 };
	if (!panel_verbose) {                           /* wait for CMD_DMA_DONE only, up to 20 ms */
		for (int i = 0; i < 40; i++) {
			if (redwood_mmio(0, DSI0 + 0x110, 0, &ok) & 0x1)
				return 0;
			if (Usleep)
				Usleep(500);
		}
		say("redwood: panel: command DMA never done\n");
		return -1;
	}
	for (int i = 0; i < 4; i++) {
		if (waits[i] && Usleep)
			Usleep(waits[i]);
		if (panel_verbose) hexline("redwood: panel:   intr   after trig  ", redwood_mmio(0, DSI0 + 0x110, 0, &ok));
		if (panel_verbose) hexline("redwood: panel:   status0 after trig ", redwood_mmio(0, DSI0 + 0x008, 0, &ok));
	}
	if (panel_verbose) hexline("redwood: panel:   ack_err            ", redwood_mmio(0, DSI0 + 0x068, 0, &ok));
	if (panel_verbose) hexline("redwood: panel:   timeout_status     ", redwood_mmio(0, DSI0 + 0x0c0, 0, &ok));
	if (panel_verbose) hexline("redwood: panel:   cmd_dma_ctrl       ", redwood_mmio(0, DSI0 + 0x03c, 0, &ok));
	if (panel_verbose) hexline("redwood: panel:   trig_ctrl          ", redwood_mmio(0, DSI0 + 0x084, 0, &ok));
	return 0;
}

/* a self test, 30 s after the first swap: display off, 3 s, display on -- every register written down */
static volatile int panel_test_running;

static void *panel_test(void *unused)
{
	(void)unused;
	unsigned (*Sleep)(unsigned) = dlsym(RTLD_DEFAULT, "sleep");
	int (*Usleep)(unsigned) = dlsym(RTLD_DEFAULT, "usleep");
	int ok;
	say("redwood: panel test: power mode, brightness, display control (0x54) before\n");
	panel_read(0x0a);
	panel_read(0x52);
	panel_read(0x54);
	/* display control: BCTRL (0x20) = brightness from 0x51; DD (0x08) dimming; BL (0x04) backlight on */
	say("redwood: panel test: write display control 0x53 = 0x20 (BCTRL)\n");
	panel_packet(0x80150053UL | 0x2000UL, 0);
	Usleep(50000);
	panel_read(0x54);
	say("redwood: panel test: brightness 0x0000 (long)\n");
	panel_packet2(0xc0390003UL, 0xff000051UL, 8, 0);
	Usleep(50000);
	panel_read(0x52);
	Sleep(3);
	say("redwood: panel test: brightness 0x0100 (long)\n");
	panel_packet2(0xc0390003UL, 0xff000151UL, 8, 0);
	Sleep(2);
	say("redwood: panel test: brightness 0x00 (short)\n");
	panel_packet(0x80150051UL, 0);
	Sleep(3);
	say("redwood: panel test: brightness 0xff (short)\n");
	panel_packet(0x80150051UL | 0xff00UL, 0);
	Usleep(50000);
	panel_read(0x52);
	panel_read(0x54);
	say("redwood: panel test: done\n");
	panel_test_running = 0;
	return 0;
}

/*
 * The display off, for real. This panel (AMB622NP01) takes DCS display off / sleep in (0x28 / 0x10) without
 * an error and ignores them (its power mode reads 0x9f after them); but with brightness control on
 * (0x53 = 0x20, BCTRL) its brightness register 0x51 rules, and at 0 the OLED gives no light. On: brightness
 * 0xff and BCTRL off again, so the brightness the boot loader set (0x51 reads 0 then) is back as it was.
 * (Commands get through only with the kernel's autorefresh off: boot-arg fb_autorefresh=0.)
 */
static volatile int panel_lock;   /* one packet at a time: SetLayer's thread and CoreBrightness's both send */
static int panel_level = -1;
static int panel_bctrl;           /* 0x53 BCTRL known to be on */      /* the brightness the slider asked for, 0x51 value; -1: the boot loader's */

static void panel_take(void)
{
	while (__atomic_exchange_n(&panel_lock, 1, __ATOMIC_ACQUIRE))
		;
}

static void panel_give(void)
{
	__atomic_store_n(&panel_lock, 0, __ATOMIC_RELEASE);
}

static void panel_power(int on)
{
	panel_take();
	if (on && panel_level >= 0) {
		if (!panel_bctrl)
			panel_packet(0x80150053UL | 0x2000UL, 0);       /* display control: BCTRL */
		panel_bctrl = 1;
		panel_packet(0x80150051UL | (unsigned long)panel_level << 8, 0);
		num("redwood: panel: on, brightness ", panel_level);
	} else if (on) {
		panel_packet(0x80150051UL | 0xff00UL, 0);       /* brightness 0xff */
		panel_packet(0x80150053UL, 0);                  /* display control 0: BCTRL off */
		panel_bctrl = 0;
		say("redwood: panel: on (brightness back to the boot loader's)\n");
	} else {
		if (!panel_bctrl)
			panel_packet(0x80150053UL | 0x2000UL, 0);       /* display control: BCTRL */
		panel_bctrl = 1;
		panel_packet(0x80150051UL, 0);                  /* brightness 0 */
		say("redwood: panel: off (brightness 0)\n");
	}
	panel_give();
}

/*
 * The brightness slider. backboardd runs CoreBrightness in itself; the slider (Control Centre, Settings) and
 * auto-brightness end in -[BrightnessSystem setProperty:forKey:] with key "DisplayBrightness" and a number
 * 0..1 (or a dictionary holding one under "Brightness"). The backlight service CoreBrightness would drive
 * does not exist here, so the value is turned into the panel's 0x51 (with BCTRL on): 2 + 253 v^2, never 0.
 */
typedef int (*set_prop_fn)(void *, void *, void *, void *);
static set_prop_fn orig_set_prop[2];

static volatile int brightness_want, brightness_queued;

static void brightness_job(void *unused)
{
	(void)unused;
	__atomic_store_n(&brightness_queued, 0, __ATOMIC_RELEASE);
	int level = __atomic_load_n(&brightness_want, __ATOMIC_ACQUIRE);
	panel_take();
	if (level != panel_level) {
		panel_level = level;
		if (fb_conn && !redwood_display_off) {
			if (!panel_bctrl)
				panel_packet(0x80150053UL | 0x2000UL, 0);
			panel_bctrl = 1;
			panel_packet(0x80150051UL | (unsigned long)level << 8, 0);
		}
	}
	panel_give();
}

static void brightness_from(void *value)
{
	unsigned long (*TypeID)(void *) = dlsym(RTLD_DEFAULT, "CFGetTypeID");
	unsigned long (*NumberID)(void) = dlsym(RTLD_DEFAULT, "CFNumberGetTypeID");
	unsigned long (*DictID)(void) = dlsym(RTLD_DEFAULT, "CFDictionaryGetTypeID");
	int (*NumberValue)(void *, long, void *) = dlsym(RTLD_DEFAULT, "CFNumberGetValue");
	void *(*DictValue)(void *, void *) = dlsym(RTLD_DEFAULT, "CFDictionaryGetValue");
	void *(*MakeString)(void *, const char *, unsigned) = dlsym(RTLD_DEFAULT, "CFStringCreateWithCString");
	if (!value || !TypeID || !NumberID || !DictID || !NumberValue || !DictValue || !MakeString)
		return;
	if (TypeID(value) == DictID()) {
		static void *bkey;
		if (!bkey)
			bkey = MakeString(0, "Brightness", 0x08000100);
		value = DictValue(value, bkey);
		if (!value || TypeID(value) != NumberID())
			return;
	} else if (TypeID(value) != NumberID())
		return;
	double v = 0;
	if (!NumberValue(value, 13 /* kCFNumberDoubleType */, &v))
		return;
	if (v < 0) v = 0;
	if (v > 1) v = 1;
	int level = 2 + (int)(253 * v * v + 0.5);
	static int said;
	if (said < 20) {
		said++;
		num("redwood: brightness: slider (x1000) ", (long)(v * 1000));
	}
	/* CoreBrightness's thread must not wait for the panel (Settings' slider sends a value per touch move):
	 * keep the newest level, and let one job on a dispatch queue send whatever is newest when it runs */
	__atomic_store_n(&brightness_want, level, __ATOMIC_RELEASE);
	if (!__atomic_exchange_n(&brightness_queued, 1, __ATOMIC_ACQ_REL)) {
		void *(*Global)(long, unsigned long) = dlsym(RTLD_DEFAULT, "dispatch_get_global_queue");
		void (*AsyncF)(void *, void *, void (*)(void *)) = dlsym(RTLD_DEFAULT, "dispatch_async_f");
		if (Global && AsyncF)
			AsyncF(Global(0, 0), 0, brightness_job);
		else
			brightness_job(0);
	}
}

static int set_prop_common(int which, void *self, void *cmd, void *value, void *key)
{
	int (*CString)(void *, char *, long, unsigned) = dlsym(RTLD_DEFAULT, "CFStringGetCString");
	char k[64];
	k[0] = 0;
	if (key && CString)
		CString(key, k, sizeof k, 0x08000100);
	static int logged;
	if (logged < 60) {
		logged++;
		char line[96] = "redwood: brightness: property ";
		int n = 30, i = 0;
		while (k[i] && n < 94) line[n++] = k[i++];
		line[n++] = '\n';
		write(2, line, n);
	}
	int r = orig_set_prop[which](self, cmd, value, key);
	const char *want = "DisplayBrightness";
	int i = 0;
	while (want[i] && k[i] == want[i]) i++;
	if (!want[i] && !k[i])
		brightness_from(value);
	return r;
}

static int my_set_prop0(void *self, void *cmd, void *value, void *key) { return set_prop_common(0, self, cmd, value, key); }
static int my_set_prop1(void *self, void *cmd, void *value, void *key) { return set_prop_common(1, self, cmd, value, key); }

static void brightness_hook(void)
{
	static int done;
	if (done)
		return;
	void *(*GetClass)(const char *) = dlsym(RTLD_DEFAULT, "objc_getClass");
	void *(*Sel)(const char *) = dlsym(RTLD_DEFAULT, "sel_registerName");
	void *(*InstMethod)(void *, void *) = dlsym(RTLD_DEFAULT, "class_getInstanceMethod");
	void *(*SetImp)(void *, void *) = dlsym(RTLD_DEFAULT, "method_setImplementation");
	if (!GetClass || !Sel || !InstMethod || !SetImp)
		return;
	static const char *names[2] = { "BrightnessSystem", "BrightnessSystemClient" };
	void *mine[2] = { (void *)my_set_prop0, (void *)my_set_prop1 };
	void *sel = Sel("setProperty:forKey:");
	for (int i = 0; i < 2; i++) {
		void *cls = GetClass(names[i]);
		void *m = cls ? InstMethod(cls, sel) : 0;
		if (m && !orig_set_prop[i]) {
			orig_set_prop[i] = (set_prop_fn)SetImp(m, mine[i]);
			done = 1;
			say(i ? "redwood: brightness: hooked -[BrightnessSystemClient setProperty:forKey:]\n"
			      : "redwood: brightness: hooked -[BrightnessSystem setProperty:forKey:]\n");
		}
	}
}

/* started by touch12.c when the volume-up button is pressed: the panel test, on a thread of its own */
void redwood_panel_test(void)
{
	if (panel_test_running || !fb_conn)
		return;
	panel_test_running = 1;
	int (*Thread)(void *, void *, void *(*)(void *), void *) = dlsym(RTLD_DEFAULT, "pthread_create");
	static char th[64];
	if (Thread)
		Thread(th, 0, panel_test, 0);
}

static void dsi1_dump(void)
{
	int ok;
	static const unsigned offs[] = { 0x000, 0x004, 0x008, 0x03c, 0x048, 0x04c, 0x084, 0x0a8, 0x110 };
	for (unsigned i = 0; i < sizeof(offs) / sizeof(offs[0]); i++) {
		char label[48] = "redwood: dsi1 +000 ";
		label[15] = "0123456789abcdef"[(offs[i] >> 8) & 15];
		label[16] = "0123456789abcdef"[(offs[i] >> 4) & 15];
		label[17] = "0123456789abcdef"[offs[i] & 15];
		hexline(label, redwood_mmio(0, 0xae96000UL + offs[i], 0, &ok));
	}
}

static void dsi_dump(void)
{
	static const struct { const char *name; unsigned off; } regs[] = {
		{ "version", 0x000 }, { "ctrl", 0x004 }, { "status0", 0x008 }, { "fifo_status", 0x00c },
		{ "vid_cfg0", 0x010 }, { "cmd_dma_ctrl", 0x03c }, { "cmd_cfg0", 0x040 }, { "cmd_cfg1", 0x044 },
		{ "dma_base", 0x048 }, { "dma_len", 0x04c }, { "trig_ctrl", 0x084 }, { "lane_status", 0x0a8 },
		{ "intr_ctrl", 0x110 }, { "clk_ctrl", 0x11c },
	};
	for (unsigned i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
		int ok = 0;
		unsigned long v = redwood_mmio(0, DSI0 + regs[i].off, 0, &ok);
		char line[96];
		int n = 0;
		const char *p = "redwood: dsi0 ";
		while (*p) line[n++] = *p++;
		for (p = regs[i].name; *p; ) line[n++] = *p++;
		line[n++] = ' ';
		for (int sh = 28; sh >= 0; sh -= 4) line[n++] = "0123456789abcdef"[(v >> sh) & 15];
		p = ok ? "\n" : " (call failed)\n";
		while (*p) line[n++] = *p++;
		write(2, line, n);
	}
}


/*
 * The charger. The kernel's max77705 driver only reads (the fuel gauge and two charger status registers), so
 * nothing ever turns the MAX77705's charger on: plugged in, the battery does not fill. Its bus is two pins driven
 * by hand (GPIO28 SDA, GPIO29 SCL, TLMM north tile, open drain), the same way the kernel driver does; the pins
 * are reached through redwood_mmio. The kernel drives them too, for a few ms every 5 s: a register is taken only
 * when two reads agree.
 * What they showed (USB cable in): CHG_CNFG_00 (0xb7) = 0x15, mode 5 (charger and buck on) with the watchdog on
 * (bit 4); CHG_DETAILS_01 (0xb4) = 0x3b: battery fine, charger state 0xb = off because the watchdog ran out.
 * Android's driver clears that watchdog all the time; here nothing did. So every 30 s: CHG_CNFG_06 (0xbd)
 * WDTCLR [1:0] = 01. The watchdog stays on: should backboardd stop, so does charging.
 * With that it charged (state 1), but at the firmware's 500 mA (CHG_CNFG_02 0xb9 [5:0] = 0x0a, 50 mA steps)
 * the phone, screen and GPU on, still used more than came in. So: charge current 1500 mA (0x1e), input limit
 * CHG_CNFG_09 (0xc0) 0x13 -> 0x3c (the chip's input regulation lowers it on a weaker charger). The battery's own
 * current (fuel gauge 0x36, register 0x0a, 156.25 uA a step, more than 0 while charging) is written down too.
 */
#define TLMM_N 0x0f900000UL
#define CFG(n) (TLMM_N + 0x1000UL * (n))
#define IO(n) (TLMM_N + 0x1000UL * (n) + 4)
#define OE (1u << 9)
static unsigned long cfg_pin[2];      /* SDA, SCL: input, function 0 */
static unsigned long long (*Abs)(void);

static void spin(unsigned us)
{
	unsigned long long end = Abs() + 24ULL * us;      /* 24 MHz timebase */
	while (Abs() < end)
		;
}

static void pin_line(int which, int high)
{
	int ok;
	unsigned pin = which ? 29 : 28;
	if (high) {
		redwood_mmio(1, CFG(pin), cfg_pin[which] & ~OE, &ok);
	} else {
		redwood_mmio(1, IO(pin), 0, &ok);
		redwood_mmio(1, CFG(pin), cfg_pin[which] | OE, &ok);
	}
	spin(5);
}

static int pin_level(int which)
{
	int ok;
	return redwood_mmio(0, IO(which ? 29 : 28), 0, &ok) & 1;
}

static int scl_up(void)
{
	pin_line(1, 1);
	for (int i = 0; !pin_level(1); i++) {
		if (i > 200)
			return 0;
		spin(5);
	}
	return 1;
}

static void i2c_start(void) { pin_line(0, 1); scl_up(); pin_line(0, 0); pin_line(1, 0); }
static void i2c_stop(void) { pin_line(0, 0); scl_up(); pin_line(0, 1); }

static int i2c_put(unsigned byte)
{
	for (int bit = 7; bit >= 0; bit--) {
		pin_line(0, (byte >> bit) & 1);
		if (!scl_up())
			return 0;
		pin_line(1, 0);
	}
	pin_line(0, 1);
	if (!scl_up())
		return 0;
	int ack = !pin_level(0);
	pin_line(1, 0);
	return ack;
}

static unsigned i2c_get(int last)
{
	unsigned byte = 0;
	pin_line(0, 1);
	for (int bit = 7; bit >= 0; bit--) {
		scl_up();
		byte |= (unsigned)pin_level(0) << bit;
		pin_line(1, 0);
	}
	pin_line(0, last);
	scl_up();
	pin_line(1, 0);
	pin_line(0, 1);
	return byte;
}

static int i2c_recover(void)
{
	if (pin_level(0) && pin_level(1))
		return 1;
	if (!pin_level(1))
		return 0;
	for (int i = 0; i < 9 && !pin_level(0); i++) {
		pin_line(1, 0);
		scl_up();
	}
	i2c_stop();
	return pin_level(0) && pin_level(1);
}

/* one byte of register reg of the device at address 7-bit, or -1 */
static int chg_read1(unsigned address, unsigned reg)
{
	if (!i2c_recover())
		return -1;
	int v = -1;
	i2c_start();
	if (i2c_put(address << 1) && i2c_put(reg)) {
		i2c_start();
		if (i2c_put(address << 1 | 1))
			v = (int)i2c_get(1);
	}
	i2c_stop();
	return v;
}

static int chg_read(unsigned reg)
{
	for (int tries = 0; tries < 6; tries++) {
		int a = chg_read1(0x69, reg), b = chg_read1(0x69, reg);
		if (a >= 0 && a == b)
			return a;
	}
	return -1;
}

/* a sixteen-bit fuel gauge register (low byte first), or -100000 */
static long fg_read16(unsigned reg)
{
	for (int tries = 0; tries < 6; tries++) {
		int v[2][2];
		for (int k = 0; k < 2; k++) {
			v[k][0] = v[k][1] = -1;
			if (!i2c_recover())
				continue;
			i2c_start();
			if (i2c_put(0x36 << 1) && i2c_put(reg)) {
				i2c_start();
				if (i2c_put(0x36 << 1 | 1)) {
					v[k][0] = (int)i2c_get(0);
					v[k][1] = (int)i2c_get(1);
				}
			}
			i2c_stop();
		}
		if (v[0][0] >= 0 && v[0][0] == v[1][0] && v[0][1] == v[1][1])
			return v[0][0] | v[0][1] << 8;
	}
	return -100000;
}

static int chg_write1(unsigned reg, unsigned value)
{
	if (!i2c_recover())
		return 0;
	i2c_start();
	int ok = i2c_put(0x69 << 1) && i2c_put(reg) && i2c_put(value);
	i2c_stop();
	return ok;
}

static int chg_setup(void)
{
	int ok = 1;
	Abs = dlsym(RTLD_DEFAULT, "mach_absolute_time");
	if (!Abs)
		return 0;
	cfg_pin[0] = redwood_mmio(0, CFG(28), 0, &ok) & ~((0xfUL << 2) | OE);
	cfg_pin[1] = redwood_mmio(0, CFG(29), 0, &ok) & ~((0xfUL << 2) | OE);
	return ok;
}

static void *charger_job(void *unused)
{
	(void)unused;
	if (!chg_setup()) {
		say("redwood: charger: pins NOT reached\n");
		return 0;
	}
	char line[160] = "redwood: charger: 0xb0..0xc6:";
	int n = 29;
	for (unsigned reg = 0xb0; reg <= 0xc6; reg++) {
		int v = chg_read(reg);
		const char *hx = "0123456789abcdef";
		line[n++] = ' ';
		if (v < 0) {
			line[n++] = '-'; line[n++] = '-';
		} else {
			line[n++] = hx[v >> 4]; line[n++] = hx[v & 15];
		}
	}
	line[n++] = '\n';
	write(2, line, n);
	int said = 0, last = -2;
	unsigned (*Sleep)(unsigned) = dlsym(RTLD_DEFAULT, "sleep");
	long said_limits = -1;
	for (;;) {
		/* the limits, again whenever they are not ours (a new cable may set the input limit back) */
		int cnfg2 = chg_read(0xb9), cnfg9 = chg_read(0xc0);
		if (cnfg9 >= 0 && (cnfg9 & 0x7f) != 0x3c)
			for (int tries = 0; tries < 4 && !chg_write1(0xc0, (unsigned)(cnfg9 & 0x80) | 0x3c); tries++)
				;
		if (cnfg2 >= 0 && (cnfg2 & 0x3f) != 0x1e)
			for (int tries = 0; tries < 4 && !chg_write1(0xb9, (unsigned)(cnfg2 & 0xc0) | 0x1e); tries++)
				;
		long limits = chg_read(0xc0) * 1000L + chg_read(0xb9);
		if (limits != said_limits) {
			said_limits = limits;
			num("redwood: charger: limits now (0xc0 x1000 + 0xb9) ", limits);
		}
		int cnfg6 = chg_read(0xbd);
		int ok = 0;
		for (int tries = 0; cnfg6 >= 0 && !ok && tries < 4; tries++)
			ok = chg_write1(0xbd, (unsigned)(cnfg6 & ~3) | 1);
		if (Sleep)
			Sleep(2);
		int details = chg_read(0xb4);
		int state = details < 0 ? -1 : details & 0xf;
		long raw = fg_read16(0x0a);
		long ma = raw == -100000 ? -100000 : (long)(short)raw * 15625 / 100000;
		if (state != last || said < 400) {
			said++;
			last = state;
			num("redwood: charger: cleared(1) + 10 x state (1 CC, 2 CV, 4 done, 11 wdt) ", ok + 10L * state);
			num("redwood: charger: battery current mA (+ charging) ", ma);
		}
		if (!Sleep)
			break;
		Sleep(28);
	}
	return 0;
}

static void start_charger(void)
{
	int (*Thread)(void *, void *, void *(*)(void *), void *) = dlsym(RTLD_DEFAULT, "pthread_create");
	static char th[64];
	if (Thread)
		Thread(th, 0, charger_job, 0);
}

static int my_set_layer(void *fb, int layer, void *surface, double a, double b, double c, double d,
    double e, double f, double g, double h, int flags)
{
	set_layer_fn impl = fb ? *(set_layer_fn *)((char *)fb + 0x4a8) : 0;
	void *to_driver = surface;
	if (fb && !fb_conn) {
		fb_conn = *(unsigned *)((char *)fb + 0x14);
		CallScalar = dlsym(RTLD_DEFAULT, "IOConnectCallScalarMethod");
		num("redwood: backboardd: framebuffer connection ", fb_conn);
		dsi_dump();
		start_charger();

	}
	brightness_hook();
	{
		/* the rectangles and flags as they usually are; say the first ones that are not */
		static int odd;
		static long usual_flags = -1;
		if (usual_flags < 0)
			usual_flags = flags;
		if (layer == 0 && odd < 30 && (a != 0 || b != 0 || c != 1125 || d != 2436 || e != 0 || f != 0 ||
		    g != 1125 || h != 2436 || flags != usual_flags)) {
			odd++;
			num("redwood: backboardd: odd SetLayer: flags ", flags);
			num("redwood: backboardd:   src x ", (long)a); num("redwood: backboardd:   src y ", (long)b);
			num("redwood: backboardd:   src w ", (long)c); num("redwood: backboardd:   src h ", (long)d);
			num("redwood: backboardd:   dst x ", (long)e); num("redwood: backboardd:   dst y ", (long)f);
			num("redwood: backboardd:   dst w ", (long)g); num("redwood: backboardd:   dst h ", (long)h);
		}
	}
	if (layer >= 0 && layer < LAYERS) {
		if (building[layer])
			Release(building[layer]);
		building[layer] = surface ? (void *)Retain(surface) : 0;
		given[layer] = 0;
		if (layer == 0 && redwood_display_off != !surface) {
			redwood_display_off = !surface;
			say(surface ? "redwood: backboardd: display on (layer 0 back)\n" : "redwood: backboardd: display off (layer 0 taken away)\n");
			if (fb_conn)
				panel_power(!!surface);
		}
		if (!surface) {
			static int nulls;
			if (nulls++ < 10)
				num("redwood: backboardd: SwapSetLayer without a surface, layer ", layer);
		}
		if (surface) {
			void *ours = ours_for(layer, surface);
			if (ours)
				to_driver = given[layer] = ours;
		}
	}
	return impl ? impl(fb, layer, to_driver, a, b, c, d, e, f, g, h, flags) : (int)0xe00002c2;
}

static int my_swap_end(void *fb)
{
	swap_end_fn impl = fb ? *(swap_end_fn *)((char *)fb + 0x4d8) : 0;

	static void *last_fb;
	static int dark_told, swaps;
	swaps++;
	if (fb != last_fb) {
		num("redwood: backboardd: swaps on another framebuffer object, at swap ", swaps);
		last_fb = fb;
	}
	int layers_given = 0;
	for (int i = 0; i < LAYERS; i++) {
		if (building[i] && given[i]) {
			size_t n = GetAllocSize(building[i]), m = GetAllocSize(given[i]);
			const unsigned *src = GetBase(building[i]);
			/* is what CoreAnimation drew black? 64 pixels spread over the surface */
			int lit = 0;
			for (int k = 1; k <= 64; k++)
				lit += (src[(n / 4) * k / 65] & 0x00ffffff) != 0;
			if (lit == 0 && dark_told < 20) {
				dark_told++;
				num("redwood: backboardd: a black frame from CoreAnimation at swap ", swaps);
				num("redwood: backboardd:   its surface ", GetID(building[i]));
			}
			Memcpy(GetBase(given[i]), src, n < m ? n : m);
			layers_given++;
			if (AbsTime && in_window(AbsTime()))
				tl("S", AbsTime(), swaps, given_k[i] * 10 + i, GetID(building[i]) * 1000 + GetID(given[i]), lit);
		}
	}
	if (!layers_given && AbsTime && in_window(AbsTime()))
		tl("E", AbsTime(), swaps, 0, 0, 0);
	if (!layers_given && dark_told < 20) {
		dark_told++;
		num("redwood: backboardd: a swap with no surface of CoreAnimation's: ", swaps);
	}
	int ret = impl ? impl(fb) : (int)0xe00002c2;
	for (int i = 0; i < LAYERS; i++) {
		if (building[i])
			Release(building[i]);
		building[i] = 0;
		given[i] = 0;
	}
	if (told < 8)
		told++;
	return ret;
}

typedef int (*swap_cancel_fn)(void *, long);

/* IOMobileFramebufferSwapCancel: the swap being built is not made; what we noted for it goes */
static int my_swap_cancel(void *fb, long arg)
{
	swap_cancel_fn impl = fb ? *(swap_cancel_fn *)((char *)fb + 0x500) : 0;
	static unsigned long cancels;
	cancels++;
	if (AbsTime && in_window(AbsTime()))
		tl("C", AbsTime(), cancels, (unsigned long)arg, building[0] ? GetID(building[0]) : 0, 0);
	for (int i = 0; i < LAYERS; i++) {
		if (building[i])
			Release(building[i]);
		building[i] = 0;
		given[i] = 0;
	}
	return impl ? impl(fb, arg) : (int)0xe00002c2;
}

/*
 * IOMobileFramebufferSetIdleBuffer: the surface the display is to show when no swap comes. CoreAnimation sets
 * one at the start; on this port the screen went black ~45 ms after the last swap whenever the swaps paused
 * (scrolling stopped, ~1 a second) with no swap of backboardd's behind it (rec_secs recording against the swap
 * timeline). Here it is written down and not passed on: the last swap stays on the screen.
 */
static int my_set_idle_buffer(void *fb, void *surface, long arg)
{
	(void)fb;
	static int said;
	if (said++ < 10) {
		num("redwood: backboardd: SetIdleBuffer refused, surface ", surface ? GetID(surface) : 0);
		num("redwood: backboardd:   argument ", arg);
	}
	if (AbsTime && in_window(AbsTime()))
		tl("I", AbsTime(), surface ? GetID(surface) : 0, (unsigned long)arg, 0, 0);
	return 0;
}

static unsigned long answers;

/* CoreAnimation's surfaces are never on the display now: each is free again once its swap is copied */
static int my_is_replaceable(void *fb, void *surface, long unused, unsigned char *replaceable)
{
	(void)fb; (void)unused;
	int pending = 0;
	for (int i = 0; i < LAYERS; i++)
		pending |= surface && building[i] == surface;
	*replaceable = !pending;
	if (++answers == 5000)
		num("redwood: backboardd: replaceable asked ", (long)answers);
	return 0;
}

/* one instruction, in place (copy-on-write of its page) */
static int patch_word(void *where, unsigned insn)
{
	int (*vm_protect)(unsigned, uintptr_t, size_t, int, int) = dlsym(RTLD_DEFAULT, "vm_protect");
	unsigned *self = dlsym(RTLD_DEFAULT, "mach_task_self_");
	void (*flush)(void *, size_t) = dlsym(RTLD_DEFAULT, "sys_icache_invalidate");
	uintptr_t page = (uintptr_t)where & ~(uintptr_t)0x3fff;

	if (!vm_protect || !self || !flush)
		return -1;
	int kr = vm_protect(*self, page, 0x4000, 0, 1 | 2 | 0x10);
	if (kr != 0)
		return kr;
	*(unsigned *)where = insn;
	kr = vm_protect(*self, page, 0x4000, 0, 1 | 4);
	flush(where, 4);
	return kr;
}

/* ldr x16, #8; br x16; .quad target */
static int patch(void *where, void *target)
{
	int (*vm_protect)(unsigned, uintptr_t, size_t, int, int) = dlsym(RTLD_DEFAULT, "vm_protect");
	unsigned *self = dlsym(RTLD_DEFAULT, "mach_task_self_");
	void (*flush)(void *, size_t) = dlsym(RTLD_DEFAULT, "sys_icache_invalidate");
	uintptr_t page = (uintptr_t)where & ~(uintptr_t)0x3fff;

	if (!vm_protect || !self || !flush)
		return -1;
	int kr = vm_protect(*self, page, 0x4000, 0, 1 | 2 | 0x10);      /* read, write, copy */
	if (kr != 0)
		return kr;
	unsigned *p = where;
	p[0] = 0x58000050;      /* ldr x16, #8 */
	p[1] = 0xd61f0200;      /* br x16 */
	*(void **)(p + 2) = target;
	kr = vm_protect(*self, page, 0x4000, 0, 1 | 4);                 /* read, execute */
	flush(where, 16);
	return kr;
}

void touch12_start(void);

/* WORD (like "gl=1") among the space-separated boot-args, whole */
static int has_word(const char *s, const char *word)
{
	for (const char *p = s; *p; p++) {
		if (p != s && p[-1] != ' ')
			continue;
		const char *a = p, *b = word;
		while (*b && *a == *b)
			a++, b++;
		if (!*b && (*a == ' ' || *a == 0))
			return 1;
	}
	return 0;
}

__attribute__((constructor)) static void init(void)
{
	touch12_start();
	dlopen("/System/Library/Frameworks/IOSurface.framework/IOSurface", 1);
	dlopen("/System/Library/PrivateFrameworks/IOMobileFramebuffer.framework/IOMobileFramebuffer", 1);
	GetUseCount = dlsym(RTLD_DEFAULT, "IOSurfaceGetUseCount");
	IsInUse = dlsym(RTLD_DEFAULT, "IOSurfaceIsInUse");
	DecrementUseCount = dlsym(RTLD_DEFAULT, "IOSurfaceDecrementUseCount");
	GetID = dlsym(RTLD_DEFAULT, "IOSurfaceGetID");
	Retain = dlsym(RTLD_DEFAULT, "CFRetain");
	Release = dlsym(RTLD_DEFAULT, "CFRelease");
	SurfaceCreate = dlsym(RTLD_DEFAULT, "IOSurfaceCreate");
	GetBase = dlsym(RTLD_DEFAULT, "IOSurfaceGetBaseAddress");
	GetAllocSize = dlsym(RTLD_DEFAULT, "IOSurfaceGetAllocSize");
	GetWidth = dlsym(RTLD_DEFAULT, "IOSurfaceGetWidth");
	GetHeight = dlsym(RTLD_DEFAULT, "IOSurfaceGetHeight");
	GetBytesPerRow = dlsym(RTLD_DEFAULT, "IOSurfaceGetBytesPerRow");
	GetBytesPerElement = dlsym(RTLD_DEFAULT, "IOSurfaceGetBytesPerElement");
	GetPixelFormat = dlsym(RTLD_DEFAULT, "IOSurfaceGetPixelFormat");
	DictCreate = dlsym(RTLD_DEFAULT, "CFDictionaryCreateMutable");
	DictSet = dlsym(RTLD_DEFAULT, "CFDictionarySetValue");
	NumberCreate = dlsym(RTLD_DEFAULT, "CFNumberCreate");
	Memcpy = dlsym(RTLD_DEFAULT, "memcpy");
	void *set_layer = dlsym(RTLD_DEFAULT, "IOMobileFramebufferSwapSetLayer");
	void *swap_end = dlsym(RTLD_DEFAULT, "IOMobileFramebufferSwapEnd");
	void *is_replaceable = dlsym(RTLD_DEFAULT, "IOMobileFramebufferSurfaceIsReplaceable");
	void *swap_cancel = dlsym(RTLD_DEFAULT, "IOMobileFramebufferSwapCancel");
	void *set_idle = dlsym(RTLD_DEFAULT, "IOMobileFramebufferSetIdleBuffer");
	AbsTime = dlsym(RTLD_DEFAULT, "mach_absolute_time");
	if (AbsTime)
		started = AbsTime();

	if (!GetUseCount || !IsInUse || !DecrementUseCount || !GetID || !Retain || !Release || !SurfaceCreate || !GetBase || !GetAllocSize || !GetWidth || !GetHeight || !GetBytesPerRow || !GetBytesPerElement || !GetPixelFormat || !DictCreate || !DictSet || !NumberCreate || !Memcpy || !set_layer || !swap_end || !is_replaceable) {
		say("redwood: backboardd: symbols missing, display swaps left alone\n");
		return;
	}
	num("redwood: backboardd: SwapSetLayer patched (0 = yes): ", patch(set_layer, (void *)my_set_layer));
	num("redwood: backboardd: SwapEnd patched (0 = yes): ", patch(swap_end, (void *)my_swap_end));
	num("redwood: backboardd: SurfaceIsReplaceable patched (0 = yes): ", patch(is_replaceable, (void *)my_is_replaceable));
	if (swap_cancel)
		num("redwood: backboardd: SwapCancel patched (0 = yes): ", patch(swap_cancel, (void *)my_swap_cancel));
	if (set_idle)
		num("redwood: backboardd: SetIdleBuffer patched (0 = yes): ", patch(set_idle, (void *)my_set_idle_buffer));

	/*
	 * CoreAnimation's thread "com.apple.coreanimation.asynchronous" runs a timer whose work (QuartzCore
	 * 0x1852f5634 in 16G102, unslid) takes MTLCreateSystemDefaultDevice() -- nil here, there is no Metal --
	 * and reads through it: backboardd died (bad access at 0, pc 0x...5648), SpringBoard with it. Its Metal
	 * part is skipped: "ldr x0, [x0]" at +0x14 becomes "b +0x14" (to the cleanup after it).
	 */
	uintptr_t slide = (uintptr_t)swap_end - 0x1840c21c0UL;
	unsigned *at = (unsigned *)(0x1852f5648UL + slide);
	if (at[0] == 0xf9400000 && at[1] == 0xf9400008)        /* ldr x0, [x0]; ldr x8, [x0]: 16G102 as expected */
		num("redwood: backboardd: CoreAnimation's Metal job skipped (0 = yes): ", patch_word(at, 0x14000005));
	else
		say("redwood: backboardd: CoreAnimation's Metal job NOT patched (not the expected code)\n");

	/*
	 * With boot-arg gl=1 (and gpu=1 for the Adreno) CoreAnimation draws through OpenGL ES: our
	 * libredwood-gl.dylib (the iOS 16 port's eagl.c, Mesa/freedreno behind it) replaces EAGLContext's
	 * methods when it loads, before the render server makes its first context. Metal stays nil
	 * (accel=0), so CoreAnimation's renderer() goes on to [EAGLContext initWithAPI:] and takes ours.
	 */
	int (*by_name)(const char *, void *, unsigned long *, void *, unsigned long) = dlsym(RTLD_DEFAULT, "sysctlbyname");
	static char args[1024];
	unsigned long size = sizeof(args) - 1;
	if (by_name && by_name("kern.bootargs", args, &size, 0, 0) == 0 && has_word(args, "gl=1")) {
		if (dlopen("/redwood/lib/libredwood-gl.dylib", 1))
			say("redwood: backboardd: OpenGL ES library loaded (gl=1)\n");
		else
			say("redwood: backboardd: gl=1 but /redwood/lib/libredwood-gl.dylib DID NOT LOAD; software rendering\n");
	}
}
