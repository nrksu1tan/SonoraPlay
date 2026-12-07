#include "AlacDecoder.h"
#include "definitions.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdlib>
#include <cstring>

#ifdef SHAIRPORT_HAS_FFMPEG
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/mem.h>
#include <libavutil/samplefmt.h>
}
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 28, 100)
#define ALAC_HAS_CH_LAYOUT 1
#endif
#endif

using namespace std;

namespace alac
{
/*
 * ALAC (Apple Lossless Audio Codec) decoder
 * Copyright (c) 2005 David Hammerton
 * All rights reserved.
 *
 * This is the actual decoder.
 *
 * http://crazney.net/programs/itunes/alac.html
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 */

struct Decoder
{
    const unsigned char* input_buffer;
    const unsigned char* input_end;  /* the frame comes from the network: never read behind it */
    int input_buffer_bitaccumulator; /* used so we can do arbitary
                                        bit reads */

    int samplesize;
    int numchannels;
    int bytespersample;

    /* buffers */
    int32_t* predicterror_buffer_a;
    int32_t* predicterror_buffer_b;

    int32_t* outputsamples_buffer_a;
    int32_t* outputsamples_buffer_b;

    int32_t* uncompressed_bytes_buffer_a;
    int32_t* uncompressed_bytes_buffer_b;

    /* stuff from setinfo */
    uint32_t setinfo_max_samples_per_frame; /* 0x1000 = 4096 */    /* max samples per frame? */
    uint8_t setinfo_7a; /* 0x00 */
    uint8_t setinfo_sample_size; /* 0x10 */
    uint8_t setinfo_rice_historymult; /* 0x28 */
    uint8_t setinfo_rice_initialhistory; /* 0x0a */
    uint8_t setinfo_rice_kmodifier; /* 0x0e */
    uint8_t setinfo_7f; /* 0x02 */
    uint16_t setinfo_80; /* 0x00ff */
    uint32_t setinfo_82; /* 0x000020e7 */ /* max sample size?? */
    uint32_t setinfo_86; /* 0x00069fe4 */ /* bit rate (avarge)?? */
    uint32_t setinfo_8a_rate; /* 0x0000ac44 */
    /* end setinfo stuff */
};

static const int host_bigendian = 0;

#define _Swap32(v) do { \
                   v = (((v) & 0x000000FF) << 0x18) | \
                       (((v) & 0x0000FF00) << 0x08) | \
                       (((v) & 0x00FF0000) >> 0x08) | \
                       (((v) & 0xFF000000) >> 0x18); } while(0)

#define _Swap16(v) do { \
                   v = (((v) & 0x00FF) << 0x08) | \
                       (((v) & 0xFF00) >> 0x08); } while (0)

struct {signed int x:24;} se_struct_24;
#define SignExtend24(val) (se_struct_24.x = val)

/* the predictor's warm-up writes up to 31 samples even into a shorter frame */
#define BUFFER_SLACK_SAMPLES 64

static bool allocate_buffers(Decoder *decoder)
{
    const size_t size = (decoder->setinfo_max_samples_per_frame + BUFFER_SLACK_SAMPLES) * sizeof(int32_t);

    decoder->predicterror_buffer_a         = (int32_t*)calloc(1, size);
    decoder->predicterror_buffer_b         = (int32_t*)calloc(1, size);

    decoder->outputsamples_buffer_a        = (int32_t*)calloc(1, size);
    decoder->outputsamples_buffer_b        = (int32_t*)calloc(1, size);

    decoder->uncompressed_bytes_buffer_a   = (int32_t*)calloc(1, size);
    decoder->uncompressed_bytes_buffer_b   = (int32_t*)calloc(1, size);

    return  decoder->predicterror_buffer_a &&
            decoder->predicterror_buffer_b &&
            decoder->outputsamples_buffer_a &&
            decoder->outputsamples_buffer_b &&
            decoder->uncompressed_bytes_buffer_a &&
            decoder->uncompressed_bytes_buffer_b;
}

static void deallocate_buffers(Decoder* decoder) noexcept
{
    assert(decoder);

    free(decoder->predicterror_buffer_a);
    decoder->predicterror_buffer_a = nullptr;

    free(decoder->predicterror_buffer_b);
    decoder->predicterror_buffer_b = nullptr;

    free(decoder->outputsamples_buffer_a);
    decoder->outputsamples_buffer_a = nullptr;

    free(decoder->outputsamples_buffer_b);
    decoder->outputsamples_buffer_b = nullptr;

    free(decoder->uncompressed_bytes_buffer_a);
    decoder->uncompressed_bytes_buffer_a = nullptr;

    free(decoder->uncompressed_bytes_buffer_b);
    decoder->uncompressed_bytes_buffer_b = nullptr;
}

/* stream reading */

/* bytes behind the end of the frame read as 0 */
static inline uint32_t input_byte(const Decoder *decoder, size_t offset)
{
    return offset < (size_t)(decoder->input_end - decoder->input_buffer) ? decoder->input_buffer[offset] : 0;
}

/* moves the read position forward, but not behind the end of the frame */
static inline void advance_input(Decoder *decoder, size_t bytes)
{
    const size_t remaining = (size_t)(decoder->input_end - decoder->input_buffer);

    decoder->input_buffer += (bytes < remaining) ? bytes : remaining;
}

/* supports reading 1 to 16 bits, in big endian format */
static uint32_t readbits_16(Decoder *decoder, int bits)
{
    uint32_t result;
    int new_accumulator;

    result = (input_byte(decoder, 0) << 16) |
             (input_byte(decoder, 1) << 8) |
             (input_byte(decoder, 2));

    /* shift left by the number of bits we've already read,
     * so that the top 'n' bits of the 24 bits we read will
     * be the return bits */
    result = result << decoder->input_buffer_bitaccumulator;

    result = result & 0x00ffffff;

    /* and then only want the top 'n' bits from that, where
     * n is 'bits' */
    result = result >> (24 - bits);

    new_accumulator = (decoder->input_buffer_bitaccumulator + bits);

    /* increase the buffer pointer if we've read over n bytes. */
    advance_input(decoder, new_accumulator >> 3);

    /* and the remainder goes back into the bit accumulator */
    decoder->input_buffer_bitaccumulator = (new_accumulator & 7);

    return result;
}

/* supports reading 1 to 32 bits, in big endian format */
static uint32_t readbits(Decoder *decoder, int bits)
{
    int32_t result = 0;

    if (bits > 16)
    {
        bits -= 16;
        result = readbits_16(decoder, 16) << bits;
    }

    result |= readbits_16(decoder, bits);

    return result;
}

/* reads a single bit */
static int readbit(Decoder *decoder)
{
    int result;
    int new_accumulator;

    result = input_byte(decoder, 0);

    result = result << decoder->input_buffer_bitaccumulator;

    result = result >> 7 & 1;

    new_accumulator = (decoder->input_buffer_bitaccumulator + 1);

    advance_input(decoder, new_accumulator / 8);

    decoder->input_buffer_bitaccumulator = (new_accumulator % 8);

    return result;
}

static void unreadbits(Decoder *decoder, int bits)
{
    int new_accumulator = (decoder->input_buffer_bitaccumulator - bits);

    decoder->input_buffer += (new_accumulator >> 3);

    decoder->input_buffer_bitaccumulator = (new_accumulator & 7);
    if (decoder->input_buffer_bitaccumulator < 0)
        decoder->input_buffer_bitaccumulator *= -1;
}

/* various implementations of count_leading_zero:
 * the first one is the original one, the simplest and most
 * obvious for what it's doing. never use this.
 * then there are the asm ones. fill in as necessary
 * and finally an unrolled and optimised c version
 * to fall back to
 */
#if 0
/* hideously inefficient. could use a bitmask search,
 * alternatively bsr on x86,
 */
static int count_leading_zeros(int32_t input)
{
    int i = 0;
    while (!(0x80000000 & input) && i < 32)
    {
        i++;
        input = input << 1;
    }
    return i;
}
#elif defined(__GNUC__)
/* for some reason the unrolled version (below) is
 * actually faster than this. yay intel!
 */
static int count_leading_zeros(int input)
{
    return __builtin_clz(input);
}
#elif defined(_MSC_VER) && defined(_M_IX86)
static int count_leading_zeros(int input)
{
    int output = 0;
    if (!input) return 32;
    __asm
    {
        mov eax, input;
        mov edx, 0x1f;
        bsr ecx, eax;
        sub edx, ecx;
        mov output, edx;
    }
    return output;
}
#else

static int count_leading_zeros(int input)
{
    int output = 0;
    int curbyte = 0;

    curbyte = input >> 24;
    if (curbyte) goto found;
    output += 8;

    curbyte = input >> 16;
    if (curbyte & 0xff) goto found;
    output += 8;

    curbyte = input >> 8;
    if (curbyte & 0xff) goto found;
    output += 8;

    curbyte = input;
    if (curbyte & 0xff) goto found;
    output += 8;

    return output;

found:
    if (!(curbyte & 0xf0))
    {
        output += 4;
    }
    else
        curbyte >>= 4;

    if (curbyte & 0x8)
        return output;
    if (curbyte & 0x4)
        return output + 1;
    if (curbyte & 0x2)
        return output + 2;
    if (curbyte & 0x1)
        return output + 3;

    /* shouldn't get here: */
    return output + 4;
}
#endif

#define RICE_THRESHOLD 8 // maximum number of bits for a rice prefix.

static int32_t entropy_decode_value(Decoder* decoder,
                             int readSampleSize,
                             int k,
                             int rice_kmodifier_mask)
{
    int32_t x = 0; // decoded value

    // read x, number of 1s before 0 represent the rice value.
    while (x <= RICE_THRESHOLD && readbit(decoder))
    {
        x++;
    }

    if (x > RICE_THRESHOLD)
    {
        // read the number from the bit stream (raw value)
        int32_t value;

        value = readbits(decoder, readSampleSize);

        // mask value
        value &= (((uint32_t)0xffffffff) >> (32 - readSampleSize));

        x = value;
    }
    else
    {
        if (k != 1)
        {
            int extraBits = readbits(decoder, k);

            // x = x * (2^k - 1)
            x *= (((1 << k) - 1) & rice_kmodifier_mask);

            if (extraBits > 1)
                x += extraBits - 1;
            else
                unreadbits(decoder, 1);
        }
    }

    return x;
}

static void entropy_rice_decode(Decoder* decoder,
                         int32_t* outputBuffer,
                         int outputSize,
                         int readSampleSize,
                         int rice_initialhistory,
                         int rice_kmodifier,
                         int rice_historymult,
                         int rice_kmodifier_mask)
{
    int             outputCount;
    int             history = rice_initialhistory;
    int             signModifier = 0;

    for (outputCount = 0; outputCount < outputSize; outputCount++)
    {
        int32_t     decodedValue;
        int32_t     finalValue;
        int32_t     k;

        k = 31 - rice_kmodifier - count_leading_zeros((history >> 9) + 3);

        if (k < 0) k += rice_kmodifier;
        else k = rice_kmodifier;

        // note: don't use rice_kmodifier_mask here (set mask to 0xFFFFFFFF)
        decodedValue = entropy_decode_value(decoder, readSampleSize, k, 0xFFFFFFFF);

        decodedValue += signModifier;
        finalValue = (decodedValue + 1) / 2; // inc by 1 and shift out sign bit
        if (decodedValue & 1) // the sign is stored in the low bit
            finalValue *= -1;

        outputBuffer[outputCount] = finalValue;

        signModifier = 0;

        // update history
        history += (decodedValue * rice_historymult)
                - ((history * rice_historymult) >> 9);

        if (decodedValue > 0xFFFF)
            history = 0xFFFF;

        // special case, for compressed blocks of 0
        if ((history < 128) && (outputCount + 1 < outputSize))
        {
            int32_t     blockSize;

            signModifier = 1;

            k = count_leading_zeros(history) + ((history + 16) / 64) - 24;

            // note: blockSize is always 16bit
            blockSize = entropy_decode_value(decoder, 16, k, rice_kmodifier_mask);

            // got blockSize 0s
            if (blockSize > 0)
            {
                // a broken or hostile frame may announce more zeros than the frame has room for
                const int32_t zeros = (blockSize < outputSize - outputCount - 1) ? blockSize : outputSize - outputCount - 1;

                memset(&outputBuffer[outputCount + 1], 0, zeros * sizeof(*outputBuffer));
                outputCount += zeros;
            }

            if (blockSize > 0xFFFF)
                signModifier = 0;

            history = 0;
        }
    }
}

#define SIGN_EXTENDED32(val, bits) ((val << (32 - bits)) >> (32 - bits))

#define SIGN_ONLY(v) \
                     ((v < 0) ? (-1) : \
                                ((v > 0) ? (1) : \
                                           (0)))

static void predictor_decompress_fir_adapt(int32_t *error_buffer,
                                           int32_t *buffer_out,
                                           int output_size,
                                           int readsamplesize,
                                           int16_t *predictor_coef_table,
                                           int predictor_coef_num,
                                           int predictor_quantitization)
{
    int i;

    /* first sample always copies */
    *buffer_out = *error_buffer;

    if (!predictor_coef_num)
    {
        if (output_size <= 1) return;
        memcpy(buffer_out+1, error_buffer+1, (output_size-1) * 4);
        return;
    }

    if (predictor_coef_num == 0x1f) /* 11111 - max value of predictor_coef_num */
    { /* second-best case scenario for fir decompression,
       * error describes a small difference from the previous sample only
       */
        if (output_size <= 1) return;
        for (i = 0; i < output_size - 1; i++)
        {
            int32_t prev_value;
            int32_t error_value;

            prev_value = buffer_out[i];
            error_value = error_buffer[i+1];
            buffer_out[i+1] = SIGN_EXTENDED32((prev_value + error_value), readsamplesize);
        }
        return;
    }

    /* read warm-up samples */
    if (predictor_coef_num > 0)
    {
        int i;
        for (i = 0; i < predictor_coef_num; i++)
        {
            int32_t val;

            val = buffer_out[i] + error_buffer[i+1];

            val = SIGN_EXTENDED32(val, readsamplesize);

            buffer_out[i+1] = val;
        }
    }

#if 0
    /* 4 and 8 are very common cases (the only ones i've seen). these
     * should be unrolled and optimised
     */
    if (predictor_coef_num == 4)
    {
        /* FIXME: optimised general case */
        return;
    }

    if (predictor_coef_table == 8)
    {
        /* FIXME: optimised general case */
        return;
    }
#endif


    /* general case */
    if (predictor_coef_num > 0)
    {
        for (i = predictor_coef_num + 1;
             i < output_size;
             i++)
        {
            int j;
            int sum = 0;
            int outval;
            int error_val = error_buffer[i];

            for (j = 0; j < predictor_coef_num; j++)
            {
                sum += (buffer_out[predictor_coef_num-j] - buffer_out[0]) *
                       predictor_coef_table[j];
            }

            outval = (1 << (predictor_quantitization-1)) + sum;
            outval = outval >> predictor_quantitization;
            outval = outval + buffer_out[0] + error_val;
            outval = SIGN_EXTENDED32(outval, readsamplesize);

            buffer_out[predictor_coef_num+1] = outval;

            if (error_val > 0)
            {
                int predictor_num = predictor_coef_num - 1;

                while (predictor_num >= 0 && error_val > 0)
                {
                    int val = buffer_out[0] - buffer_out[predictor_coef_num - predictor_num];
                    int sign = SIGN_ONLY(val);

                    predictor_coef_table[predictor_num] -= sign;

                    val *= sign; /* absolute value */

                    error_val -= ((val >> predictor_quantitization) *
                                  (predictor_coef_num - predictor_num));

                    predictor_num--;
                }
            }
            else if (error_val < 0)
            {
                int predictor_num = predictor_coef_num - 1;

                while (predictor_num >= 0 && error_val < 0)
                {
                    int val = buffer_out[0] - buffer_out[predictor_coef_num - predictor_num];
                    int sign = - SIGN_ONLY(val);

                    predictor_coef_table[predictor_num] -= sign;

                    val *= sign; /* neg value */

                    error_val -= ((val >> predictor_quantitization) *
                                  (predictor_coef_num - predictor_num));

                    predictor_num--;
                }
            }

            buffer_out++;
        }
    }
}

static void deinterlace_16(int32_t *buffer_a, int32_t *buffer_b,
                    int16_t *buffer_out,
                    int numchannels, int numsamples,
                    uint8_t interlacing_shift,
                    uint8_t interlacing_leftweight)
{
    int i;
    if (numsamples <= 0) return;

    /* weighted interlacing */
    if (interlacing_leftweight)
    {
        for (i = 0; i < numsamples; i++)
        {
            int32_t difference, midright;
            int16_t left;
            int16_t right;

            midright = buffer_a[i];
            difference = buffer_b[i];


            right = midright - ((difference * interlacing_leftweight) >> interlacing_shift);
            left = right + difference;

            /* output is always little endian */
            if (host_bigendian)
            {
                _Swap16(left);
                _Swap16(right);
            }

            buffer_out[i*numchannels] = left;
            buffer_out[i*numchannels + 1] = right;
        }

        return;
    }

    /* otherwise basic interlacing took place */
    for (i = 0; i < numsamples; i++)
    {
        int16_t left, right;

        left = buffer_a[i];
        right = buffer_b[i];

        /* output is always little endian */
        if (host_bigendian)
        {
            _Swap16(left);
            _Swap16(right);
        }

        buffer_out[i*numchannels] = left;
        buffer_out[i*numchannels + 1] = right;
    }
}

static void deinterlace_24(int32_t *buffer_a, int32_t *buffer_b,
                    int uncompressed_bytes,
                    int32_t *uncompressed_bytes_buffer_a, int32_t *uncompressed_bytes_buffer_b,
                    void *buffer_out,
                    int numchannels, int numsamples,
                    uint8_t interlacing_shift,
                    uint8_t interlacing_leftweight)
{
    int i;
    if (numsamples <= 0) return;

    /* weighted interlacing */
    if (interlacing_leftweight)
    {
        for (i = 0; i < numsamples; i++)
        {
            int32_t difference, midright;
            int32_t left;
            int32_t right;

            midright = buffer_a[i];
            difference = buffer_b[i];

            right = midright - ((difference * interlacing_leftweight) >> interlacing_shift);
            left = right + difference;

            if (uncompressed_bytes)
            {
                uint32_t mask = ~(0xFFFFFFFF << (uncompressed_bytes * 8));
                left <<= (uncompressed_bytes * 8);
                right <<= (uncompressed_bytes * 8);

                left |= uncompressed_bytes_buffer_a[i] & mask;
                right |= uncompressed_bytes_buffer_b[i] & mask;
            }

            ((uint8_t*)buffer_out)[i * numchannels * 3] = (left) & 0xFF;
            ((uint8_t*)buffer_out)[i * numchannels * 3 + 1] = (left >> 8) & 0xFF;
            ((uint8_t*)buffer_out)[i * numchannels * 3 + 2] = (left >> 16) & 0xFF;

            ((uint8_t*)buffer_out)[i * numchannels * 3 + 3] = (right) & 0xFF;
            ((uint8_t*)buffer_out)[i * numchannels * 3 + 4] = (right >> 8) & 0xFF;
            ((uint8_t*)buffer_out)[i * numchannels * 3 + 5] = (right >> 16) & 0xFF;
        }

        return;
    }

    /* otherwise basic interlacing took place */
    for (i = 0; i < numsamples; i++)
    {
        int32_t left, right;

        left = buffer_a[i];
        right = buffer_b[i];

        if (uncompressed_bytes)
        {
            uint32_t mask = ~(0xFFFFFFFF << (uncompressed_bytes * 8));
            left <<= (uncompressed_bytes * 8);
            right <<= (uncompressed_bytes * 8);

            left |= uncompressed_bytes_buffer_a[i] & mask;
            right |= uncompressed_bytes_buffer_b[i] & mask;
        }

        ((uint8_t*)buffer_out)[i * numchannels * 3] = (left) & 0xFF;
        ((uint8_t*)buffer_out)[i * numchannels * 3 + 1] = (left >> 8) & 0xFF;
        ((uint8_t*)buffer_out)[i * numchannels * 3 + 2] = (left >> 16) & 0xFF;

        ((uint8_t*)buffer_out)[i * numchannels * 3 + 3] = (right) & 0xFF;
        ((uint8_t*)buffer_out)[i * numchannels * 3 + 4] = (right >> 8) & 0xFF;
        ((uint8_t*)buffer_out)[i * numchannels * 3 + 5] = (right >> 16) & 0xFF;

    }

}

/* *outputsize is 0 for a frame that can't be decoded */
void DecodeFrame(Decoder* decoder,
                  const unsigned char* inbuffer, size_t insize,
                  void* outbuffer, int* outputsize)
{
    int channels;
    int32_t outputsamples = decoder->setinfo_max_samples_per_frame;

    /* setup the stream */
    decoder->input_buffer = inbuffer;
    decoder->input_end = inbuffer + insize;
    decoder->input_buffer_bitaccumulator = 0;

    channels = readbits(decoder, 3);

    *outputsize = outputsamples * decoder->bytespersample;

    switch(channels)
    {
    case 0: /* 1 channel */
    {
        int hassize;
        int isnotcompressed;
        int readsamplesize;

        int uncompressed_bytes;
        int ricemodifier;

        /* 2^result = something to do with output waiting.
         * perhaps matters if we read > 1 frame in a pass?
         */
        readbits(decoder, 4);

        readbits(decoder, 12); /* unknown, skip 12 bits */

        hassize = readbits(decoder, 1); /* the output sample size is stored soon */

        uncompressed_bytes = readbits(decoder, 2); /* number of bytes in the (compressed) stream that are not compressed */

        isnotcompressed = readbits(decoder, 1); /* whether the frame is compressed */

        if (hassize)
        {
            /* now read the number of samples,
             * as a 32bit integer */
            outputsamples = readbits(decoder, 32);

            /* the buffers hold setinfo_max_samples_per_frame samples */
            if (outputsamples <= 0 || (uint32_t)outputsamples > decoder->setinfo_max_samples_per_frame)
            {
                *outputsize = 0;
                return;
            }
            *outputsize = outputsamples * decoder->bytespersample;
        }

        readsamplesize = decoder->setinfo_sample_size - (uncompressed_bytes * 8);

        if (readsamplesize < 1 || readsamplesize > 32)
        {
            *outputsize = 0;
            return;
        }

        if (!isnotcompressed)
        { /* so it is compressed */
            int16_t predictor_coef_table[32];
            int predictor_coef_num;
            int prediction_type;
            int prediction_quantitization;
            int i;

            /* skip 16 bits, not sure what they are. seem to be used in
             * two channel case */
            readbits(decoder, 8);
            readbits(decoder, 8);

            prediction_type = readbits(decoder, 4);
            prediction_quantitization = readbits(decoder, 4);

            ricemodifier = readbits(decoder, 3);
            predictor_coef_num = readbits(decoder, 5);

            /* read the predictor table */
            for (i = 0; i < predictor_coef_num; i++)
            {
                predictor_coef_table[i] = (int16_t)readbits(decoder, 16);
            }

            if (uncompressed_bytes)
            {
                int i;
                for (i = 0; i < outputsamples; i++)
                {
                    decoder->uncompressed_bytes_buffer_a[i] = readbits(decoder, uncompressed_bytes * 8);
                }
            }

            entropy_rice_decode(decoder,
                                decoder->predicterror_buffer_a,
                                outputsamples,
                                readsamplesize,
                                decoder->setinfo_rice_initialhistory,
                                decoder->setinfo_rice_kmodifier,
                                ricemodifier * decoder->setinfo_rice_historymult / 4,
                                (1 << decoder->setinfo_rice_kmodifier) - 1);

            if (prediction_type == 0)
            { /* adaptive fir */
                predictor_decompress_fir_adapt(decoder->predicterror_buffer_a,
                                               decoder->outputsamples_buffer_a,
                                               outputsamples,
                                               readsamplesize,
                                               predictor_coef_table,
                                               predictor_coef_num,
                                               prediction_quantitization);
            }
            else
            {
                spdlog::debug("FIXME: unhandled predicition type: {}", prediction_type);
                /* i think the only other prediction type (or perhaps this is just a
                 * boolean?) runs adaptive fir twice.. like:
                 * predictor_decompress_fir_adapt(predictor_error, tempout, ...)
                 * predictor_decompress_fir_adapt(predictor_error, outputsamples ...)
                 * little strange..
                 */
            }

        }
        else
        { /* not compressed, easy case */
            if (decoder->setinfo_sample_size <= 16)
            {
                int i;
                for (i = 0; i < outputsamples; i++)
                {
                    int32_t audiobits = readbits(decoder, decoder->setinfo_sample_size);

                    audiobits = SIGN_EXTENDED32(audiobits, decoder->setinfo_sample_size);

                    decoder->outputsamples_buffer_a[i] = audiobits;
                }
            }
            else
            {
                int i;
                for (i = 0; i < outputsamples; i++)
                {
                    int32_t audiobits;

                    audiobits = readbits(decoder, 16);
                    /* special case of sign extension..
                     * as we'll be ORing the low 16bits into this */
                    audiobits = audiobits << (decoder->setinfo_sample_size - 16);
                    audiobits |= readbits(decoder, decoder->setinfo_sample_size - 16);
                    audiobits = SignExtend24(audiobits);

                    decoder->outputsamples_buffer_a[i] = audiobits;
                }
            }
            uncompressed_bytes = 0; // always 0 for uncompressed
        }

        switch(decoder->setinfo_sample_size)
        {
        case 16:
        {
            int i;
            for (i = 0; i < outputsamples; i++)
            {
                int16_t sample = decoder->outputsamples_buffer_a[i];
                if (host_bigendian)
                    _Swap16(sample);
                ((int16_t*)outbuffer)[i * decoder->numchannels] = sample;

                /* a mono frame in a stereo stream: play it on both channels */
                if (decoder->numchannels == 2)
                    ((int16_t*)outbuffer)[i * decoder->numchannels + 1] = sample;
            }
            break;
        }
        case 24:
        {
            int i;
            for (i = 0; i < outputsamples; i++)
            {
                int32_t sample = decoder->outputsamples_buffer_a[i];

                if (uncompressed_bytes)
                {
                    uint32_t mask;
                    sample = sample << (uncompressed_bytes * 8);
                    mask = ~(0xFFFFFFFF << (uncompressed_bytes * 8));
                    sample |= decoder->uncompressed_bytes_buffer_a[i] & mask;
                }

                ((uint8_t*)outbuffer)[i * decoder->numchannels * 3] = (sample) & 0xFF;
                ((uint8_t*)outbuffer)[i * decoder->numchannels * 3 + 1] = (sample >> 8) & 0xFF;
                ((uint8_t*)outbuffer)[i * decoder->numchannels * 3 + 2] = (sample >> 16) & 0xFF;
            }
            break;
        }
        case 20:
        case 32:
            spdlog::debug("FIXME: unimplemented sample size {}", decoder->setinfo_sample_size);
            break;
        default:
            break;
        }
        break;
    }
    case 1: /* 2 channels */
    {
        int hassize;
        int isnotcompressed;
        int readsamplesize;

        int uncompressed_bytes;

        uint8_t interlacing_shift;
        uint8_t interlacing_leftweight;

        /* 2^result = something to do with output waiting.
         * perhaps matters if we read > 1 frame in a pass?
         */
        readbits(decoder, 4);

        readbits(decoder, 12); /* unknown, skip 12 bits */

        hassize = readbits(decoder, 1); /* the output sample size is stored soon */

        uncompressed_bytes = readbits(decoder, 2); /* the number of bytes in the (compressed) stream that are not compressed */

        isnotcompressed = readbits(decoder, 1); /* whether the frame is compressed */

        if (hassize)
        {
            /* now read the number of samples,
             * as a 32bit integer */
            outputsamples = readbits(decoder, 32);

            /* the buffers hold setinfo_max_samples_per_frame samples */
            if (outputsamples <= 0 || (uint32_t)outputsamples > decoder->setinfo_max_samples_per_frame)
            {
                *outputsize = 0;
                return;
            }
            *outputsize = outputsamples * decoder->bytespersample;
        }

        readsamplesize = decoder->setinfo_sample_size - (uncompressed_bytes * 8) + 1;

        if (readsamplesize < 1 || readsamplesize > 32)
        {
            *outputsize = 0;
            return;
        }

        if (!isnotcompressed)
        { /* compressed */
            int16_t predictor_coef_table_a[32];
            int predictor_coef_num_a;
            int prediction_type_a;
            int prediction_quantitization_a;
            int ricemodifier_a;

            int16_t predictor_coef_table_b[32];
            int predictor_coef_num_b;
            int prediction_type_b;
            int prediction_quantitization_b;
            int ricemodifier_b;

            int i;

            interlacing_shift = readbits(decoder, 8);
            interlacing_leftweight = readbits(decoder, 8);

            /******** channel 1 ***********/
            prediction_type_a = readbits(decoder, 4);
            prediction_quantitization_a = readbits(decoder, 4);

            ricemodifier_a = readbits(decoder, 3);
            predictor_coef_num_a = readbits(decoder, 5);

            /* read the predictor table */
            for (i = 0; i < predictor_coef_num_a; i++)
            {
                predictor_coef_table_a[i] = (int16_t)readbits(decoder, 16);
            }

            /******** channel 2 *********/
            prediction_type_b = readbits(decoder, 4);
            prediction_quantitization_b = readbits(decoder, 4);

            ricemodifier_b = readbits(decoder, 3);
            predictor_coef_num_b = readbits(decoder, 5);

            /* read the predictor table */
            for (i = 0; i < predictor_coef_num_b; i++)
            {
                predictor_coef_table_b[i] = (int16_t)readbits(decoder, 16);
            }

            /*********************/
            if (uncompressed_bytes)
            { /* see mono case */
                int i;
                for (i = 0; i < outputsamples; i++)
                {
                    decoder->uncompressed_bytes_buffer_a[i] = readbits(decoder, uncompressed_bytes * 8);
                    decoder->uncompressed_bytes_buffer_b[i] = readbits(decoder, uncompressed_bytes * 8);
                }
            }

            /* channel 1 */
            entropy_rice_decode(decoder,
                                decoder->predicterror_buffer_a,
                                outputsamples,
                                readsamplesize,
                                decoder->setinfo_rice_initialhistory,
                                decoder->setinfo_rice_kmodifier,
                                ricemodifier_a * decoder->setinfo_rice_historymult / 4,
                                (1 << decoder->setinfo_rice_kmodifier) - 1);

            if (prediction_type_a == 0)
            { /* adaptive fir */
                predictor_decompress_fir_adapt(decoder->predicterror_buffer_a,
                                               decoder->outputsamples_buffer_a,
                                               outputsamples,
                                               readsamplesize,
                                               predictor_coef_table_a,
                                               predictor_coef_num_a,
                                               prediction_quantitization_a);
            }
            else
            { /* see mono case */
                spdlog::debug("FIXME: unhandled predicition type: {}", prediction_type_a);
            }

            /* channel 2 */
            entropy_rice_decode(decoder,
                                decoder->predicterror_buffer_b,
                                outputsamples,
                                readsamplesize,
                                decoder->setinfo_rice_initialhistory,
                                decoder->setinfo_rice_kmodifier,
                                ricemodifier_b * decoder->setinfo_rice_historymult / 4,
                                (1 << decoder->setinfo_rice_kmodifier) - 1);

            if (prediction_type_b == 0)
            { /* adaptive fir */
                predictor_decompress_fir_adapt(decoder->predicterror_buffer_b,
                                               decoder->outputsamples_buffer_b,
                                               outputsamples,
                                               readsamplesize,
                                               predictor_coef_table_b,
                                               predictor_coef_num_b,
                                               prediction_quantitization_b);
            }
            else
            {
                spdlog::debug("FIXME: unhandled predicition type: {}", prediction_type_b);
            }
        }
        else
        { /* not compressed, easy case */
            if (decoder->setinfo_sample_size <= 16)
            {
                int i;
                for (i = 0; i < outputsamples; i++)
                {
                    int32_t audiobits_a, audiobits_b;

                    audiobits_a = readbits(decoder, decoder->setinfo_sample_size);
                    audiobits_b = readbits(decoder, decoder->setinfo_sample_size);

                    audiobits_a = SIGN_EXTENDED32(audiobits_a, decoder->setinfo_sample_size);
                    audiobits_b = SIGN_EXTENDED32(audiobits_b, decoder->setinfo_sample_size);

                    decoder->outputsamples_buffer_a[i] = audiobits_a;
                    decoder->outputsamples_buffer_b[i] = audiobits_b;
                }
            }
            else
            {
                int i;
                for (i = 0; i < outputsamples; i++)
                {
                    int32_t audiobits_a, audiobits_b;

                    audiobits_a = readbits(decoder, 16);
                    audiobits_a = audiobits_a << (decoder->setinfo_sample_size - 16);
                    audiobits_a |= readbits(decoder, decoder->setinfo_sample_size - 16);
                    audiobits_a = SignExtend24(audiobits_a);

                    audiobits_b = readbits(decoder, 16);
                    audiobits_b = audiobits_b << (decoder->setinfo_sample_size - 16);
                    audiobits_b |= readbits(decoder, decoder->setinfo_sample_size - 16);
                    audiobits_b = SignExtend24(audiobits_b);

                    decoder->outputsamples_buffer_a[i] = audiobits_a;
                    decoder->outputsamples_buffer_b[i] = audiobits_b;
                }
            }
            uncompressed_bytes = 0; // always 0 for uncompressed
            interlacing_shift = 0;
            interlacing_leftweight = 0;
        }

        switch(decoder->setinfo_sample_size)
        {
        case 16:
        {
            deinterlace_16(decoder->outputsamples_buffer_a,
                           decoder->outputsamples_buffer_b,
                           (int16_t*)outbuffer,
                           decoder->numchannels,
                           outputsamples,
                           interlacing_shift,
                           interlacing_leftweight);
            break;
        }
        case 24:
        {
            deinterlace_24(decoder->outputsamples_buffer_a,
                           decoder->outputsamples_buffer_b,
                           uncompressed_bytes,
                           decoder->uncompressed_bytes_buffer_a,
                           decoder->uncompressed_bytes_buffer_b,
                           (int16_t*)outbuffer,
                           decoder->numchannels,
                           outputsamples,
                           interlacing_shift,
                           interlacing_leftweight);
            break;
        }
        case 20:
        case 32:
            spdlog::debug("FIXME: unimplemented sample size {}", decoder->setinfo_sample_size);
            break;
        default:
            break;
        }

        break;
    }
    default:
        /* not an audio element of a stereo stream: play nothing rather than whatever is in outbuffer */
        *outputsize = 0;
        break;
    }
}

Decoder* CreateDecoder(int samplesize, int numchannels, int samplingRate, const vector<int>& fmtpList)
{
    if (fmtpList.size() < 11 || fmtpList[1] < 1)
    {
        return nullptr;
    }
    Decoder* newfile = (Decoder*)malloc(sizeof(Decoder));

    if (newfile)
    {
        memset(newfile, 0, sizeof(Decoder));

        newfile->samplesize = samplesize;
        newfile->numchannels = numchannels;
        newfile->bytespersample = (samplesize / 8) * numchannels;

        newfile->setinfo_max_samples_per_frame = fmtpList[1];
        newfile->setinfo_7a = fmtpList[2];
        newfile->setinfo_sample_size = SAMPLE_SIZE;
        newfile->setinfo_rice_historymult = fmtpList[4];
        newfile->setinfo_rice_initialhistory = fmtpList[5];
        newfile->setinfo_rice_kmodifier = fmtpList[6];
        newfile->setinfo_7f = fmtpList[7];
        newfile->setinfo_80 = fmtpList[8];
        newfile->setinfo_82 = fmtpList[9];
        newfile->setinfo_86 = fmtpList[10];
        newfile->setinfo_8a_rate = samplingRate;

        if (!allocate_buffers(newfile))
        {
            free(newfile);
            newfile = nullptr;
        }
    }
    return newfile;
}

void DestroyDecoder(Decoder* decoder) noexcept
{
    if (decoder)
    {
        deallocate_buffers(decoder);
        free(decoder);
    }
}
} // namespace alac

namespace
{
    constexpr size_t BYTES_PER_STEREO_SAMPLE = NUM_CHANNELS * sizeof(int16_t);

    class LegacyAlacDecoder final : public AlacDecoder
    {
    public:
        LegacyAlacDecoder(alac::Decoder* decoder, size_t frameBytes) noexcept
            : m_decoder{ decoder }
            , m_frameBytes{ frameBytes }
        {
            assert(m_decoder);
        }

        ~LegacyAlacDecoder() override
        {
            alac::DestroyDecoder(m_decoder);
        }

        size_t Decode(const uint8_t* in, size_t inSize, uint8_t* out, size_t outSize) noexcept override
        {
            // the decoder writes up to one full frame
            if (!in || inSize == 0 || outSize < m_frameBytes)
            {
                return 0;
            }
            int outputSize = 0;
            alac::DecodeFrame(m_decoder, in, inSize, out, &outputSize);

            if (outputSize <= 0 || static_cast<size_t>(outputSize) > m_frameBytes)
            {
                return 0;
            }
            return static_cast<size_t>(outputSize);
        }

        const char* GetName() const noexcept override
        {
            return "built-in";
        }

    private:
        alac::Decoder* const    m_decoder;
        const size_t            m_frameBytes;
    };

#ifdef SHAIRPORT_HAS_FFMPEG
    void PutBE32(uint8_t* p, uint32_t value) noexcept
    {
        p[0] = static_cast<uint8_t>(value >> 24);
        p[1] = static_cast<uint8_t>(value >> 16);
        p[2] = static_cast<uint8_t>(value >> 8);
        p[3] = static_cast<uint8_t>(value);
    }

    void PutBE16(uint8_t* p, uint16_t value) noexcept
    {
        p[0] = static_cast<uint8_t>(value >> 8);
        p[1] = static_cast<uint8_t>(value);
    }

    // FFmpeg's ALAC decoder checks every frame against its bounds, so a hostile sender
    // can't make it read or write out of its buffers.
    class FfmpegAlacDecoder final : public AlacDecoder
    {
    public:
        FfmpegAlacDecoder() = default;
        FfmpegAlacDecoder(const FfmpegAlacDecoder&) = delete;
        FfmpegAlacDecoder& operator=(const FfmpegAlacDecoder&) = delete;

        ~FfmpegAlacDecoder() override
        {
            av_frame_free(&m_frame);
            av_packet_free(&m_packet);
            avcodec_free_context(&m_ctx);
        }

        bool Open(const vector<int>& fmtp) noexcept
        {
            const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_ALAC);

            if (!codec)
            {
                return false;
            }
            m_ctx       = avcodec_alloc_context3(codec);
            m_packet    = av_packet_alloc();
            m_frame     = av_frame_alloc();

            if (!m_ctx || !m_packet || !m_frame)
            {
                return false;
            }
            // the "magic cookie" (ALACSpecificConfig) an .m4a file would carry, built from the fmtp values
            constexpr int cookieSize = 36;

            m_ctx->extradata = static_cast<uint8_t*>(av_mallocz(cookieSize + AV_INPUT_BUFFER_PADDING_SIZE));

            if (!m_ctx->extradata)
            {
                return false;
            }
            m_ctx->extradata_size = cookieSize;

            uint8_t* cookie = m_ctx->extradata;

            PutBE32(cookie, cookieSize);
            memcpy(cookie + 4, "alac", 4);
            // cookie[8..11]: version and flags stay 0
            PutBE32(cookie + 12, static_cast<uint32_t>(fmtp[1]));    // frameLength
            cookie[16] = static_cast<uint8_t>(fmtp[2]);              // compatibleVersion
            cookie[17] = static_cast<uint8_t>(fmtp[3]);              // bitDepth
            cookie[18] = static_cast<uint8_t>(fmtp[4]);              // pb: rice history mult
            cookie[19] = static_cast<uint8_t>(fmtp[5]);              // mb: rice initial history
            cookie[20] = static_cast<uint8_t>(fmtp[6]);              // kb: rice limit
            cookie[21] = static_cast<uint8_t>(fmtp[7]);              // numChannels
            PutBE16(cookie + 22, static_cast<uint16_t>(fmtp[8]));    // maxRun
            PutBE32(cookie + 24, static_cast<uint32_t>(fmtp[9]));    // maxFrameBytes
            PutBE32(cookie + 28, static_cast<uint32_t>(fmtp[10]));   // avgBitRate
            PutBE32(cookie + 32, static_cast<uint32_t>(fmtp[11]));   // sampleRate

            m_ctx->sample_rate = fmtp[11];

            const int ret = avcodec_open2(m_ctx, codec, nullptr);

            if (ret < 0)
            {
                spdlog::error("failed to open the FFmpeg ALAC decoder: {}", ErrorText(ret));
                return false;
            }
            return true;
        }

        size_t Decode(const uint8_t* in, size_t inSize, uint8_t* out, size_t outSize) noexcept override
        {
            if (!in || inSize == 0 || inSize > static_cast<size_t>(INT_MAX - AV_INPUT_BUFFER_PADDING_SIZE))
            {
                return 0;
            }
            av_packet_unref(m_packet);

            // av_new_packet zeroes the padding FFmpeg's bit reader may touch behind the frame
            if (av_new_packet(m_packet, static_cast<int>(inSize)) < 0)
            {
                return 0;
            }
            memcpy(m_packet->data, in, inSize);

            int ret = avcodec_send_packet(m_ctx, m_packet);
            av_packet_unref(m_packet);

            if (ret < 0)
            {
                ReportError(ret);
                return 0;
            }
            size_t written = 0;

            while ((ret = avcodec_receive_frame(m_ctx, m_frame)) >= 0)
            {
                written += CopyFrame(out + written, outSize - written);
                av_frame_unref(m_frame);
            }
            if (ret != AVERROR(EAGAIN) && ret != AVERROR_EOF)
            {
                ReportError(ret);
            }
            return written;
        }

        const char* GetName() const noexcept override
        {
            return "FFmpeg";
        }

    private:
        static string ErrorText(int err)
        {
            char text[AV_ERROR_MAX_STRING_SIZE] = { 0 };
            av_strerror(err, text, sizeof(text));
            return text;
        }

        void ReportError(int err) noexcept
        {
            // a sender out of range produces a burst of broken frames: don't flood the log
            if (m_errors++ % 1000 == 0)
            {
                try
                {
                    spdlog::warn("ALAC frame could not be decoded ({} so far): {}", m_errors, ErrorText(err));
                }
                catch (...)
                {
                }
            }
        }

        int FrameChannels() const noexcept
        {
#ifdef ALAC_HAS_CH_LAYOUT
            return m_frame->ch_layout.nb_channels;
#else
            return m_frame->channels;
#endif
        }

        // converts the decoded frame to interleaved 16-bit stereo, never writing more than outSize bytes
        size_t CopyFrame(uint8_t* out, size_t outSize) noexcept
        {
            if (FrameChannels() != NUM_CHANNELS || m_frame->nb_samples <= 0)
            {
                return 0;
            }
            const size_t samples = min(static_cast<size_t>(m_frame->nb_samples), outSize / BYTES_PER_STEREO_SAMPLE);
            int16_t* dst = reinterpret_cast<int16_t*>(out);

            switch (m_frame->format)
            {
            case AV_SAMPLE_FMT_S16P:
            {
                const int16_t* left  = reinterpret_cast<const int16_t*>(m_frame->extended_data[0]);
                const int16_t* right = reinterpret_cast<const int16_t*>(m_frame->extended_data[1]);

                for (size_t i = 0; i < samples; ++i)
                {
                    *dst++ = left[i];
                    *dst++ = right[i];
                }
                break;
            }
            case AV_SAMPLE_FMT_S16:
            {
                memcpy(out, m_frame->data[0], samples * BYTES_PER_STEREO_SAMPLE);
                break;
            }
            case AV_SAMPLE_FMT_S32P:
            {
                // 20/24/32-bit streams: FFmpeg left-aligns the samples, keep the upper 16 bits
                const int32_t* left  = reinterpret_cast<const int32_t*>(m_frame->extended_data[0]);
                const int32_t* right = reinterpret_cast<const int32_t*>(m_frame->extended_data[1]);

                for (size_t i = 0; i < samples; ++i)
                {
                    *dst++ = static_cast<int16_t>(left[i] >> 16);
                    *dst++ = static_cast<int16_t>(right[i] >> 16);
                }
                break;
            }
            default:
                return 0;
            }
            return samples * BYTES_PER_STEREO_SAMPLE;
        }

        AVCodecContext*     m_ctx{ nullptr };
        AVPacket*           m_packet{ nullptr };
        AVFrame*            m_frame{ nullptr };
        uint64_t            m_errors{ 0 };
    };
#endif
}

unique_ptr<AlacDecoder> AlacDecoder::Create(const vector<int>& fmtp, Backend backend)
{
    // the caller validated the values, these checks only keep the decoders' buffers safe
    if (fmtp.size() != 12 || fmtp[1] < 1 || fmtp[1] > 4096 || fmtp[3] != SAMPLE_SIZE || fmtp[7] != NUM_CHANNELS)
    {
        return nullptr;
    }
#ifdef SHAIRPORT_HAS_FFMPEG
    if (backend != Backend::Legacy)
    {
        auto decoder = make_unique<FfmpegAlacDecoder>();

        if (decoder->Open(fmtp))
        {
            return decoder;
        }
        if (backend == Backend::FFmpeg)
        {
            return nullptr;
        }
        spdlog::warn("FFmpeg ALAC decoder not available, using the built-in decoder");
    }
#else
    if (backend == Backend::FFmpeg)
    {
        return nullptr;
    }
#endif
    alac::Decoder* decoder = alac::CreateDecoder(SAMPLE_SIZE, NUM_CHANNELS, fmtp[11], fmtp);

    if (!decoder)
    {
        return nullptr;
    }
    return make_unique<LegacyAlacDecoder>(decoder, static_cast<size_t>(fmtp[1]) * BYTES_PER_STEREO_SAMPLE);
}
