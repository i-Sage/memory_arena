/*
 *                               MEMORY
 * We can think of our computer's memory like a massive apartment building
 * where each apartment has a numbered address. In computer memory, we call
 * these addresses "memory addresses". Each of these addresses points to a
 * single byte of storage. 
 * 
 * Memory can be addressed one byte at a time, but our modern day CPUs while
 * are complex mavels don't like this, they don't like reading or writing 
 * one byte at a time, but rather prefer (Designed to) move data in large
 * chunks-typically 4 bytes (32 bits) or 8 bytes (64 bits) at once. This is
 * called the "WORD SIZE" of the processor.
 * 
 * Memory alignment refers to arranging data in memory so that each piece
 * of data starts at an address that's a multiple of its size. For example
 * a 4 byte integer would be "aligned" if it starts at an address like
 * 0, 4, 8, 12, 16, and so on, Or we can say in addresses that is divisable
 * by its size, in this case 4. THIS IS VERY IMPORTANT TO UNDERSTAND.
 * 
 * Let's say we are storing three pieces of data: a single byte, a 4-byte
 * integer, and an 8-byte double. Without alignment considerations, we
 * might just pack them tightly together starting at address 0:
 *  - Address 0: byte (1 byte)
 *  - Address 1: integer (4 bytes, spanning addresses 1-4)
 *  - Address 5: double (8 bytes, spanning addresses 5-12)
 * We can observe that our integer starts at address 1, this is an issue
 * because it is not divisable by 4, and the double starts at address 5, which
 * is not divisable by 8. Both are misaligned.
 * 
 * With proper alignment, the complier would add pading:
 * - Address 0: byte (1 byte)
 * - Addresses 1-3: padding (3 bytes)
 * - Address 4: integer (4 bytes, spanning addresses 4-7)
 * - Address 8: double (8 bytes, spanning addresses 8-15)
 * Now the integer starts at address 4 (divisable by 4) and the double
 * starts at address 8 (divisable by 8). We've wasted 3 bytes of padding,
 * but the data access will be much faster.
 * 
 * Alignment is important, if we go back to how memory systems are physically
 * designed, the data bus is like a highway between the processor and memory
 * typically transfers data in word-sized chunks. If the data is aligned to 
 * these natuarl boundries, the harware can fetch it efficiently. Misaligned
 * access migh require multiple bus transcations, it could even cause a 
 * hardware exception that crashes our program.
 * 
 * Most of the time, the complier handles alignement automatically. When we
 * define a struct or allocate memory, the complier inserts padding to ensure
 * proper alignment, but understanding alignment is still necessary, as it
 * enables us to write more efficient code, and its crucial when we are
 * working in memory limited environments, large data structures or performant
 * critical systems.
*/

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>


typedef struct {
    uint8_t *base;
    size_t offset;
    size_t capacity;
} Arena;


typedef enum {
    MEM_SUCCESS = 0,
    MEM_ALLOC_FAIL,
    MEM_FULL,
    MEM_BAD_ALIGN,
    MEM_BAD_PARAM,
} mem_err;


typedef void (*mem_panic_fn)(mem_err err, const char *msg);


//                        DEFAULT DESKTOP IMPLEMENTATION
void mem_default_panic(mem_err err, const char *msg) {
#ifdef MEM_DEBUG
    fprintf(stderr, "MEM PANIC (%d): %s\n", err, msg);
    abort();
#else    
    (void)err;
    (void)msg;
    //while(1);
#endif
}

#ifndef MEM_PANIC_HANDLER
#define MAM_PANIC_HANDLER(errcode, msg) mem_default_panic(errcode, msg)
#endif



//                      EXAMPLE EMBEDDED OVERRIDE
// void mem_defualt_panic(mem_err err, const char *msg) {
//     disable_non_critical_systems();
//     log_error(err, msg);
//     system_safe_state();
// }

// Align to powers of 2
#define ALIGN_UP(n, align) (((n) + (align) - 1) & ~((align) - 1))

// return on failure macro
#define MEM_CHECK(expr, errcode, msg)              \
    do {                                           \
        if (!(expr)) {                             \
            mem_default_panic(errcode, msg);       \
            return errcode;                        \
        }                                          \
    } while (0)


// silent check (no panic)
#define MEM_CHECK_RET(expr, errcode)               \
    do {                                           \
        if (!(expr)) {                             \
            return errcode                         \
        }                                          \
    } while (0)

// Debug only assert-style check
#ifdef MEM_DEBUG
#define MEM_ASSERT(expr, errcode, msg) \
    MEM_CHECK(expr, errcode, msg)
#else
#define MEM_ASSERT(expr, errcode, msg) \
    do { (void)(expr); } while (0)
#endif


mem_err arena_init(Arena *arena, size_t bytes) {
    MEM_CHECK(arena == NULL, MEM_BAD_PARAM, "ARENA POINTER IS NULL");
    MEM_CHECK(bytes < 0, MEM_BAD_PARAM, "ARENA SIZE IS ZERO");

    arena->base = malloc(bytes);
    MEM_CHECK(arena->base == NULL, MEM_ALLOC_FAIL, "ARENA MALLOC FAILED");

    arena->capacity = bytes;
    arena->offset   = 0;

    return MEM_SUCCESS;
}

void arena_deinit(Arena *arena) { free(arena->base); }
void arena_reset(Arena *arena)  { arena->offset = 0; }

/*
*                       AREAN TAKE UNALIGNED
* This just provides the memory address of a space in our arena, and increments
* the offset, the addresses returned may be aligned or NOT.
*
* The issue of the memory address not being aligned is fixed in
* arena_take_aligned.
* 
* Think about it and remember the divisable by size issue :)
*/
void *arena_take_unaligned(Arena *arena, size_t bytes) {
    if (arena->offset + bytes > arena->capacity) { return NULL; }

    void *ptr      = arena->base + arena->offset;
    arena->offset += bytes;
    return ptr;
}

/*
*                           ARENA TAKE ALIGNED
* The solution to the misalginment problem is to "round up" the current
* offset to the next properly aligned address before we hand out the 
* memory address. We can abstract the idea into this: lets say we
* request for memory and we need it to be 8 byte aligned, and our current
* offset is at position 13, we need to skip forware to position 16
* the next address divisable by 8).
*
*
* We can do this rounding up very efficiently by bitmath. To accomplish this
* for any alignment that is a power of 2 (which all standard elignments are
* 1, 2, 4, 8, 16), we can align an address by adding (alignment - 1) to it, 
* then masking off the lower bits. This is kinda trippy, but lets break it 
* down. Power of two have a pattern:
*
*    DECIMAL REPRESENTATION                   BINARY REPRESENTATION
*             1                                      0001
*             2                                      0010
*             4                                      0100
*             8                                      1000
*             16                                     1 0000
*
*      RULE:
* WE CAN OBSERVE THAT A POWER OF 2 HAS EXACTLY ONE 1 BIT, AND ALL OTHER BITS
* ARE ZERO.
*
* So, we can move forward, the next question is what does alignment look like
* in binary ?, we can use 8 byte alignment as an example:
* As stated previously, valid addresses are multiples of 8 or 0, 8, 16, 24, 32,..
*
* in Binary, these values addresses are:
* 0  => 000000
* 8  => 001000
* 16 => 010000
* 24 => 011000
* 32 => 100000
*
* We can observe that for 8 byte alignment, the lowest 3 bits are always zero.
* This directly means that:
*                       MEMORY_ADDRESS % 8 == 0
*                       MAPS TO last 3 bits being 0.
*
*
*
*                              ALIGNMEN - 1
*
* sticking with 8 byte alignment
* align     = 1000
* align - 1 = 0111
* 
* trying with 16 byte alignment
* align     = 10000
* align - 1 = 01111
*
*        KEY PROPERTY: FOR A POWER OF 2, align - 1 IS ALL 1S IN THE LOWER BITS
*                      THESE ARE EXACTLY THE BITS THAT DETERMINE MISALIGNMENT.
*
* 
*
*                                     ~(ALIGN - 1)     
* This inverts the bits
* align - 1 = 00000111   => mask
* ~mask     = 11111000
*
* This creates a bit mask that preserves upper bits and clears lower bits
*
*
*  Lets walk through an example to see how this fixes our alignment problem:
* take an address:
* address = 11001011 ( 203 decimal )
* with an alignment of 8 -> lower 3 bits matter
*
* To do this rounding up in bit maths, we first do:
*                   address + (align - 1)
* i.e
* address   = 203
* align - 1 = 7
* 
*      203        11001011
*     +  7        00000111
*  --------------------------
*      210        11010010
* then ~(align - 1) = 11111000
* then performing a bit wise and yields our next valid address:
*           
*            11010010
*          & 11111000
*         ------------
*            11010000    (208)
*
*
*
*
*                      THE FULL PROPERTY
* for any power of two, say A
* The lower log2(A) bits determine alignment
* So for 
* A = 4  -> last 2 bits
* A = 8  -> last 3 bits
* A = 16 -> last 4 bits
*
* And:
* A - 1    -> mask of those bits
* ~(A - 1) -> clears those bits
*
* This is why powers of two are special
* 
* POWERS OF TWO CARVE MEMORY INTO EQUAL BLOCKS WHERE ALIGNMENT IS JUST
* "ZEROING THE LOWER BITS".
*/
void *arena_take_aligned(Arena *arena, size_t bytes, size_t alignment) {
    MEM_ASSERT(arena != NULL, MEM_BAD_PARAM, "ARENA NULL");
    MEM_ASSERT(alignment != 0, MEM_BAD_ALIGN, "ALIGNMENT PASSED IS ZERO");
    MEM_ASSERT((alignment & (alignment - 1)) == 0, MEM_BAD_ALIGN, "BAD ALIGNMENT");

    uintptr_t current = (size_t)arena->base + arena->offset;
    // new aligned memory address to return
    uintptr_t aligned = ALIGN_UP(current, alignment);

    size_t new_offset = aligned - (uintptr_t)arena->base + bytes;
    MEM_ASSERT(new_offset <= arena->capacity, MEM_FULL, "ARENA OUT OF MEMORY");

    arena->offset = new_offset;
    return (void*)aligned;
}

void *arena_take(Arena *arena, size_t bytes) {
    return arena_take_aligned(arena, bytes, _Alignof(max_align_t));
}


int main() {
    size_t test = ALIGN_UP(63, 8);
    printf("%zu\n", test);


    Arena graphics_resv_mem;
    arena_init(&graphics_resv_mem, 12);
    for(;;) {
        // start
        arena_reset(&graphics_resv_mem);

        int *x_pos;
        x_pos = arena_take(&graphics_resv_mem, sizeof(int));

        *x_pos = 12;
        printf("%d\n", *x_pos);


    }
    arena_deinit(&graphics_resv_mem);
    return 0;
}