#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Decodes the ALAC frames of an AirPlay 1 (RAOP) stream to interleaved 16-bit stereo PCM.
//
// The frames come straight from the network, so a decoder must treat every frame as hostile:
// it never reads past the input, never writes past the output and reports a broken frame
// by returning 0.
class AlacDecoder
{
public:
    enum class Backend
    {
        Auto,       // FFmpeg if it was built in, the built-in decoder otherwise
        FFmpeg,
        Legacy      // the built-in decoder by David Hammerton
    };

    // fmtp: the 12 values of the sender's "a=fmtp" line, already validated by the caller:
    // 96 <frameLength> <version> <bitDepth> <pb> <mb> <kb> <channels> <maxRun> <maxFrameBytes> <avgBitRate> <sampleRate>
    // Returns nullptr if the backend is not available or the parameters are not supported.
    static std::unique_ptr<AlacDecoder> Create(const std::vector<int>& fmtp, Backend backend = Backend::Auto);

    virtual ~AlacDecoder() = default;

    // Decodes one frame of inSize bytes and writes at most outSize bytes of PCM to out.
    // Returns the number of bytes written, 0 if the frame could not be decoded.
    virtual size_t Decode(const uint8_t* in, size_t inSize, uint8_t* out, size_t outSize) noexcept = 0;

    virtual const char* GetName() const noexcept = 0;
};
