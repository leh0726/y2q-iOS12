/*
 * libredwood-sb12.dylib (iOS 12, inside SpringBoard through /etc/inject.conf): what the iOS 16
 * libredwood-sb.dylib (ref/G986N-iOS/userland/src/inject_sb.c) does about activation, for 16G102.
 *   - -[SBLockdownManager _setupActivationState] would ask mobileactivationd, which cannot activate
 *     this phone (no Apple server, no Secure Enclave); the answer is "activated": _state (int at +8,
 *     same offset in 16G102) = 2.
 *   - -[SBSetupManager _setSetupRequiredReason:] is always given 0: no setup assistant.
 * Built without an SDK, like nowarm.c.
 */
typedef struct objc_class *Class;
typedef struct objc_selector *SEL;
typedef struct objc_method *Method;
typedef void (*IMP)(void);
typedef unsigned long size_t;
typedef long ssize_t;

extern Class objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Method class_getInstanceMethod(Class, SEL);
extern Method class_getClassMethod(Class, SEL);
extern IMP method_setImplementation(Method, IMP);
extern ssize_t write(int, const void *, size_t);
struct sigaction_ { void (*handler)(int, void *, void *); unsigned int mask; int flags; };
extern int sigaction(int, const struct sigaction_ *, struct sigaction_ *);
extern long _dyld_get_image_vmaddr_slide(unsigned int);
extern void *dlsym(void *, const char *);

static void hex(const char *label, unsigned long v)
{
	char b[40];
	int n = 0;
	while (label[n]) { b[n] = label[n]; n++; }
	for (int i = 60; i >= 0; i -= 4) b[n++] = "0123456789abcdef"[(v >> i) & 15];
	b[n++] = '\n';
	write(2, b, n);
}

/* SIGTRAP (a brk in the code): say where, with the frame-pointer chain, then die as before */
static void on_trap(int sig, void *info, void *uc)
{
	(void)info;
	char *mc = *(char **)((char *)uc + 48);                 /* uc_mcontext */
	unsigned long fp = *(unsigned long *)(mc + 16 + 232);   /* __ss.__fp */
	unsigned long lr = *(unsigned long *)(mc + 16 + 240);
	unsigned long pc = *(unsigned long *)(mc + 16 + 256);
	write(2, "redwood: SpringBoard SIGTRAP\n", 29);
	hex("redwood: trap main slide 0x", (unsigned long)_dyld_get_image_vmaddr_slide(0));
	hex("redwood: trap pc 0x", pc);
	hex("redwood: trap lr 0x", lr);
	for (int i = 0; i < 40 && fp && !(fp & 7); i++) {
		unsigned long ret = ((unsigned long *)fp)[1];
		if (!ret) break;
		hex("redwood: trap ret 0x", ret);
		fp = ((unsigned long *)fp)[0];
	}
	struct sigaction_ dfl = { 0, 0, 0 };
	sigaction(sig, &dfl, 0);
}

static void say(const char *s)
{
	size_t n = 0;
	while (s[n])
		n++;
	write(2, s, n);
}

static void setup_activation_state(void *self, SEL cmd)
{
	(void)cmd;
	*(int *)((char *)self + 8) = 2;
}

static void (*original_set_setup_required_reason)(void *, SEL, long);

static void set_setup_required_reason(void *self, SEL cmd, long reason)
{
	if (reason != 0)
		say("redwood: SpringBoard wants the setup assistant; not here\n");
	original_set_setup_required_reason(self, cmd, 0);
}

/*
 * +[SBFStaticWallpaperView imageByScalingImage:withScaleFactor:needsLuminanceTreatment:] draws the wallpaper
 * smaller in a bitmap context; here that context cannot always be made and the method then CFReleases NULL
 * (a trap: SpringBoard died at every start, black screen). The wallpaper is used as it is.
 */
static void *wallpaper_unscaled(void *cls, SEL cmd, void *image)
{
	(void)cls; (void)cmd;
	return image;
}

/*
 * -[UIDevice _feedbackSupportLevel]: 2 on an iPhone X (haptics), and SpringBoard's feedback then asks the
 * haptic server in mediaserverd synchronously -- which never answers here ("[hcln] Sync call to server
 * timed out", 2 s each, on the main thread: the screen froze at every touch). There is no Taptic Engine
 * iOS can drive on this phone: no feedback.
 */
static long no_feedback(void *self, SEL cmd)
{
	(void)self; (void)cmd;
	return 0;
}

/*
 * +[XBApplicationSnapshotManifestImpl _outputFormatForSnapshot:]: the file format of the picture SpringBoard
 * keeps of an application that leaves the screen, shown while it comes back or starts. An iPhone X gets
 * ATX (an ASTC texture); CoreAnimation's software renderer here cannot draw that, so the picture was black
 * at every application launch and return. As inject_sb.c does for iOS 16: JPEG (3) when opaque, else PNG (0).
 */
static long snapshot_output_format(void *cls, SEL cmd, void *snapshot)
{
	(void)cls; (void)cmd;
	static Class (*get_class)(void *);
	static int (*send_bool)(void *, SEL);
	if (!get_class) {
		get_class = (Class (*)(void *))dlsym((void *)-2, "object_getClass");
		send_bool = (int (*)(void *, SEL))dlsym((void *)-2, "objc_msgSend");
	}
	SEL opaque = sel_registerName("isImageOpaque");
	if (snapshot && get_class && send_bool && class_getInstanceMethod(get_class(snapshot), opaque) && send_bool(snapshot, opaque))
		return 3;
	return 0;
}

static IMP replace(const char *cls, const char *sel, IMP with)
{
	Class c = objc_getClass(cls);
	Method m = c ? class_getInstanceMethod(c, sel_registerName(sel)) : 0;
	return m ? method_setImplementation(m, with) : 0;
}

__attribute__((constructor)) static void init(void)
{
	struct sigaction_ sa = { on_trap, 0, 0x40 /* SA_SIGINFO */ };
	sigaction(5 /* SIGTRAP */, &sa, 0);
	Class wc = objc_getClass("SBFStaticWallpaperView");
	Method wm = wc ? class_getClassMethod(wc, sel_registerName("imageByScalingImage:withScaleFactor:needsLuminanceTreatment:")) : 0;
	if (wm)
		method_setImplementation(wm, (IMP)wallpaper_unscaled);
	say(wm ? "redwood: SpringBoard: wallpaper scaling skipped\n" : "redwood: SpringBoard: wallpaper scaling NOT replaced\n");
	say(replace("UIDevice", "_feedbackSupportLevel", (IMP)no_feedback) ? "redwood: SpringBoard: haptic feedback off\n"
	    : "redwood: SpringBoard: haptic feedback NOT turned off\n");
	Class xb = objc_getClass("XBApplicationSnapshotManifestImpl");
	Method xm = xb ? class_getClassMethod(xb, sel_registerName("_outputFormatForSnapshot:")) : 0;
	if (xm)
		method_setImplementation(xm, (IMP)snapshot_output_format);
	say(xm ? "redwood: SpringBoard: application snapshots as JPEG/PNG\n" : "redwood: SpringBoard: application snapshot format NOT replaced\n");
	IMP a = replace("SBLockdownManager", "_setupActivationState", (IMP)setup_activation_state);
	original_set_setup_required_reason = (void (*)(void *, SEL, long))
	    replace("SBSetupManager", "_setSetupRequiredReason:", (IMP)set_setup_required_reason);
	say(a ? "redwood: SpringBoard: activation answered here\n" : "redwood: SpringBoard: activation NOT replaced\n");
	say(original_set_setup_required_reason ? "redwood: SpringBoard: setup assistant refused\n"
	    : "redwood: SpringBoard: setup assistant NOT replaced\n");
}
