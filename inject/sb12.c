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

/*
 * The status bar's Wi-Fi item: SBWiFiManager calls Wi-Fi the primary interface only when Network.framework's
 * path monitor says the system's path goes over a Wi-Fi interface; en0 is a plain Ethernet-like interface
 * of the port's kernel, so it never does and the item stays hidden although the network works. Associated
 * is taken as primary (there is no other interface).
 * And SBWiFiManager's "associated" is a cache that only wifid's link-change event updates, which does not
 * come; so every 5 s a timer on the main queue makes it ask wifid itself (-_updateCurrentNetwork, which
 * calls WiFiDeviceClientCopyCurrentNetwork and tells the status bar) and read the signal again.
 */
static char (*original_is_primary)(void *, SEL);
static int (*original_bars)(void *, SEL);
static int said_primary = -1, said_bars = -1;

static void num(const char *label, long v)
{
	char b[160];
	int n = 0;
	while (label[n] && n < 120) { b[n] = label[n]; n++; }
	char d[24];
	int k = 0;
	if (v < 0) { b[n++] = '-'; v = -v; }
	do { d[k++] = '0' + v % 10; v /= 10; } while (v);
	while (k) b[n++] = d[--k];
	b[n++] = '\n';
	write(2, b, n);
}

static char is_primary(void *self, SEL cmd)
{
	char primary = original_is_primary(self, cmd);
	char (*send)(void *, SEL) = dlsym((void *)-2, "objc_msgSend");
	char associated = send ? send(self, sel_registerName("isAssociated")) : 0;
	int now = (primary ? 1 : 0) | (associated ? 2 : 0);
	if (now != said_primary) {
		said_primary = now;
		num("redwood: SpringBoard: Wi-Fi primary/associated (1: primary, 2: associated) ", now);
	}
	return primary || associated;
}

static int bars(void *self, SEL cmd)
{
	int n = original_bars(self, cmd);
	if (n != said_bars) {
		said_bars = n;
		num("redwood: SpringBoard: Wi-Fi bars ", (long)n);
	}
	return n;
}

/*
 * The status bar's Wi-Fi item comes from the telephony side: -[SBStatusBarStateAggregator _updateDataNetworkItem]
 * shows it when the primary subscription's dataConnectionType is 12 (Wi-Fi) and isProvidingDataConnection. Type 12
 * is set by -[SBTelephonyManager _updateWifiState] (Wi-Fi powered, primary, associated -> _setIsUsingWiFiConnection:),
 * which wifid's link events would trigger. isProvidingDataConnection is CommCenter's word; there is none here, so
 * a Wi-Fi type counts as providing.
 */
static char (*original_providing)(void *, SEL);

static char providing(void *self, SEL cmd)
{
	char yes = original_providing ? original_providing(self, cmd) : 0;
	long (*type)(void *, SEL) = dlsym((void *)-2, "objc_msgSend");
	return yes || (type && type(self, sel_registerName("dataConnectionType")) == 12);
}

static void wifi_status_bar(void)
{
	void *(*send)(void *, SEL) = dlsym((void *)-2, "objc_msgSend");
	void *(*send_int)(void *, SEL, long) = (void *(*)(void *, SEL, long))send;
	long (*send_long)(void *, SEL) = (long (*)(void *, SEL))send;
	Class t = objc_getClass("SBTelephonyManager");
	void *telephony = t ? send_int((void *)t, sel_registerName("sharedTelephonyManagerCreatingIfNecessary:"), 1) : 0;
	if (!telephony)
		return;
	send(telephony, sel_registerName("_updateWifiState"));
	void *info = send(telephony, sel_registerName("subscriptionInfo"));
	long state = info ? 1 + send_long(info, sel_registerName("dataConnectionType")) * 10 +
	    ((char)send_long(info, sel_registerName("isProvidingDataConnection")) ? 1000 : 0) : 0;
	static long said = -1;
	if (state != said) {
		said = state;
		num("redwood: SpringBoard: subscription (0: none; 1 + 10 x data type + 1000 if providing) ", (int)state);
	}
}

static void wifi_refresh(void *context)
{
	(void)context;
	void *(*send)(void *, SEL) = dlsym((void *)-2, "objc_msgSend");
	Class c = objc_getClass("SBWiFiManager");
	if (!send || !c)
		return;
	void *manager = send((void *)c, sel_registerName("sharedInstance"));
	if (!manager)
		return;
	/* SpringBoard looked for wifid's device once, before wifid had made it (it makes it when en0 exists) */
	char (*ask)(void *, SEL) = (char (*)(void *, SEL))send;
	char present = ask(manager, sel_registerName("devicePresent"));
	if (!present)
		send(manager, sel_registerName("updateDevicePresence"));
	send(manager, sel_registerName("_updateCurrentNetwork"));
	send(manager, sel_registerName("updateSignalStrength"));
	static int said_state = -1;
	int state = (present ? 1 : 0) | (ask(manager, sel_registerName("_cachedIsAssociated")) ? 2 : 0) |
	    (send(manager, sel_registerName("currentNetworkName")) ? 4 : 0);
	if (state != said_state) {
		said_state = state;
		num("redwood: SpringBoard: Wi-Fi state (1: device, 2: associated, 4: a network name) ", state);
	}
	wifi_status_bar();
}

static void start_wifi_timer(void)
{
	void *(*create)(const void *, unsigned long, unsigned long, void *) = dlsym((void *)-2, "dispatch_source_create");
	void (*set_timer)(void *, unsigned long long, unsigned long long, unsigned long long) = dlsym((void *)-2, "dispatch_source_set_timer");
	void (*set_handler)(void *, void (*)(void *)) = dlsym((void *)-2, "dispatch_source_set_event_handler_f");
	void (*resume)(void *) = dlsym((void *)-2, "dispatch_resume");
	unsigned long long (*when)(unsigned long long, long long) = dlsym((void *)-2, "dispatch_time");
	const void *timer_type = dlsym((void *)-2, "_dispatch_source_type_timer");
	void *main_queue = dlsym((void *)-2, "_dispatch_main_q");
	if (!create || !set_timer || !set_handler || !resume || !when || !timer_type || !main_queue) {
		say("redwood: SpringBoard: Wi-Fi refresh timer NOT started\n");
		return;
	}
	void *timer = create(timer_type, 0, 0, main_queue);
	if (!timer)
		return;
	set_handler(timer, wifi_refresh);
	set_timer(timer, when(0, 10000000000LL), 5000000000ULL, 500000000ULL);     /* from 10 s on, every 5 s */
	resume(timer);
	say("redwood: SpringBoard: Wi-Fi refresh every 5 s\n");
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
	original_is_primary = (char (*)(void *, SEL))replace("SBWiFiManager", "isPrimaryInterface", (IMP)is_primary);
	original_bars = (int (*)(void *, SEL))replace("SBWiFiManager", "signalStrengthBars", (IMP)bars);
	original_providing = (char (*)(void *, SEL))replace("SBTelephonySubscriptionInfo", "isProvidingDataConnection", (IMP)providing);
	say(original_providing ? "redwood: SpringBoard: Wi-Fi counts as a data connection\n"
	    : "redwood: SpringBoard: isProvidingDataConnection NOT replaced\n");
	say(original_is_primary && original_bars ? "redwood: SpringBoard: Wi-Fi associated counts as primary\n"
	    : "redwood: SpringBoard: SBWiFiManager NOT replaced\n");
	if (original_is_primary)
		start_wifi_timer();
}
