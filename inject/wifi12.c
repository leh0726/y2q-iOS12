/*
 * libredwood-wifi12.dylib (iOS 12, inside wifid through /etc/inject.conf).
 *
 * The kernel shows the radio to iOS the way iOS 16 looks for it (RedwoodWLAN.cpp, from the iOS 16 port):
 * a service of its own class RedwoodWLAN (an IONetworkInterface) with IO80211InterfaceRole =
 * "Infrastructure", IOInterfaceName and BSD Name "en0", under an IO80211Controller. iOS 16's wifid finds
 * its device by that property; 16G102's wifid asks for the class instead --
 * IOServiceMatching("IO80211Interface") with an IOServicePublish notification (wifid 0x10008a7ec) --
 * and so it never found one: no device, Settings without Wi-Fi, SpringBoard "failed to acquire
 * WiFiDeviceClientRef".
 *
 * Having found it, wifid looks the interface up again by its BSD name and asks
 * IOObjectConformsTo(service, "IO80211Interface") (wifid 0x1000a810c) before it makes its device; so
 * IOObjectConformsTo is patched too: it walks the class chain itself (IOObjectCopyClass,
 * IOObjectCopySuperclassForClass) and counts RedwoodWLAN as an IO80211Interface.
 *
 * And the requests themselves: two of 16G102's structures are older than the kernel's (iOS 16.5's), so
 * ioctl is patched too and translates them on the way:
 *   - SCAN_REQ (10): 2516 bytes, 128 channels at 0x48 (the kernel's: 5456 bytes, the same up to the channels);
 *   - SCAN_RESULT (11), CURRENT_NETWORK (103): 152 bytes, the same as the kernel's up to 0x8c, but the
 *     information elements are not in the structure: their length is at 0x8a (in: the room there is), a
 *     pointer to them at 0x90 (the kernel's: 1164 bytes, the elements inline at 0x8c).
 * Every other ioctl goes to the kernel as it is (a system call: the function's start is overwritten).
 *
 * Here IOServiceMatching is patched (copy-on-write of its page, as bb12.c does) for this process: asked
 * for "IO80211Interface" it matches RedwoodWLAN, any other name as before. The requests that follow go
 * through ioctls on a socket, which the kernel's redwood_apple80211.c answers (configd already uses them).
 * Built without an SDK: everything is found with dlsym.
 */
typedef unsigned long size_t;
typedef long ssize_t;
typedef unsigned long uintptr_t;
typedef const void *CFTypeRef;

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

static int same(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static CFTypeRef (*DictCreate)(CFTypeRef, long, const void *, const void *);
static void (*DictSet)(CFTypeRef, CFTypeRef, CFTypeRef);
static CFTypeRef (*StringCreate)(CFTypeRef, const char *, unsigned);
static void (*Release)(CFTypeRef);
static const void *KeyCallBacks, *ValueCallBacks;
static unsigned asked;

/* IOServiceMatching(name): { IOProviderClass = name }, with RedwoodWLAN for IO80211Interface */
static CFTypeRef my_matching(const char *name)
{
	const unsigned utf8 = 0x08000100;
	CFTypeRef dict, key, value;

	if (name == 0)
		return 0;
	if (same(name, "IO80211Interface")) {
		if (asked++ < 4)
			say("redwood: wifid: IOServiceMatching(\"IO80211Interface\") -> RedwoodWLAN\n");
		name = "RedwoodWLAN";
	}
	dict = DictCreate(0, 0, KeyCallBacks, ValueCallBacks);
	key = StringCreate(0, "IOProviderClass", utf8);
	value = StringCreate(0, name, utf8);
	if (dict && key && value)
		DictSet(dict, key, value);
	if (key)
		Release(key);
	if (value)
		Release(value);
	return dict;
}

static CFTypeRef (*CopyClass)(unsigned);
static CFTypeRef (*CopySuper)(CFTypeRef);
static int (*Equal)(CFTypeRef, CFTypeRef);
static unsigned conformed;

/* IOObjectConformsTo(object, name), by walking the class chain; RedwoodWLAN is an IO80211Interface */
static int my_conforms(unsigned object, const char *name)
{
	const unsigned utf8 = 0x08000100;
	int wlan = same(name, "IO80211Interface"), yes = 0;
	CFTypeRef want = StringCreate(0, name, utf8), alias = wlan ? StringCreate(0, "RedwoodWLAN", utf8) : 0;
	CFTypeRef cls = CopyClass(object);

	while (cls && !yes) {
		if ((want && Equal(cls, want)) || (alias && Equal(cls, alias)))
			yes = 1;
		CFTypeRef up = CopySuper(cls);
		Release(cls);
		cls = up;
	}
	if (cls)
		Release(cls);
	if (want)
		Release(want);
	if (alias)
		Release(alias);
	if (wlan && conformed++ < 4)
		say(yes ? "redwood: wifid: IOObjectConformsTo(IO80211Interface): yes\n" : "redwood: wifid: IOObjectConformsTo(IO80211Interface): no\n");
	return yes;
}

struct a80211req {
	char name[16];
	unsigned type, value, length;
	void *data;
};

static int *(*error_slot)(void);

static void copy_bytes(void *to, const void *from, size_t n)
{
	volatile unsigned char *t = to;
	const unsigned char *f = from;
	while (n--)
		*t++ = *f++;
}

static void zero_bytes(void *to, size_t n)
{
	volatile unsigned char *t = to;
	while (n--)
		*t++ = 0;
}

static long raw_ioctl(int fd, unsigned long cmd, void *arg)
{
	register long x0 __asm__("x0") = fd;
	register unsigned long x1 __asm__("x1") = cmd;
	register void *x2 __asm__("x2") = arg;
	long failed;

	__asm__ volatile("mov x16, #54\n\tsvc #0x80\n\tcset %1, cs" : "+r"(x0), "=r"(failed) : "r"(x1), "r"(x2) : "x16", "x17", "memory", "cc");
	if (failed) {
		if (error_slot)
			*error_slot() = (int)x0;
		return -1;
	}
	return x0;
}

static unsigned translated[3];

static int my_ioctl(int fd, unsigned long cmd, ...)
{
	__builtin_va_list ap;
	__builtin_va_start(ap, cmd);
	void *arg = __builtin_va_arg(ap, void *);
	__builtin_va_end(ap);

	struct a80211req *r = arg;
	unsigned long group = cmd & 0x1fff00ff;         /* without the direction bits: 'i' 200 / 201 with 40 bytes */
	if (r == 0 || (group != (0x002869c8 & 0x1fff00ff) && group != (0x002869c9 & 0x1fff00ff)) || r->data == 0)
		return (int)raw_ioctl(fd, cmd, arg);

	if ((cmd & 0xff) == 0xc8 && r->type == 10 && r->length == 2516) {
		unsigned char *old = r->data, now[5456];
		zero_bytes(now, sizeof(now));
		unsigned count = *(unsigned *)(old + 0x44);
		if (count > 128)
			count = 128;
		copy_bytes(now, old, 0x48 + count * 12);
		*(unsigned *)(now + 0x44) = count;
		struct a80211req copy = *r;
		copy.data = now;
		copy.length = 5456;
		long ret = raw_ioctl(fd, cmd, &copy);
		if (translated[0]++ < 2)
			say("redwood: wifid: SCAN_REQ 2516 -> 5456 bytes\n");
		return (int)ret;
	}
	if ((cmd & 0xff) == 0xc9 && (r->type == 11 || r->type == 103) && r->length == 0x98) {
		unsigned char *old = r->data, now[1164];
		zero_bytes(now, sizeof(now));
		unsigned short room = *(unsigned short *)(old + 0x8a);
		unsigned char *elements = *(unsigned char **)(old + 0x90);
		if (elements == 0)
			room = 0;
		if (room > 1024)
			room = 1024;
		copy_bytes(now, old, 0x8c);
		*(unsigned short *)(now + 0x8a) = room;
		struct a80211req copy = *r;
		copy.data = now;
		copy.length = 1164;
		long ret = raw_ioctl(fd, cmd, &copy);
		if (ret == 0) {
			unsigned short got = *(unsigned short *)(now + 0x8a);
			if (got > room)
				got = 0;
			copy_bytes(old, now, 0x8a);
			*(unsigned short *)(old + 0x8a) = got;
			if (got)
				copy_bytes(elements, now + 0x8c, got);
		}
		r->value = copy.value;
		if (ret == 0 && translated[r->type == 11 ? 1 : 2]++ < 2)
			say(r->type == 11 ? "redwood: wifid: SCAN_RESULT 1164 -> 152 bytes\n" : "redwood: wifid: CURRENT_NETWORK 1164 -> 152 bytes\n");
		return (int)ret;
	}
	return (int)raw_ioctl(fd, cmd, arg);
}

/* mach_vm_protect as the trap itself: ioctl and libsystem_kernel's vm_protect share a page, and while
 * the page is writable it cannot be run */
static int raw_vm_protect(unsigned task, uintptr_t address, size_t size, int set_maximum, int protection)
{
	register long x0 __asm__("x0") = task;
	register uintptr_t x1 __asm__("x1") = address;
	register size_t x2 __asm__("x2") = size;
	register long x3 __asm__("x3") = set_maximum;
	register long x4 __asm__("x4") = protection;

	__asm__ volatile("mov x16, #-14\n\tsvc #0x80" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4) : "x16", "x17", "memory", "cc");
	return (int)x0;
}

static int patch(void *where, void *target)
{
	int (*vm_protect)(unsigned, uintptr_t, size_t, int, int) = raw_vm_protect;    /* (not libsystem_kernel's: it may be on the page) */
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

/*
 * The keyboard: UIKit draws the iPhone X keyboard (globe and dictation below the keys) only when
 * -[UIDevice _hasHomeButton] is NO, i.e. MobileGestalt's HomeButtonType (key JwLB44/jEB8aFDpXQ16Tuw) is 2.
 * The loader puts home-button-type = 2 in the device tree's product node; MobileGestalt keeps its answers
 * in a cache on /var, made before that. wifid runs as root: 5 s after it starts it says what both answer,
 * and when the device tree has 2 and MobileGestalt does not, removes the cache (made again at the next start).
 */
static void say_num(const char *label, long v)
{
	char b[160];
	int n = 0;
	while (label[n] && n < 120) { b[n] = label[n]; n++; }
	if (v < 0) { b[n++] = '-'; v = -v; }
	char d[24];
	int k = 0;
	do { d[k++] = '0' + v % 10; v /= 10; } while (v);
	while (k) b[n++] = d[--k];
	b[n++] = '\n';
	write(2, b, n);
}

static void check_home_button(void *unused)
{
	(void)unused;
	const unsigned utf8 = 0x08000100;
	dlopen("/usr/lib/libMobileGestalt.dylib", 1);
	unsigned (*from_path)(unsigned, const char *) = dlsym(RTLD_DEFAULT, "IORegistryEntryFromPath");
	CFTypeRef (*property)(unsigned, CFTypeRef, CFTypeRef, unsigned) = dlsym(RTLD_DEFAULT, "IORegistryEntryCreateCFProperty");
	const unsigned char *(*bytes)(CFTypeRef) = dlsym(RTLD_DEFAULT, "CFDataGetBytePtr");
	long (*length)(CFTypeRef) = dlsym(RTLD_DEFAULT, "CFDataGetLength");
	int (*answer)(CFTypeRef) = dlsym(RTLD_DEFAULT, "MGGetSInt32Answer");
	int (*remove)(const char *) = dlsym(RTLD_DEFAULT, "unlink");
	if (!from_path || !property || !bytes || !length || !answer || !remove || !StringCreate || !Release) {
		say("redwood: keyboard: symbols missing\n");
		return;
	}
	long tree = -1;
	unsigned product = from_path(0, "IODeviceTree:/product");
	CFTypeRef name = StringCreate(0, "home-button-type", utf8);
	CFTypeRef value = product && name ? property(product, name, 0, 0) : 0;
	if (value && length(value) >= 4) {
		const unsigned char *b = bytes(value);
		tree = b[0] | b[1] << 8 | b[2] << 16 | (long)b[3] << 24;
	}
	if (value)
		Release(value);
	if (name)
		Release(name);
	CFTypeRef key = StringCreate(0, "JwLB44/jEB8aFDpXQ16Tuw", utf8);
	long mg = key ? answer(key) : -1;
	if (key)
		Release(key);
	say_num("redwood: keyboard: device tree home-button-type ", tree);
	say_num("redwood: keyboard: MobileGestalt HomeButtonType ", mg);
	/*
	 * Haptics: UIKit's feedback level is 2 when MobileGestalt says the haptics are closed-loop (key gqDn...,
	 * /product/haptics has closed-loop). Then every switch and slider of every app waits on mediaserverd's
	 * haptic server, which never answers. The loader no longer puts closed-loop there; a cache made before
	 * still says yes: remove it then too.
	 */
	int (*boolean)(CFTypeRef) = dlsym(RTLD_DEFAULT, "MGGetBoolAnswer");
	CFTypeRef loop_key = StringCreate(0, "gqDnklGQnpv5ilgh5uHckw", utf8);
	long loop = loop_key && boolean ? boolean(loop_key) : -1;
	if (loop_key)
		Release(loop_key);
	long tree_loop = -1;
	unsigned haptics = from_path(0, "IODeviceTree:/product/haptics");
	if (haptics) {
		CFTypeRef loop_name = StringCreate(0, "closed-loop", utf8);
		CFTypeRef v = loop_name ? property(haptics, loop_name, 0, 0) : 0;
		tree_loop = v ? 1 : 0;
		if (v)
			Release(v);
		if (loop_name)
			Release(loop_name);
	}
	say_num("redwood: haptics: device tree closed-loop ", tree_loop);
	say_num("redwood: haptics: MobileGestalt closed-loop ", loop);
	if ((tree == 2 && mg != 2) || (tree_loop == 0 && loop == 1)) {
		int r = remove("/private/var/containers/Shared/SystemGroup/systemgroup.com.apple.mobilegestaltcache/Library/Caches/com.apple.MobileGestalt.plist");
		say(r == 0 ? "redwood: keyboard: MobileGestalt cache removed: restart the phone\n"
		    : "redwood: keyboard: MobileGestalt cache NOT removed\n");
	}
}

__attribute__((constructor)) static void init(void)
{
	dlopen("/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit", 1);
	dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", 1);
	void *matching = dlsym(RTLD_DEFAULT, "IOServiceMatching");
	DictCreate = dlsym(RTLD_DEFAULT, "CFDictionaryCreateMutable");
	DictSet = dlsym(RTLD_DEFAULT, "CFDictionarySetValue");
	StringCreate = dlsym(RTLD_DEFAULT, "CFStringCreateWithCString");
	Release = dlsym(RTLD_DEFAULT, "CFRelease");
	KeyCallBacks = dlsym(RTLD_DEFAULT, "kCFTypeDictionaryKeyCallBacks");
	ValueCallBacks = dlsym(RTLD_DEFAULT, "kCFTypeDictionaryValueCallBacks");
	error_slot = dlsym(RTLD_DEFAULT, "__error");
	void *ioctl_fn = dlsym(RTLD_DEFAULT, "ioctl");
	if (ioctl_fn && patch(ioctl_fn, (void *)my_ioctl) == 0)
		say("redwood: wifid: ioctl patched: scan structures translated\n");
	else
		say("redwood: wifid: ioctl NOT patched\n");
	void *conforms = dlsym(RTLD_DEFAULT, "IOObjectConformsTo");
	CopyClass = dlsym(RTLD_DEFAULT, "IOObjectCopyClass");
	CopySuper = dlsym(RTLD_DEFAULT, "IOObjectCopySuperclassForClass");
	Equal = dlsym(RTLD_DEFAULT, "CFEqual");
	if (conforms && CopyClass && CopySuper && Equal && StringCreate && Release) {
		if (patch(conforms, (void *)my_conforms) == 0)
			say("redwood: wifid: IOObjectConformsTo patched: RedwoodWLAN is an IO80211Interface\n");
		else
			say("redwood: wifid: IOObjectConformsTo NOT patched\n");
	}
	if (!matching || !DictCreate || !DictSet || !StringCreate || !Release || !KeyCallBacks || !ValueCallBacks) {
		say("redwood: wifid: symbols missing, IOServiceMatching left alone\n");
		return;
	}
	if (patch(matching, (void *)my_matching) == 0)
		say("redwood: wifid: IOServiceMatching patched: IO80211Interface is RedwoodWLAN\n");
	else
		say("redwood: wifid: IOServiceMatching NOT patched\n");
	void (*after_f)(unsigned long long, void *, void *, void (*)(void *)) = dlsym(RTLD_DEFAULT, "dispatch_after_f");
	void *(*global_queue)(long, unsigned long) = dlsym(RTLD_DEFAULT, "dispatch_get_global_queue");
	unsigned long long (*when)(unsigned long long, long long) = dlsym(RTLD_DEFAULT, "dispatch_time");
	if (after_f && global_queue && when)
		after_f(when(0, 5000000000LL), global_queue(0, 0), 0, check_home_button);
}
