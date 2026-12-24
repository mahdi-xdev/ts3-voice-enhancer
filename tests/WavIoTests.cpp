#include "cli/WavIo.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ts3ve::wav;

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

void WriteU16Le(std::vector<unsigned char>& buf, std::uint16_t v) {
    buf.push_back(static_cast<unsigned char>(v & 0xFFu));
    buf.push_back(static_cast<unsigned char>((v >> 8) & 0xFFu));
}

void WriteU32Le(std::vector<unsigned char>& buf, std::uint32_t v) {
    buf.push_back(static_cast<unsigned char>(v & 0xFFu));
    buf.push_back(static_cast<unsigned char>((v >> 8) & 0xFFu));
    buf.push_back(static_cast<unsigned char>((v >> 16) & 0xFFu));
    buf.push_back(static_cast<unsigned char>((v >> 24) & 0xFFu));
}

void AppendFourCc(std::vector<unsigned char>& buf, const char cc[4]) {
    buf.insert(buf.end(), reinterpret_cast<const unsigned char*>(cc),
               reinterpret_cast<const unsigned char*>(cc) + 4);
}

void TestUnicodePathRoundTrip() {
    const auto tempDir = std::filesystem::temp_directory_path() / L"ts3ve_wav_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);

    // UTF-8 path containing Persian characters to verify Windows UTF-8 -> UTF-16 path handling.
    const std::string dirUtf8 = tempDir.u8string();
    const std::string wavPathUtf8 = dirUtf8 + "/تست_صدا_استودیو.wav";

    WavData src;
    src.sampleRate = 48000;
    src.channels = 2;
    src.samples = { -12000, 12000, -4000, 4000, 0, 0, 32767, -32768 };

    std::string err;
    Check(WriteWavPcm16(wavPathUtf8, src, &err), "WriteWavPcm16 with Persian UTF-8 filename should succeed");

    WavData loaded;
    Check(ReadWavPcm16(wavPathUtf8, loaded, &err), "ReadWavPcm16 with Persian UTF-8 filename should succeed");
    Check(loaded.sampleRate == 48000 && loaded.channels == 2, "Loaded WAV metadata must match");
    Check(loaded.samples == src.samples, "Loaded WAV PCM16 samples must round-trip bit-identically");

    // Odd-byte-sized JUNK metadata chunk + word-alignment pad byte before data chunk.
    const auto paddedFile = tempDir / L"padded_chunks.wav";
    {
        std::vector<unsigned char> raw;
        AppendFourCc(raw, "RIFF");
        WriteU32Le(raw, 4 + (8 + 16) + (8 + 3 + 1) + (8 + 4));
        AppendFourCc(raw, "WAVE");

        AppendFourCc(raw, "fmt ");
        WriteU32Le(raw, 16);
        WriteU16Le(raw, 1);     // PCM
        WriteU16Le(raw, 1);     // mono
        WriteU32Le(raw, 48000); // sampleRate
        WriteU32Le(raw, 96000); // byteRate
        WriteU16Le(raw, 2);     // blockAlign
        WriteU16Le(raw, 16);    // bitsPerSample

        AppendFourCc(raw, "JUNK");
        WriteU32Le(raw, 3); // odd chunk length -> followed by 1 pad byte
        raw.push_back('A');
        raw.push_back('B');
        raw.push_back('C');
        raw.push_back(0);   // RIFF word-alignment pad byte

        AppendFourCc(raw, "data");
        WriteU32Le(raw, 4);
        WriteU16Le(raw, static_cast<std::uint16_t>(1234));
        WriteU16Le(raw, static_cast<std::uint16_t>(-1234));

        std::ofstream f(paddedFile, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    }
    WavData paddedLoaded;
    Check(ReadWavPcm16(paddedFile.u8string(), paddedLoaded, &err), "WAV with odd-sized metadata chunk should parse");
    Check(paddedLoaded.samples.size() == 2 && paddedLoaded.samples[0] == 1234 && paddedLoaded.samples[1] == -1234,
          "Samples after odd-sized padded metadata chunk must match");

    std::filesystem::remove_all(tempDir, ec);
}

void TestCorruptAndMisalignedWavRejection() {
    const auto tempDir = std::filesystem::temp_directory_path() / L"ts3ve_wav_corrupt_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);

    // 1. Oversized data chunk claiming 64 MB inside a 48-byte file.
    const auto oversizedPath = tempDir / L"oversized.wav";
    {
        std::vector<unsigned char> raw;
        AppendFourCc(raw, "RIFF");
        WriteU32Le(raw, 36);
        AppendFourCc(raw, "WAVE");
        AppendFourCc(raw, "fmt ");
        WriteU32Le(raw, 16);
        WriteU16Le(raw, 1);
        WriteU16Le(raw, 1);
        WriteU32Le(raw, 48000);
        WriteU32Le(raw, 96000);
        WriteU16Le(raw, 2);
        WriteU16Le(raw, 16);
        AppendFourCc(raw, "data");
        WriteU32Le(raw, 64u * 1024u * 1024u); // claims 64 MB, actual 4 bytes
        WriteU32Le(raw, 0);

        std::ofstream f(oversizedPath, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    }
    WavData out;
    std::string err;
    Check(!ReadWavPcm16(oversizedPath.u8string(), out, &err), "Oversized WAV chunk must be rejected before allocation");

    // 2. Stereo WAV with 3 samples (6 bytes) -> misaligned multi-channel frame must fail both read and write.
    const auto misalignedPath = tempDir / L"misaligned.wav";
    {
        std::vector<unsigned char> raw;
        AppendFourCc(raw, "RIFF");
        WriteU32Le(raw, 42);
        AppendFourCc(raw, "WAVE");
        AppendFourCc(raw, "fmt ");
        WriteU32Le(raw, 16);
        WriteU16Le(raw, 1);
        WriteU16Le(raw, 2); // stereo!
        WriteU32Le(raw, 48000);
        WriteU32Le(raw, 192000);
        WriteU16Le(raw, 4);
        WriteU16Le(raw, 16);
        AppendFourCc(raw, "data");
        WriteU32Le(raw, 6); // 3 int16 samples -> not divisible by 2 channels
        WriteU16Le(raw, 100);
        WriteU16Le(raw, 200);
        WriteU16Le(raw, 300);

        std::ofstream f(misalignedPath, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    }
    Check(!ReadWavPcm16(misalignedPath.u8string(), out, &err), "Misaligned stereo WAV data chunk must be rejected");

    WavData badWrite;
    badWrite.sampleRate = 48000;
    badWrite.channels = 2;
    badWrite.samples = { 1, 2, 3 };
    Check(!WriteWavPcm16((tempDir / L"bad_out.wav").u8string(), badWrite, &err),
          "WriteWavPcm16 must reject sample count not divisible by channels");

    std::filesystem::remove_all(tempDir, ec);
}

} // namespace

int main() {
    TestUnicodePathRoundTrip();
    TestCorruptAndMisalignedWavRejection();

    if (g_failures == 0) {
        std::printf("ALL WAV I/O TESTS PASSED.\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "%d WAV I/O TEST(S) FAILED.\n", g_failures);
    return EXIT_FAILURE;
}
