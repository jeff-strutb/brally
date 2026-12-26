/* flac_stream.h: what flac_stream.c asks of the host it is in. */
#ifndef FLAC_STREAM_H
#define FLAC_STREAM_H

#include <stdio.h>

/* the file path names, open to read, and where in it the audio file's bytes
 * begin and how many there are; NULL when there is none */
FILE *host_stream_file(const char *path, long *from, long *size);

#endif
