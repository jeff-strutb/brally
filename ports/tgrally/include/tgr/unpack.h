/* unpack.h -- a streamed unpack in flight and the car-model load that holds one
 * (native game state: the buffers are native pointers).
 */
#ifndef TGR_UNPACK_H
#define TGR_UNPACK_H

typedef struct BrUnpack {       /* a streamed unpack in flight (BrStreamInit starts one) */
    unsigned int pos;           /* ROM position of the next chunk */
    unsigned char *dst;         /* NULL until the first call */
    unsigned char *buf;         /* 2 x 16000-byte chunk buffer */
    unsigned int half;          /* which half the next chunk goes to */
    unsigned int total;         /* packed length */
    unsigned int size;          /* unpacked length */
    unsigned int left;          /* packed bytes still to inflate */
    unsigned int len;           /* length of the chunk in flight */
} BrUnpack;

typedef struct BrStream {       /* a streamed car-model load in flight  */
    BrUnpack u;                 /* */
    int slot;                   /* model slot it fills */
    int car;                    /* car it loads */
} BrStream;
#endif
