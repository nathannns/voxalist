// Ported from Threadline/Source/RealtimeAllocationSpy.c.
// Counts heap calls (the malloc family and free) made on a thread while that
// thread is armed, and keeps the first distinct call stacks. Built as a dylib
// and linked into VoxalistValidation: dyld applies this image's
// interpose table to the whole process, so every allocation is seen, not just
// operator new. macOS only. Not part of the plugin.
#include <execinfo.h>
#include <malloc/malloc.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define INTERPOSE(replacement, original) \
    __attribute__ ((used)) static const struct { const void* r; const void* o; } interpose_##original \
        __attribute__ ((section ("__DATA,__interpose"))) = { (const void*) &replacement, (const void*) &original };

enum { maxSites = 32, maxDepth = 24 };
// The armed thread by id, not in __thread flags: a dylib's thread-locals are
// allocated lazily by dyld through malloc -- this malloc, which read them
// again -- and recursed until the stack overflowed (macOS 14).
static pthread_t armedThread;
static volatile int armed = 0;
static int inside = 0;  // only the armed thread touches it
static long calls = 0; // only the armed thread writes it
static int siteCount = 0, siteDepth[maxSites];
static long siteHits[maxSites];
static void* siteFrames[maxSites][maxDepth];

void allocationSpyArm (int on) { armedThread = pthread_self(); armed = on; }
long allocationSpyCalls (void) { return calls; }
void allocationSpyReset (void) { calls = 0; siteCount = 0; }
int allocationSpySiteCount (void) { return siteCount; }
long allocationSpySiteHits (int site) { return siteHits[site]; }
char** allocationSpySiteSymbols (int site, int* depth)
{
    *depth = siteDepth[site];
    return backtrace_symbols (siteFrames[site], siteDepth[site]);
}

static void note (void)
{
    if (! armed || inside || ! pthread_equal (pthread_self(), armedThread))
        return;
    inside = 1;
    ++calls;
    void* frames[maxDepth];
    const int depth = backtrace (frames, maxDepth);
    int site = 0;
    while (site < siteCount && ! (siteDepth[site] == depth
                                  && memcmp (siteFrames[site], frames, sizeof (void*) * (size_t) depth) == 0))
        ++site;
    if (site < siteCount)
        ++siteHits[site];
    else if (siteCount < maxSites)
    {
        memcpy (siteFrames[siteCount], frames, sizeof frames);
        siteDepth[siteCount] = depth;
        siteHits[siteCount++] = 1;
    }
    inside = 0;
}

static void* spyMalloc (size_t n) { note(); return malloc (n); }
static void* spyCalloc (size_t count, size_t n) { note(); return calloc (count, n); }
static void* spyRealloc (void* p, size_t n) { note(); return realloc (p, n); }
static void* spyValloc (size_t n) { note(); return valloc (n); }
static void* spyAlignedAlloc (size_t alignment, size_t n) { note(); return aligned_alloc (alignment, n); }
static int spyPosixMemalign (void** p, size_t alignment, size_t n) { note(); return posix_memalign (p, alignment, n); }
static void spyFree (void* p) { if (p != NULL) note(); free (p); }
static void* spyZoneMalloc (malloc_zone_t* z, size_t n) { note(); return malloc_zone_malloc (z, n); }
static void* spyZoneCalloc (malloc_zone_t* z, size_t count, size_t n) { note(); return malloc_zone_calloc (z, count, n); }
static void* spyZoneRealloc (malloc_zone_t* z, void* p, size_t n) { note(); return malloc_zone_realloc (z, p, n); }
static void* spyZoneMemalign (malloc_zone_t* z, size_t alignment, size_t n) { note(); return malloc_zone_memalign (z, alignment, n); }
static void spyZoneFree (malloc_zone_t* z, void* p) { if (p != NULL) note(); malloc_zone_free (z, p); }

INTERPOSE (spyMalloc, malloc)
INTERPOSE (spyCalloc, calloc)
INTERPOSE (spyRealloc, realloc)
INTERPOSE (spyValloc, valloc)
INTERPOSE (spyAlignedAlloc, aligned_alloc)
INTERPOSE (spyPosixMemalign, posix_memalign)
INTERPOSE (spyFree, free)
INTERPOSE (spyZoneMalloc, malloc_zone_malloc)
INTERPOSE (spyZoneCalloc, malloc_zone_calloc)
INTERPOSE (spyZoneRealloc, malloc_zone_realloc)
INTERPOSE (spyZoneMemalign, malloc_zone_memalign)
INTERPOSE (spyZoneFree, malloc_zone_free)
