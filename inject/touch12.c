/*
 * The touch screen for iOS 12's backboardd (part of libredwood-bb12.dylib).
 *
 * backboardd said "SUPER BAD ... no main display digitizer": there is no Apple multitouch driver here.
 * As the iOS 16 libredwood.dylib does (ref/G986N-iOS/userland/src/inject.c, send_touch/make_service),
 * a virtual HID service turns the samples of /dev/redwood-touch (the kernel's driver, touchscreen=1)
 * into digitizer events. 16G102 has no IOHIDVirtualServiceClientCreateWithCallbacks: its
 * IOHIDVirtualServiceClientCreate(client, properties, callbacks, target, refcon) takes five callbacks,
 * without a version (notification, setProperty, copyProperty, copyEvent, setOutputEvent).
 * Built without an SDK: everything is found with dlsym.
 */
typedef unsigned long size_t;
typedef long ssize_t;
typedef unsigned int uint32_t;
typedef unsigned long uint64_t;
typedef const void *CFTypeRef;

extern ssize_t write(int, const void *, size_t);
extern void *dlsym(void *, const char *);
#define RTLD_DEFAULT ((void *)-2)

struct redwood_touch {
	uint64_t time;
	uint32_t type;          /* 1 down, 2 move, 3 up, 4/5 buttons */
	uint32_t finger;
	uint32_t x, y;          /* 0..65535 */
};

#define DIGITIZER_HAND          3
#define DIGITIZER_RANGE         0x1
#define DIGITIZER_TOUCH         0x2
#define DIGITIZER_POSITION      0x4
#define DIGITIZER_FROM_EDGE_TIP 0x800
#define FIELD_IS_BUILT_IN       0x4
#define FIELD_DISPLAY_INTEGRATED 0xb0019
#define MAX_FINGERS             10
#define EDGE_SIDE               (16.0 / 375)
#define EDGE_TOP                (16.0 / 812)
#define EDGE_BOTTOM             (34.0 / 812)

static void tsay(const char *s)
{
	size_t n = 0;
	while (s[n])
		n++;
	write(2, s, n);
}

static void tnum(const char *label, long v)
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

#define F(ret, name, args) static ret (*name) args
F(void *, CFDictionaryCreateMutable, (void *, long, const void *, const void *));
F(void, CFDictionarySetValue, (void *, const void *, const void *));
F(const void *, CFDictionaryGetValue, (const void *, const void *));
F(void *, CFNumberCreate, (void *, long, const void *));
F(void *, CFArrayCreate, (void *, const void **, long, const void *));
F(void *, CFStringCreateWithCString, (void *, const char *, uint32_t));
F(int, CFEqual, (const void *, const void *));
F(const void *, CFRetain, (const void *));
F(void, CFRelease, (const void *));
F(void *, IOHIDEventSystemClientCreateWithType, (void *, int, void *));
F(void, IOHIDEventSystemClientScheduleWithDispatchQueue, (void *, void *));
F(void *, IOHIDVirtualServiceClientCreate, (void *, void *, const void *, void *, void *));
F(int, IOHIDVirtualServiceClientDispatchEvent, (void *, void *));
F(int, IOHIDVirtualServiceClientRemove, (void *));
F(void *, IOHIDEventCreateDigitizerEvent, (void *, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
    double, double, double, double, double, double, int, int, uint32_t));
F(void *, IOHIDEventCreateDigitizerFingerEvent, (void *, uint64_t, uint32_t, uint32_t, uint32_t,
    double, double, double, double, double, int, int, uint32_t));
F(void, IOHIDEventAppendEvent, (void *, void *, uint32_t));
F(void, IOHIDEventSetIntegerValue, (void *, uint32_t, long));
F(void *, IOHIDEventCreateKeyboardEvent, (void *, uint64_t, uint32_t, uint32_t, int, uint32_t));
F(int, CFNumberGetValue, (const void *, long, void *));
F(unsigned long, CFGetTypeID, (const void *));
F(unsigned long, CFNumberGetTypeID, (void));
F(void *, dispatch_queue_create, (const char *, void *));
F(int, pthread_create, (void *, void *, void *(*)(void *), void *));
F(int, open, (const char *, int, ...));
F(ssize_t, read, (int, void *, size_t));
F(unsigned, sleep, (unsigned));
F(int, usleep, (unsigned));

static const void *key_callbacks, *value_callbacks, *array_callbacks, *true_value;

static void *str(const char *s) { return CFStringCreateWithCString(0, s, 0x08000100 /* UTF-8 */); }
static void *number(int v) { return CFNumberCreate(0, 9, &v); }

struct service {
	void *properties;
	volatile int opened;
};

static void cb_notification(void *target, void *refcon, void *service, uint32_t type, void *property)
{
	(void)target; (void)refcon; (void)service; (void)type; (void)property;
}

static void *opened_key, *mode_key;

/*
 * What the window server last asked of the touch screen ("TouchDetectionMode"): 0xfe while the display
 * is off and a tap is to wake it -- Apple's multitouch controller does that on its own. Here the tap is
 * turned into a press of the side button (inject.c does the same for iOS 16).
 */
#define TOUCH_MODE_WAKE 0xfe
static volatile int touch_mode;
/* 16G102's backboardd never sends TouchDetectionMode: whether the display is off comes from bb12.c instead */
extern volatile int redwood_display_off;

static int cb_set_property(void *target, void *refcon, void *service, void *key, void *value)
{
	(void)target; (void)service;
	if (key && value && CFEqual(key, opened_key) && value == (void *)true_value)
		((struct service *)refcon)->opened = 1;
	if (key && value && CFEqual(key, mode_key) && CFGetTypeID(value) == CFNumberGetTypeID()) {
		int mode = 0;
		CFNumberGetValue(value, 9, &mode);
		if (mode != touch_mode)
			tnum("redwood: input: touch detection mode ", mode);
		touch_mode = mode;
	}
	return 1;
}

static const void *cb_copy_property(void *target, void *refcon, void *service, void *key)
{
	(void)target; (void)service;
	const void *value = CFDictionaryGetValue(((struct service *)refcon)->properties, key);
	return value ? CFRetain(value) : 0;
}

static void *cb_copy_event(void *target, void *refcon, void *service, uint32_t type, void *matching, uint32_t options)
{
	(void)target; (void)refcon; (void)service; (void)type; (void)matching; (void)options;
	return 0;
}

static int cb_set_output_event(void *target, void *refcon, void *service, void *event)
{
	(void)target; (void)refcon; (void)service; (void)event;
	return 0;
}

static const void *callbacks[5] = { (void *)cb_notification, (void *)cb_set_property, (void *)cb_copy_property,
	                            (void *)cb_copy_event, (void *)cb_set_output_event };

static void *make_service(void *client, struct service *made, const char *product, int page_v, int usage_v, int display)
{
	void *props = CFDictionaryCreateMutable(0, 0, key_callbacks, value_callbacks);
	void *pair = CFDictionaryCreateMutable(0, 0, key_callbacks, value_callbacks);
	void *page = number(page_v), *usage = number(usage_v), *zero = number(0), *most = number(1000);

	CFDictionarySetValue(pair, str("DeviceUsagePage"), page);
	CFDictionarySetValue(pair, str("DeviceUsage"), usage);
	const void *pairs_v[1] = { pair };
	CFDictionarySetValue(props, str("PrimaryUsagePage"), page);
	CFDictionarySetValue(props, str("PrimaryUsage"), usage);
	CFDictionarySetValue(props, str("DeviceUsagePage"), page);
	CFDictionarySetValue(props, str("DeviceUsage"), usage);
	CFDictionarySetValue(props, str("DeviceUsagePairs"), CFArrayCreate(0, pairs_v, 1, array_callbacks));
	CFDictionarySetValue(props, str("Built-In"), true_value);
	CFDictionarySetValue(props, str("Transport"), str("SPI"));
	CFDictionarySetValue(props, str("Manufacturer"), str("redwood"));
	CFDictionarySetValue(props, str("Product"), str(product));
	CFDictionarySetValue(props, str("VendorID"), zero);
	CFDictionarySetValue(props, str("ProductID"), zero);
	if (display) {
		CFDictionarySetValue(props, str("DisplayIntegrated"), true_value);
		CFDictionarySetValue(props, str("AccurateMaxDigitizerPressureValue"), most);
		CFDictionarySetValue(props, str("MaxDigitizerPressureValue"), most);
	}
	made->properties = props;

	/*
	 * Made once and kept. The iOS 16 code makes it again until the event server says it opened it
	 * ("DeviceOpenedByEventSystem"); 16G102's server does not say that, and a digitizer taken away
	 * again kills backboardd ("lost main display digitizer -- not really prepared for that yet").
	 */
	return IOHIDVirtualServiceClientCreate(client, props, callbacks, 0, made);
}

/* the hardware buttons (/dev/redwood-touch types 4/5, `finger` = which): consumer-page key events */
static void send_button(void *buttons, uint64_t time, unsigned which, int down)
{
	uint32_t usage = which == 1 ? 0x30 /* power: the side button */ : which == 4 ? 0x40 /* menu */ :
	    which == 2 ? 0xe9 /* volume up */ : which == 3 ? 0xea /* volume down */ : 0;
	if (!usage)
		return;
	void *event = IOHIDEventCreateKeyboardEvent(0, time, 0x0c, usage, down, 0);
	IOHIDEventSetIntegerValue(event, FIELD_IS_BUILT_IN, 1);
	IOHIDVirtualServiceClientDispatchEvent(buttons, event);
	CFRelease(event);
}

static struct { int touching, edge; double x, y; uint32_t identity; } fingers[MAX_FINGERS];
static uint32_t next_identity = 2;

static void send_touch(void *screen, const struct redwood_touch *t)
{
	uint32_t change = t->type == 2 ? DIGITIZER_POSITION : DIGITIZER_RANGE | DIGITIZER_TOUCH;
	unsigned f = t->finger;
	int any = 0;

	if (f >= MAX_FINGERS || (t->type != 1 && !fingers[f].touching))
		return;
	fingers[f].touching = t->type != 3;
	fingers[f].x = t->x / 65535.0;
	fingers[f].y = t->y / 65535.0;
	if (t->type == 1) {
		fingers[f].identity = next_identity++;
		if (next_identity > 0xfff0)
			next_identity = 2;
		fingers[f].edge = fingers[f].x < EDGE_SIDE || fingers[f].x > 1 - EDGE_SIDE || fingers[f].y < EDGE_TOP ||
		    fingers[f].y > 1 - EDGE_BOTTOM;
	}
	for (unsigned i = 0; i < MAX_FINGERS; i++)
		any |= fingers[i].touching;

	void *hand = IOHIDEventCreateDigitizerEvent(0, t->time, DIGITIZER_HAND, 0, 0, change & ~DIGITIZER_RANGE, 0,
	    fingers[f].x, fingers[f].y, 0, 0, 0, 0, any, any, 0);
	IOHIDEventSetIntegerValue(hand, FIELD_DISPLAY_INTEGRATED, 1);
	IOHIDEventSetIntegerValue(hand, FIELD_IS_BUILT_IN, 1);
	for (unsigned i = 0; i < MAX_FINGERS; i++) {
		if (!fingers[i].touching && i != f)
			continue;
		void *finger = IOHIDEventCreateDigitizerFingerEvent(0, t->time, i + 1, fingers[i].identity,
		    (i == f ? change : 0) | (fingers[i].edge ? DIGITIZER_FROM_EDGE_TIP : 0), fingers[i].x, fingers[i].y, 0,
		    0.0, 0, fingers[i].touching, fingers[i].touching, 0);
		IOHIDEventSetIntegerValue(finger, FIELD_DISPLAY_INTEGRATED, 1);
		IOHIDEventAppendEvent(hand, finger, 0);
		CFRelease(finger);
	}
	IOHIDVirtualServiceClientDispatchEvent(screen, hand);
	CFRelease(hand);
}

static void *input_thread(void *unused)
{
	(void)unused;
	int device = open("/dev/redwood-touch", 0);
	if (device < 0) {
		tsay("redwood: input: /dev/redwood-touch cannot be opened\n");
		return 0;
	}
	sleep(3);       /* let backboardd get as far as starting its event server */
	opened_key = str("DeviceOpenedByEventSystem");  /* not in the initializer: CoreFoundation is not ready then */
	mode_key = str("TouchDetectionMode");
	tsay("redwood: input: starting\n");
	void *screen = 0, *buttons = 0, *client = 0;
	static struct service screen_made, buttons_made;
	static const int types[] = { 4, 3 };
	for (unsigned i = 0; !screen && i < 2; i++) {
		client = IOHIDEventSystemClientCreateWithType(0, types[i], 0);
		if (!client) {
			tnum("redwood: input: no HID client of type ", types[i]);
			continue;
		}
		IOHIDEventSystemClientScheduleWithDispatchQueue(client, dispatch_queue_create("redwood.input", 0));
		screen = make_service(client, &screen_made, "Redwood touch screen", 0x0d, 0x04, 1);
		if (!screen)
			tnum("redwood: input: no service from a HID client of type ", types[i]);
	}
	if (!screen)
		return 0;
	tsay("redwood: input: touch screen service made and opened\n");
	buttons = make_service(client, &buttons_made, "Redwood buttons", 0x0c, 0x01, 0);
	tsay(buttons ? "redwood: input: buttons service made\n" : "redwood: input: NO buttons service\n");

	struct redwood_touch t;
	unsigned count = 0, waking = 0;         /* waking: the fingers whose touch went into waking the display */
	while (read(device, &t, sizeof(t)) == (ssize_t)sizeof(t)) {
		if (count++ < 4)
			tnum("redwood: input: sample type ", t.type);
		if (t.type == 4 || t.type == 5) {
			if (buttons)
				send_button(buttons, t.time, t.finger, t.type == 4);
		} else if (t.type == 1 && ((touch_mode & 0xff) == TOUCH_MODE_WAKE || redwood_display_off) && buttons) {
			/* the display is off and a tap is to wake it: a press of the side button, and the rest of
			 * this touch is kept to ourselves */
			send_button(buttons, t.time, 1, 1);
			send_button(buttons, t.time, 1, 0);
			waking |= 1u << (t.finger & 31);
			tsay("redwood: input: a tap wakes the display\n");
		} else if (waking & (1u << (t.finger & 31))) {
			if (t.type == 3)
				waking &= ~(1u << (t.finger & 31));
		} else if (t.type <= 3) {
			send_touch(screen, &t);
		}
	}
	tsay("redwood: input: /dev/redwood-touch: read failed\n");
	return 0;
}

#define LOAD(name) (*(void **)&name = dlsym(RTLD_DEFAULT, #name))

void touch12_start(void)
{
	int ok = 1;
	ok &= LOAD(CFDictionaryCreateMutable) != 0; ok &= LOAD(CFDictionarySetValue) != 0;
	ok &= LOAD(CFDictionaryGetValue) != 0; ok &= LOAD(CFNumberCreate) != 0; ok &= LOAD(CFArrayCreate) != 0;
	ok &= LOAD(CFStringCreateWithCString) != 0; ok &= LOAD(CFEqual) != 0; ok &= LOAD(CFRetain) != 0;
	ok &= LOAD(CFRelease) != 0; ok &= LOAD(IOHIDEventSystemClientCreateWithType) != 0;
	ok &= LOAD(IOHIDEventSystemClientScheduleWithDispatchQueue) != 0; ok &= LOAD(IOHIDVirtualServiceClientCreate) != 0;
	ok &= LOAD(IOHIDVirtualServiceClientDispatchEvent) != 0; ok &= LOAD(IOHIDVirtualServiceClientRemove) != 0;
	ok &= LOAD(IOHIDEventCreateDigitizerEvent) != 0; ok &= LOAD(IOHIDEventCreateDigitizerFingerEvent) != 0;
	ok &= LOAD(IOHIDEventAppendEvent) != 0; ok &= LOAD(IOHIDEventSetIntegerValue) != 0;
	ok &= LOAD(dispatch_queue_create) != 0; ok &= LOAD(pthread_create) != 0; ok &= LOAD(open) != 0;
	ok &= LOAD(read) != 0; ok &= LOAD(sleep) != 0; ok &= LOAD(usleep) != 0;
	ok &= LOAD(IOHIDEventCreateKeyboardEvent) != 0; ok &= LOAD(CFNumberGetValue) != 0;
	ok &= LOAD(CFGetTypeID) != 0; ok &= LOAD(CFNumberGetTypeID) != 0;
	key_callbacks = dlsym(RTLD_DEFAULT, "kCFTypeDictionaryKeyCallBacks");
	value_callbacks = dlsym(RTLD_DEFAULT, "kCFTypeDictionaryValueCallBacks");
	array_callbacks = dlsym(RTLD_DEFAULT, "kCFTypeArrayCallBacks");
	const void **t = dlsym(RTLD_DEFAULT, "kCFBooleanTrue");
	if (!ok || !key_callbacks || !value_callbacks || !array_callbacks || !t) {
		tsay("redwood: input: symbols missing, no touch screen\n");
		return;
	}
	true_value = *t;
	char thread[64];
	pthread_create(thread, 0, input_thread, 0);
}
