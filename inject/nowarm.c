/*
 * libredwood-nowarm.dylib (iOS 12, inside mediaserverd through /etc/inject.conf):
 * +[BWCoreImageFilterRenderer prewarm] (Celestial) makes a CIContext at mediaserverd's start; on this
 * phone there is no EAGL context to give it (HDR.videoprocessor: "couldn't create the eagl context"),
 * and CoreImage then reads through a null pointer (+[CIContext internalContextWithEAGLContext:options:])
 * and mediaserverd dies, over and over, while SpringBoard waits for it. The camera's filters need no
 * prewarming on a phone whose camera iOS cannot use: the method is made to do nothing.
 * Built without an SDK: the few functions it needs are declared here and named in the .tbd files.
 */
typedef struct objc_class *Class;
typedef struct objc_selector *SEL;
typedef struct objc_method *Method;
typedef void (*IMP)(void);
typedef unsigned long size_t;
typedef long ssize_t;

extern Class objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Method class_getClassMethod(Class, SEL);
extern IMP method_setImplementation(Method, IMP);
extern ssize_t write(int, const void *, size_t);
extern void *dlopen(const char *, int);

static void say(const char *s)
{
	size_t n = 0;
	while (s[n])
		n++;
	write(2, s, n);
}

static void no_prewarm(void *self, SEL cmd)
{
	(void)self; (void)cmd;
	say("redwood: mediaserverd: +[BWCoreImageFilterRenderer prewarm] skipped (no EAGL here)\n");
}

__attribute__((constructor)) static void init(void)
{
	/* Celestial is in mediaserverd from the start; open it all the same, to be sure of the class */
	dlopen("/System/Library/PrivateFrameworks/Celestial.framework/Celestial", 1);
	Class c = objc_getClass("BWCoreImageFilterRenderer");
	Method m = c ? class_getClassMethod(c, sel_registerName("prewarm")) : 0;
	if (m) {
		method_setImplementation(m, (IMP)no_prewarm);
		say("redwood: mediaserverd: +[BWCoreImageFilterRenderer prewarm] replaced\n");
	} else {
		say("redwood: mediaserverd: no +[BWCoreImageFilterRenderer prewarm] to replace\n");
	}
}
