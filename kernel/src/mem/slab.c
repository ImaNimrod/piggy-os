#include <mem/paging.h>
#include <mem/pmm.h>
#include <mem/slab.h>
#include <utils/log.h>
#include <utils/macros.h>
#include <utils/spinlock.h>
#include <utils/string.h>

#define BIG_ALLOC_HEADER_MAGIC 0xfafeceedabcdeffe

#define CACHE_NAME_MAX_LEN  32
#define OBJECTS_PER_SLAB    256

static_assert((OBJECTS_PER_SLAB % 64) == 0, "OBJECTS_PER_SLAB must be divisible by 64 bits");

struct slab {
    size_t available_objects;
    size_t total_objects;

    uint32_t next_free_word;
    uint64_t bitmap[OBJECTS_PER_SLAB / 64];
    void* buffer;

    struct slab* prev;
    struct slab* next;
    struct slab_cache* cache;
};

struct slab_cache {
    char name[CACHE_NAME_MAX_LEN];
    size_t object_size;
    size_t pages_per_slab;

    struct slab* empty_slabs;
    struct slab* partial_slabs;
    struct slab* full_slabs;

    spinlock_t lock;
};

struct big_alloc_header {
    uint64_t magic;
    size_t page_count;
    size_t size;
};

static struct slab_cache cache_cache;
static struct slab_cache* kmalloc_caches[12];

static struct slab* alloc_slab(struct slab_cache* cache) {
    struct slab* new_slab = (struct slab*) (pmm_alloc_zero(cache->pages_per_slab) + HIGH_VMA);

    new_slab->available_objects = OBJECTS_PER_SLAB;
    new_slab->total_objects = OBJECTS_PER_SLAB;

    new_slab->buffer = (void*) ALIGN_UP((uintptr_t)new_slab + sizeof(struct slab), 16);
    new_slab->cache = cache;

    if (cache->empty_slabs) {
        cache->empty_slabs->prev = new_slab;
    }

    new_slab->prev = NULL;
    new_slab->next = cache->empty_slabs;
    cache->empty_slabs = new_slab;

    return new_slab;
}

static bool move_slab(struct slab** dest_head, struct slab** src_head, struct slab* s) {
    if (!s || !*src_head) {
        return false; 
    }

    if (s->prev) {
        s->prev->next = s->next;
    } else {
        *src_head = s->next;
    }

    if (s->next) {
        s->next->prev = s->prev;
    }

    s->prev = NULL;
    s->next = *dest_head;

    if (*dest_head) {
        (*dest_head)->prev = s;
    }

    *dest_head = s;

    return true;
}

static bool slab_free_object(struct slab* slab, void* object) {
    if (!slab) {
        return false;
    }

    spinlock_acquire(&slab->cache->lock);

    bool ret = false;

    struct slab* root = slab;

    while (slab) {
        uintptr_t start = (uintptr_t)slab->buffer;
        uintptr_t end = start + slab->cache->object_size * slab->total_objects;

        if ((uintptr_t)object >= start && (uintptr_t)object < end) {
            size_t offset = (uintptr_t)object - start;
            if (offset % slab->cache->object_size != 0) {
                break;
            }

            size_t index = offset / slab->cache->object_size;

            size_t word = index >> 6;
            uint64_t mask = 1ULL << (index & 63);

            if (slab->bitmap[word] & mask) {
                size_t old_available = slab->available_objects;

                slab->bitmap[word] &= ~mask;
                slab->available_objects++;

                if (old_available == 0) {
                    move_slab(&slab->cache->partial_slabs, &slab->cache->full_slabs, slab);
                } else if (slab->available_objects == slab->total_objects) {
                    move_slab(&slab->cache->empty_slabs, &slab->cache->partial_slabs, slab);
                }

                ret = true;
            }

            break;
        }

        slab = slab->next;
    }

    spinlock_release(&root->cache->lock);
    return ret;
}

struct slab_cache* slab_cache_create(const char* name, size_t object_size) {
    struct slab_cache* new_cache = slab_cache_alloc(&cache_cache);
    if (unlikely(!new_cache)) {
        return NULL;
    }

    if (object_size == 0 || object_size > SIZE_MAX - 15) {
        slab_cache_free(&cache_cache, new_cache);
        return NULL;
    }
    object_size = ALIGN_UP(object_size, 16);

    strncpy(new_cache->name, name, CACHE_NAME_MAX_LEN - 1);
    new_cache->name[CACHE_NAME_MAX_LEN - 1] = '\0';

    new_cache->object_size = object_size;
    new_cache->object_size = object_size;
    new_cache->pages_per_slab = DIV_CEIL(object_size * OBJECTS_PER_SLAB + sizeof(struct slab) + OBJECTS_PER_SLAB, PAGE_SIZE_4KB);

    new_cache->empty_slabs = new_cache->partial_slabs = new_cache->full_slabs = NULL;

    spinlock_init(&new_cache->lock);

    return new_cache;
}

void slab_cache_destroy(struct slab_cache* cache) {
    spinlock_acquire(&cache->lock);

    struct slab* lists[] = {
        cache->empty_slabs,
        cache->partial_slabs,
        cache->full_slabs,
    };

    cache->empty_slabs = NULL;
    cache->partial_slabs = NULL;
    cache->full_slabs = NULL;

    for (size_t i = 0; i < SIZEOF_ARRAY(lists); i++) {
        struct slab* iter = lists[i];
        while (iter) {
            struct slab* next = iter->next;
            pmm_free((uintptr_t) iter - HIGH_VMA, cache->pages_per_slab);
            iter = next;
        }
    }

    spinlock_release(&cache->lock);
    slab_cache_free(&cache_cache, cache);
}

void* slab_cache_alloc(struct slab_cache* cache) {
    spinlock_acquire(&cache->lock);

    struct slab* slab = NULL;
    if (cache->partial_slabs) {
        slab = cache->partial_slabs;
    } else if (cache->empty_slabs) {
        slab = cache->empty_slabs;
    }

    if (!slab) {
        slab = alloc_slab(cache);
    }

    void* object = NULL;

    for (size_t n = 0; n < SIZEOF_ARRAY(slab->bitmap); n++) {
        size_t i = (slab->next_free_word + n) & 3;

        uint64_t free_bits = ~slab->bitmap[i];
        if (free_bits == 0) {
            continue;
        }

        size_t bit = __builtin_ctzll(free_bits);

        slab->bitmap[i] |= 1ULL << bit;
        slab->available_objects--;

        slab->next_free_word = i;

        object = (void*)((uintptr_t)slab->buffer + (i * 64 + bit) * slab->cache->object_size);
        break;
    }

    if (slab->available_objects == 0) {
        move_slab(&cache->full_slabs, &cache->partial_slabs, slab);
    } else if (slab->available_objects == (slab->total_objects - 1)) {
        move_slab(&cache->partial_slabs, &cache->empty_slabs, slab);
    }

    spinlock_release(&cache->lock);
    return object;
}

bool slab_cache_free(struct slab_cache* cache, void* object) {
    if (slab_free_object(cache->partial_slabs, object)) {
        return true;
    } else if (slab_free_object(cache->full_slabs, object)) {
        return true;
    }
    return false;
}

void slab_init(void) {
    strncpy(cache_cache.name, "struct slab_cache cache", CACHE_NAME_MAX_LEN - 1);
    cache_cache.object_size = ALIGN_UP(sizeof(struct slab_cache), 16);
    cache_cache.pages_per_slab = DIV_CEIL(cache_cache.object_size * OBJECTS_PER_SLAB + sizeof(struct slab) + OBJECTS_PER_SLAB, PAGE_SIZE_4KB);

    spinlock_init(&cache_cache.lock);

    kmalloc_caches[0] = slab_cache_create("kmalloc_16 cache", 16);
    kmalloc_caches[1] = slab_cache_create("kmalloc_24 cache", 24);
    kmalloc_caches[2] = slab_cache_create("kmalloc_32 cache", 32);
    kmalloc_caches[3] = slab_cache_create("kmalloc_48 cache", 48);
    kmalloc_caches[4] = slab_cache_create("kmalloc_64 cache", 64);
    kmalloc_caches[5] = slab_cache_create("kmalloc_92 cache", 92);
    kmalloc_caches[6] = slab_cache_create("kmalloc_128 cache", 128);
    kmalloc_caches[7] = slab_cache_create("kmalloc_256 cache", 256);
    kmalloc_caches[8] = slab_cache_create("kmalloc_384 cache", 384);
    kmalloc_caches[9] = slab_cache_create("kmalloc_512 cache", 512);
    kmalloc_caches[10] = slab_cache_create("kmalloc_768 cache", 768);
    kmalloc_caches[11] = slab_cache_create("kmalloc_1024 cache", 1024);

    klog("[slab] initialized kernel slab allocator\n");
}

void* kmalloc(size_t size) {
    if (unlikely(size == 0)) {
        return NULL;
    }

    for (size_t i = 0; i < SIZEOF_ARRAY(kmalloc_caches); i++) {
        if (kmalloc_caches[i]->object_size >= size) {
            return slab_cache_alloc(kmalloc_caches[i]);
        }
    }

    size_t page_count = DIV_CEIL(size, PAGE_SIZE_4KB);
    uintptr_t ret = pmm_alloc(page_count + 1) + HIGH_VMA;

    struct big_alloc_header* header = (struct big_alloc_header*) ret;
    header->magic = BIG_ALLOC_HEADER_MAGIC;
    header->page_count = page_count;
    header->size = size;

    return (void*) (ret + PAGE_SIZE_4KB);
}

void* kmallocz(size_t size) {
    void* ptr = kmalloc(size);
    if (likely(ptr)) {
        memset(ptr, 0, size);
    }
    return ptr;
}

void* krealloc(void* ptr, size_t size) {
    if (unlikely(size == 0)) {
        kfree(ptr);
        return NULL;
    }

    if (unlikely(!ptr)) {
        return kmalloc(size);
    }

    if (!((uintptr_t) ptr & 0xfff)) {
        struct big_alloc_header* header = (struct big_alloc_header*) ((uintptr_t) ptr - PAGE_SIZE_4KB);
        if (header->magic == BIG_ALLOC_HEADER_MAGIC) {
            if (DIV_CEIL(header->size, PAGE_SIZE_4KB) == DIV_CEIL(size, PAGE_SIZE_4KB)) {
                header->size = size;
                return ptr;
            }

            void* new_ptr = kmalloc(size);
            if (unlikely(!new_ptr)) {
                return NULL;
            }

            memcpy(new_ptr, ptr, MIN(size, header->size));

            kfree(ptr);
            return new_ptr;
        }
    }

    size_t old_size = 0;

    for (size_t i = 0; i < SIZEOF_ARRAY(kmalloc_caches); i++) {
        struct slab_cache* cache = kmalloc_caches[i];
        spinlock_acquire(&cache->lock);

        struct slab* lists[] = { cache->partial_slabs, cache->full_slabs };

        for (size_t j = 0; j < SIZEOF_ARRAY(lists) && old_size == 0; j++) {
            for (struct slab* iter = lists[j]; iter; iter = iter->next) {
                uintptr_t start = (uintptr_t)iter->buffer;
                uintptr_t address = (uintptr_t)ptr;
                size_t span = cache->object_size * iter->total_objects;
                if (address < start || address >= start + span) {
                    continue;
                }

                size_t offset = address - start;
                if (offset % cache->object_size != 0) {
                    continue;
                }

                size_t index = offset / cache->object_size;
                if (iter->bitmap[index >> 6] & (1ULL << (index & 63))) {
                    old_size = cache->object_size;
                }
                break;
            }
        }

        spinlock_release(&cache->lock);

        if (old_size != 0) {
            break;
        }
    }

    if (old_size == 0) {
        return NULL;
    }

    if (old_size >= size) {
        return ptr;
    }

    void* new_ptr = kmalloc(size);
    if (!new_ptr) {
        return NULL;
    }

    memcpy(new_ptr, ptr, old_size);
    kfree(ptr);
    return new_ptr;
}

void kfree(void* ptr) {
    if (unlikely(!ptr)) {
        return;
    }

    for (size_t i = 0; i < SIZEOF_ARRAY(kmalloc_caches); i++) {
        if (slab_cache_free(kmalloc_caches[i], ptr)) {
            return;
        }
    }

    if (!((uintptr_t) ptr & 0xfff)) {
        struct big_alloc_header* header = (struct big_alloc_header*) ((uintptr_t) ptr - PAGE_SIZE_4KB);
        if (header->magic == BIG_ALLOC_HEADER_MAGIC) {
            pmm_free((uintptr_t) header - HIGH_VMA, header->page_count + 1);
            return;
        }
    }

    kpanic(NULL, true, "kfree failed to find slab cache for object 0x%lx", ptr);
}
