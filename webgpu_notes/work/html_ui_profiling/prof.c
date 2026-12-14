/**************************************************************************/
/*  prof.c                                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

// LD_PRELOAD sampler + live-allocation tracker, driven by setenv("PROF_MARK", ...) from the profiled program.
//   cpu:<label>   start sampling the calling thread (wall clock, PROF_US microseconds, default 100) into <label>
//   cpu:off       stop
//   mem:on        start tracking allocations
//   mem:dump:<label>  write live allocations made since mem:on to $PROF_OUT.mem.<label>, then stop tracking
// Samples are written at exit to $PROF_OUT.cpu.<label> as lines of hex offsets into the main executable (leaf first).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <link.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

extern void *__libc_malloc(size_t);
extern void *__libc_calloc(size_t, size_t);
extern void *__libc_realloc(void *, size_t);
extern void __libc_free(void *);
extern void *__libc_memalign(size_t, size_t);

#define DEPTH 56
#define MAXLABELS 32
static char labels[MAXLABELS][64];
static int nlabels = 0;
static volatile int cur_label = -1;
static uintptr_t *sbuf; // [label, n, frames...]
static volatile size_t spos = 0;
static size_t scap = (size_t)1 << 28; // words
static timer_t timer;
static int timer_made = 0;
static uintptr_t base = 0;
static uintptr_t exe_end = 0;
static const char *out_prefix = NULL;
static volatile int in_hook = 0; // main thread only: no TLS (driver threads may have none)

static int phdr_cb(struct dl_phdr_info *info, size_t size, void *data) {
	if (base == 0) {
		base = info->dlpi_addr;
		for (int i = 0; i < info->dlpi_phnum; i++) {
			if (info->dlpi_phdr[i].p_type == PT_LOAD) {
				uintptr_t e = base + info->dlpi_phdr[i].p_vaddr + info->dlpi_phdr[i].p_memsz;
				if (e > exe_end) {
					exe_end = e;
				}
			}
		}
	}
	return 1;
}

static void handler(int sig) {
	int l = cur_label;
	if (l < 0 || spos + DEPTH + 2 >= scap) {
		return;
	}
	int saved = in_hook;
	in_hook = 1;
	void *fr[DEPTH];
	int n = backtrace(fr, DEPTH);
	size_t p = spos;
	sbuf[p++] = (uintptr_t)l;
	sbuf[p++] = (uintptr_t)n;
	for (int i = 0; i < n; i++) {
		sbuf[p++] = (uintptr_t)fr[i];
	}
	spos = p;
	in_hook = saved;
}

// ---- memory
#define MDEPTH 16
typedef struct {
	void *ptr;
	size_t size;
	void *fr[MDEPTH];
	int n;
} Ent;
#define TABLE_BITS 20
#define TABLE_SIZE (1u << TABLE_BITS)
static Ent *table;
static volatile int mem_on = 0;
static volatile long mem_tid = 0;
static inline int on_main(void) {
	return syscall(SYS_gettid) == mem_tid;
}
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static uint64_t total_allocs = 0, total_bytes = 0;

static inline uint32_t hptr(void *p) {
	uint64_t x = (uint64_t)p;
	x ^= x >> 33;
	x *= 0xff51afd7ed558ccdULL;
	x ^= x >> 33;
	return (uint32_t)x & (TABLE_SIZE - 1);
}

static void track(void *p, size_t size, void *caller) {
	if (!p || !mem_on || !on_main() || in_hook) {
		return;
	}
	in_hook = 1;
	void *fr[MDEPTH + 2];
	int n;
	if ((uintptr_t)caller >= base && (uintptr_t)caller < exe_end) {
		n = backtrace(fr, MDEPTH + 2);
	} else {
		fr[2] = caller;
		n = 3;
	}
	pthread_mutex_lock(&mtx);
	uint32_t h = hptr(p);
	for (uint32_t k = 0; k < TABLE_SIZE; k++) {
		Ent *e = &table[(h + k) & (TABLE_SIZE - 1)];
		if (e->ptr == NULL || e->ptr == (void *)1 || e->ptr == p) {
			e->ptr = p;
			e->size = size;
			e->n = n > 2 ? n - 2 : 0;
			for (int i = 0; i < e->n; i++) {
				e->fr[i] = fr[i + 2];
			}
			break;
		}
	}
	total_allocs++;
	total_bytes += size;
	pthread_mutex_unlock(&mtx);
	in_hook = 0;
}

static void untrack(void *p) {
	if (!p || !mem_on || !on_main() || in_hook) {
		return;
	}
	in_hook = 1;
	pthread_mutex_lock(&mtx);
	uint32_t h = hptr(p);
	for (uint32_t k = 0; k < TABLE_SIZE; k++) {
		Ent *e = &table[(h + k) & (TABLE_SIZE - 1)];
		if (e->ptr == NULL) {
			break;
		}
		if (e->ptr == p) {
			e->ptr = (void *)1;
			break;
		}
	}
	pthread_mutex_unlock(&mtx);
	in_hook = 0;
}

void *malloc(size_t s) {
	void *p = __libc_malloc(s);
	track(p, s, __builtin_return_address(0));
	return p;
}
void *calloc(size_t a, size_t b) {
	void *p = __libc_calloc(a, b);
	track(p, a * b, __builtin_return_address(0));
	return p;
}
void *realloc(void *o, size_t s) {
	untrack(o);
	void *p = __libc_realloc(o, s);
	track(p, s, __builtin_return_address(0));
	return p;
}
void free(void *p) {
	untrack(p);
	__libc_free(p);
}
void *memalign(size_t a, size_t s) {
	void *p = __libc_memalign(a, s);
	track(p, s, __builtin_return_address(0));
	return p;
}
void *aligned_alloc(size_t a, size_t s) {
	void *p = __libc_memalign(a, s);
	track(p, s, __builtin_return_address(0));
	return p;
}
int posix_memalign(void **r, size_t a, size_t s) {
	void *p = __libc_memalign(a, s);
	if (!p) {
		return 12;
	}
	*r = p;
	track(p, s, __builtin_return_address(0));
	return 0;
}

static void mem_dump(const char *label) {
	char path[512];
	snprintf(path, sizeof(path), "%s.mem.%s", out_prefix, label);
	in_hook = 1;
	pthread_mutex_lock(&mtx);
	FILE *f = fopen(path, "w");
	fprintf(f, "# total_allocs %llu total_bytes %llu\n", (unsigned long long)total_allocs, (unsigned long long)total_bytes);
	for (uint32_t k = 0; k < TABLE_SIZE; k++) {
		Ent *e = &table[k];
		if (e->ptr == NULL || e->ptr == (void *)1) {
			continue;
		}
		fprintf(f, "%zu", e->size);
		for (int i = 0; i < e->n; i++) {
			fprintf(f, " %lx", (unsigned long)((uintptr_t)e->fr[i] - base));
		}
		fprintf(f, "\n");
	}
	fclose(f);
	pthread_mutex_unlock(&mtx);
	in_hook = 0;
}

static void fini(void);
static int (*real_setenv)(const char *, const char *, int) = NULL;

int setenv(const char *name, const char *value, int ow) {
	if (!real_setenv) {
		real_setenv = dlsym(RTLD_NEXT, "setenv");
	}
	if (out_prefix && name && value && strcmp(name, "PROF_MARK") == 0) {
		if (strncmp(value, "cpu:", 4) == 0) {
			const char *l = value + 4;
			if (strcmp(l, "off") == 0) {
				cur_label = -1;
			} else if (strcmp(l, "flush") == 0) {
				fini();
			} else {
				int id = -1;
				for (int i = 0; i < nlabels; i++) {
					if (strcmp(labels[i], l) == 0) {
						id = i;
					}
				}
				if (id < 0 && nlabels < MAXLABELS) {
					id = nlabels++;
					strncpy(labels[id], l, 63);
				}
				if (!timer_made) {
					struct sigaction sa;
					memset(&sa, 0, sizeof(sa));
					sa.sa_handler = handler;
					sa.sa_flags = SA_RESTART;
					sigaction(SIGPROF, &sa, NULL);
					struct sigevent sev;
					memset(&sev, 0, sizeof(sev));
					sev.sigev_notify = SIGEV_THREAD_ID;
					sev.sigev_signo = SIGPROF;
					sev._sigev_un._tid = syscall(SYS_gettid);
					const char *clk = getenv("PROF_CLOCK");
					clockid_t c = (clk && strcmp(clk, "cpu") == 0) ? CLOCK_THREAD_CPUTIME_ID : CLOCK_MONOTONIC;
					timer_create(c, &sev, &timer);
					const char *us = getenv("PROF_US");
					long iv = us ? atol(us) : 100;
					struct itimerspec its;
					its.it_interval.tv_sec = 0;
					its.it_interval.tv_nsec = iv * 1000;
					its.it_value = its.it_interval;
					timer_settime(timer, 0, &its, NULL);
					timer_made = 1;
				}
				cur_label = id;
			}
		} else if (strcmp(value, "mem:on") == 0) {
			pthread_mutex_lock(&mtx);
			memset(table, 0, sizeof(Ent) * TABLE_SIZE);
			total_allocs = total_bytes = 0;
			pthread_mutex_unlock(&mtx);
			mem_tid = syscall(SYS_gettid);
			mem_on = 1;
		} else if (strncmp(value, "mem:dump:", 9) == 0) {
			mem_on = 0;
			mem_dump(value + 9);
		}
		return 0;
	}
	return real_setenv(name, value, ow);
}

__attribute__((constructor)) static void init(void) {
	out_prefix = getenv("PROF_OUT");
	if (!out_prefix) {
		return;
	}
	dl_iterate_phdr(phdr_cb, NULL);
	sbuf = mmap(NULL, scap * sizeof(uintptr_t), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	table = mmap(NULL, sizeof(Ent) * TABLE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	void *warm[4];
	backtrace(warm, 4);
}

static int flushed = 0;
__attribute__((destructor)) static void fini(void) {
	if (!out_prefix || !sbuf || flushed) {
		return;
	}
	flushed = 1;
	cur_label = -1;
	FILE *fs[MAXLABELS];
	for (int i = 0; i < nlabels; i++) {
		char path[512];
		snprintf(path, sizeof(path), "%s.cpu.%s", out_prefix, labels[i]);
		fs[i] = fopen(path, "w");
	}
	size_t p = 0;
	while (p < spos) {
		int l = (int)sbuf[p++];
		int n = (int)sbuf[p++];
		for (int i = 2; i < n; i++) { // skip the handler and the trampoline
			fprintf(fs[l], "%lx ", (unsigned long)(sbuf[p + i] - base));
		}
		fprintf(fs[l], "\n");
		p += n;
	}
	for (int i = 0; i < nlabels; i++) {
		fclose(fs[i]);
	}
}
