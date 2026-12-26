/* flac_stream.c: decoded audio files (host.h's host_stream_*) for the hosts
 * over SDL 3 (host/linux, ports/remastered/android): FLAC, by dr_flac
 * (dr_libs/dr_flac.h, one header), resampled to the mixer's rate by SDL.
 *
 * Where a file's bytes are is the host's to say (host_stream_file): a file of
 * its own, or a stretch of a larger one (an Android package's asset). */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "flac_stream.h"

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#include "dr_libs/dr_flac.h"

struct host_stream {
    FILE *f;
    long from, size, at;               /* the file's stretch in f, and the next byte of it */
    drflac *d;
    SDL_AudioStream *cv;               /* the file's rate in, the mixer's out */
    int eof;
};

static size_t on_read(void *user, void *buf, size_t n)
{
    host_stream *s = (host_stream *)user;
    if ((long)n > s->size - s->at)
        n = (size_t)(s->size - s->at);
    n = fread(buf, 1, n, s->f);
    s->at += (long)n;
    return n;
}

static drflac_bool32 on_seek(void *user, int off, drflac_seek_origin from)
{
    host_stream *s = (host_stream *)user;
    long to = off + (from == DRFLAC_SEEK_CUR ? s->at : from == DRFLAC_SEEK_END ? s->size : 0);
    if (to < 0 || to > s->size || fseek(s->f, s->from + to, SEEK_SET) != 0)
        return DRFLAC_FALSE;
    s->at = to;
    return DRFLAC_TRUE;
}

static drflac_bool32 on_tell(void *user, drflac_int64 *at)
{
    *at = ((host_stream *)user)->at;
    return DRFLAC_TRUE;
}

host_stream *host_stream_open(const char *path, int rate)
{
    host_stream *s = (host_stream *)calloc(1, sizeof *s);
    SDL_AudioSpec in, out;
    if (!s)
        return NULL;
    if (!(s->f = host_stream_file(path, &s->from, &s->size)) || fseek(s->f, s->from, SEEK_SET) != 0 ||
        !(s->d = drflac_open(on_read, on_seek, on_tell, s, NULL))) {
        host_stream_close(s);
        return NULL;
    }
    in.format = SDL_AUDIO_F32;
    in.channels = (int)s->d->channels;
    in.freq = (int)s->d->sampleRate;
    out.format = SDL_AUDIO_F32;
    out.channels = 2;
    out.freq = rate;
    if (!(s->cv = SDL_CreateAudioStream(&in, &out))) {
        host_stream_close(s);
        return NULL;
    }
    return s;
}

int host_stream_read(host_stream *s, float *lr, int frames)
{
    float buf[4096];
    int got;
    if (!s || frames <= 0)
        return 0;
    while (!s->eof && SDL_GetAudioStreamAvailable(s->cv) < frames * 8) {
        drflac_uint64 n = drflac_read_pcm_frames_f32(s->d, sizeof buf / sizeof buf[0] / s->d->channels, buf);
        if (n > 0) {
            SDL_PutAudioStreamData(s->cv, buf, (int)(n * s->d->channels * sizeof buf[0]));
        } else {
            s->eof = 1;
            SDL_FlushAudioStream(s->cv);   /* the resampler's tail */
        }
    }
    got = SDL_GetAudioStreamData(s->cv, lr, frames * 8);
    return got > 0 ? got / 8 : 0;
}

void host_stream_close(host_stream *s)
{
    if (!s)
        return;
    if (s->d)
        drflac_close(s->d);
    if (s->cv)
        SDL_DestroyAudioStream(s->cv);
    if (s->f)
        fclose(s->f);
    free(s);
}
