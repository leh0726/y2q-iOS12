/*
 * libredwood-webkit12.dylib (iOS 12, inside MobileSafari through /etc/inject.conf).
 *
 * WebCore::IOSurface::convertToFormat (16G102 WebCore, unslid 0x1899ef1d4) makes a hardware scaler once
 * (IOSurfaceAcceleratorCreate) and adds its run-loop source to the main run loop. This phone has no Apple
 * scaler: the scaler is NULL, its source NULL, and CFRunLoopAddSource(main, NULL, ...) faults at 0x60.
 * Safari does it for its page snapshots (a tab's picture, made smaller in YUV), and quit.
 *
 * IOSurface.framework's IOSurfaceAccelerator* functions only jump through a table of function pointers
 * in IOSurface's data (unslid 0x1bafedce0, filled once from IOSurfaceAccelerator.framework). Three entries
 * are replaced; no code is changed (an app's code pages may not be written):
 *   +0xf8  Create            -> an accelerator that exists (a static object nobody looks into)
 *   +0x118 GetRunLoopSource  -> a run-loop source that never fires
 *   +0x28  TransformSurface  -> kIOReturnUnsupported, and the completion is never called (the snapshot is
 *                               not made smaller; WebKit keeps the full one)
 * Each trampoline's load of its entry is checked first; nothing is changed if IOSurface is not the
 * expected build. It is done on the main queue's first turn, before any page is shown. Built without an SDK: everything is found with dlsym.
 */
typedef unsigned long size_t;
typedef long ssize_t;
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

static unsigned long fake_accelerator[32];
static void *source;

static int my_create(void *allocator, void *properties, void **out)
{
	(void)allocator;
	(void)properties;
	if (out)
		*out = fake_accelerator;
	return 0;
}

static void never(void *info)
{
	(void)info;
}

static void *my_run_loop_source(void *accelerator)
{
	(void)accelerator;
	return source;
}

static int my_transform(void *a, void *b, void *c, void *d, void *e, void *f, void *g, void *h)
{
	(void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g, (void)h;
	return (int)0xe00002c7;         /* kIOReturnUnsupported */
}

/* (done later, on the main queue: in the constructor the app's frameworks are not set up yet, and loading
 * IOSurface and making CF objects there made Safari abort at once) */
static void setup(void *unused)
{
	(void)unused;
	/* IOSurface's own: IOSurfaceAccelerator.framework exports the same names (the real functions) */
	void *iosurface = dlopen("/System/Library/Frameworks/IOSurface.framework/IOSurface", 1);
	dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", 1);
	if (iosurface == 0) {
		say("redwood: Safari: IOSurface not opened\n");
		return;
	}
	unsigned *create = dlsym(iosurface, "IOSurfaceAcceleratorCreate");
	unsigned *get_source = dlsym(iosurface, "IOSurfaceAcceleratorGetRunLoopSource");
	unsigned *transform = dlsym(iosurface, "IOSurfaceAcceleratorTransformSurface");
	void *(*source_create)(void *, long, void *) = dlsym(RTLD_DEFAULT, "CFRunLoopSourceCreate");

	if (!create || !get_source || !transform || !source_create) {
		say("redwood: Safari: IOSurfaceAccelerator functions not found\n");
		return;
	}
	long slide = (long)((uintptr_t)create - 0x1821de28cUL);
	if ((uintptr_t)get_source - slide != 0x1821de344UL || (uintptr_t)transform - slide != 0x1821de42cUL ||
	    create[0x24 / 4] != 0xf9407ec3 || get_source[0x18 / 4] != 0xf9408e81 || transform[0x44 / 4] != 0xf9401768) {
		say("redwood: Safari: IOSurface is not the expected build; left alone\n");
		return;
	}
	/* a source that never fires: version 0, every callback but perform empty */
	void *context[10] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, (void *)never };
	source = source_create(0, 0, context);
	if (source == 0) {
		say("redwood: Safari: no run-loop source; left alone\n");
		return;
	}
	/* fill the table the usual way first, so that its once-only filling does not come after us */
	void *real = 0;
	((int (*)(void *, void *, void **))create)(0, 0, &real);
	void **table = (void **)(0x1bafedce0UL + slide);
	table[0xf8 / 8] = (void *)my_create;
	table[0x118 / 8] = (void *)my_run_loop_source;
	table[0x28 / 8] = (void *)my_transform;
	say("redwood: Safari: no hardware scaler: snapshots kept as they are\n");
}

/*
 * Safari's data container. _SFSafariContainerPath (SafariServices, unslid 0x195c08c64) finds it once (a
 * dispatch_once; token at 0x1bb08e148, the answer, an NSString, at 0x1bb08e130) by asking the sandbox and
 * then LaunchServices; in a Safari with this library inserted that threw an exception, and Safari aborted
 * as it started. An app's data container is its HOME, so the answer is given before anybody asks: the
 * token marked done (~0) and HOME stored.
 */
extern const void *CFStringCreateWithCString(const void *, const char *, unsigned);

static void give_container_path(void)
{
	void *services = dlopen("/System/Library/Frameworks/SafariServices.framework/SafariServices", 1);
	unsigned *f = services ? dlsym(services, "_SFSafariContainerPath") : 0;
	char *(*get)(const char *) = dlsym(RTLD_DEFAULT, "getenv");
	const char *home = get ? get("HOME") : 0;
	if (f == 0 || home == 0 || home[0] != '/') {
		say("redwood: Safari: container path left alone (no function or no HOME)\n");
		return;
	}
	long slide = (long)((uintptr_t)f - 0x195c08c64UL);
	if (f[1] != 0xf940a508 || f[5] != 0xf9409900) {
		say("redwood: Safari: _SFSafariContainerPath is not the expected code; left alone\n");
		return;
	}
	long *token = (long *)(0x1bb08e148UL + slide);
	const void **answer = (const void **)(0x1bb08e130UL + slide);
	if (*token == -1)
		return;                 /* (already found) */
	const void *path = CFStringCreateWithCString(0, home, 0x08000100);
	if (path == 0)
		return;
	*answer = path;         /* kept for the life of the process, as the original keeps its own */
	__atomic_store_n(token, -1L, __ATOMIC_RELEASE);
	say("redwood: Safari: container path given (HOME)\n");
}

__attribute__((constructor)) static void init(void)
{
	give_container_path();
	void (*async_f)(void *, void *, void (*)(void *)) = dlsym(RTLD_DEFAULT, "dispatch_async_f");
	void *main_queue = dlsym(RTLD_DEFAULT, "_dispatch_main_q");
	if (async_f && main_queue)
		async_f(main_queue, 0, setup);
}
