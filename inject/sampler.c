/*
 * libredwood-sampler.dylib: a stall finder for any app (inject.conf names the process).
 * A thread looks at the main thread every 50 ms (pc, lr and the frame-pointer chain, inside the main
 * thread's stack only). When the same stack has been seen for 300 ms it is written down once:
 *   redwood: stall <name> <ms>  /  redwood: stall pc|lr|ret 0x...
 * and "redwood: sampler mach_msg 0x..." gives the shared cache slide (against findsym.py's _mach_msg).
 * Built without an SDK, like the others.
 */
typedef unsigned long size_t;
typedef long ssize_t;
extern ssize_t write(int, const void *, size_t);
extern void *dlsym(void *, const char *);
#define RTLD_DEFAULT ((void *)-2)

static void hex(const char *label, unsigned long v)
{
	char b[80];
	int n = 0;
	while (label[n] && n < 60) { b[n] = label[n]; n++; }
	for (int i = 60; i >= 0; i -= 4) b[n++] = "0123456789abcdef"[(v >> i) & 15];
	b[n++] = '\n';
	write(2, b, n);
}

static void num(const char *label, long v)
{
	char b[96];
	int n = 0;
	while (label[n] && n < 70) { b[n] = label[n]; n++; }
	char d[24];
	int k = 0;
	do { d[k++] = '0' + v % 10; v /= 10; } while (v);
	while (k) b[n++] = d[--k];
	b[n++] = '\n';
	write(2, b, n);
}

#define DEPTH 28

static void *sampler(void *unused)
{
	(void)unused;
	int (*Usleep)(unsigned) = dlsym(RTLD_DEFAULT, "usleep");
	void *(*MainThread)(void) = dlsym(RTLD_DEFAULT, "pthread_main_thread_np");
	unsigned (*MachThread)(void *) = dlsym(RTLD_DEFAULT, "pthread_mach_thread_np");
	void *(*StackAddr)(void *) = dlsym(RTLD_DEFAULT, "pthread_get_stackaddr_np");
	size_t (*StackSize)(void *) = dlsym(RTLD_DEFAULT, "pthread_get_stacksize_np");
	int (*GetState)(unsigned, int, void *, unsigned *) = dlsym(RTLD_DEFAULT, "thread_get_state");
	if (!Usleep || !MainThread || !MachThread || !StackAddr || !StackSize || !GetState)
		return 0;
	hex("redwood: sampler mach_msg 0x", (unsigned long)dlsym(RTLD_DEFAULT, "mach_msg"));
	void *main = MainThread();
	unsigned th = MachThread(main);
	unsigned long top = (unsigned long)StackAddr(main), bottom = top - StackSize(main);
	unsigned long prev[DEPTH + 2], cur[DEPTH + 2];
	int prevn = 0, same = 0, told = 0, printed = 0;
	for (;;) {
		Usleep(50000);
		unsigned long st[34];
		unsigned cnt = 68;
		if (GetState(th, 6 /* ARM_THREAD_STATE64 */, st, &cnt))
			continue;
		int n = 0;
		cur[n++] = st[32];                       /* pc */
		cur[n++] = st[30];                       /* lr */
		unsigned long fp = st[29];
		for (int i = 0; i < DEPTH && fp >= bottom && fp + 16 <= top && !(fp & 7); i++) {
			unsigned long ret = ((unsigned long *)fp)[1];
			if (!ret)
				break;
			cur[n++] = ret;
			unsigned long next = ((unsigned long *)fp)[0];
			if (next <= fp)
				break;
			fp = next;
		}
		int eq = n == prevn;
		for (int i = 0; eq && i < n; i++)
			eq = cur[i] == prev[i];
		if (eq) {
			same++;
			if (same == 6 && !told && printed < 40) {   /* 300 ms on one stack */
				told = 1;
				printed++;
				write(2, "redwood: stall (main thread, 300 ms on one stack)\n", 50);
				hex("redwood: stall pc 0x", cur[0]);
				hex("redwood: stall lr 0x", cur[1]);
				for (int i = 2; i < n; i++)
					hex("redwood: stall ret 0x", cur[i]);
			}
			if (same == 40 && told == 1) {
				told = 2;
				num("redwood: stall still there after ms ", 2000);
			}
		} else {
			if (told && same >= 6)
				num("redwood: stall ended after ms ", (same + 1) * 50);
			same = 0;
			told = 0;
			for (int i = 0; i < n; i++)
				prev[i] = cur[i];
			prevn = n;
		}
	}
	return 0;
}

__attribute__((constructor)) static void start(void)
{
	int (*Thread)(void *, void *, void *(*)(void *), void *) = dlsym(RTLD_DEFAULT, "pthread_create");
	static char th[64];
	if (Thread)
		Thread(th, 0, sampler, 0);
	write(2, "redwood: sampler started\n", 25);
}
