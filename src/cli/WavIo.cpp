#include "cli/WavIo.h"

#if defined(_WIN32)
#include <Windows.h>
#endif

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

namespace ts3ve::wav {

namespace {

std::filesystem::path ToFsPath(const std::string& utf8Path) {
#if defined(_WIN32)
    if (utf8Path.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8Path.data(), static_cast<int>(utf8Path.size()), nullptr, 0);
    if (needed <= 0) {
        return std::filesystem::path(utf8Path);
    }
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8Path.data(), static_cast<int>(utf8Path.size()), wide.data(), needed);
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(utf8Path);
#endif
}

std::uint16_t ReadU16(const unsigned char* p) noexcept {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t ReadU32(const unsigned char* p) noexcept {
    return static_cast<std::uint32_t>(p[0])
        | (static_cast<std::uint32_t>(p[1]) << 8)
        | (static_cast<std::uint32_t>(p[2]) << 16)
        | (static_cast<std::uint32_t>(p[3]) << 24);
}

void WriteU16(std::ofstream& out, std::uint16_t v) {
    unsigned char b[2] = {
        static_cast<unsigned char>(v & 0xFFu),
        static_cast<unsigned char>((v >> 8) & 0xFFu)
    };
    out.write(reinterpret_cast<const char*>(b), 2);
}

void WriteU32(std::ofstream& out, std::uint32_t v) {
    unsigned char b[4] = {
        static_cast<unsigned char>(v & 0xFFu),
        static_cast<unsigned char>((v >> 8) & 0xFFu),
        static_cast<unsigned char>((v >> 16) & 0xFFu),
        static_cast<unsigned char>((v >> 24) & 0xFFu)
    };
    out.write(reinterpret_cast<const char*>(b), 4);
}

} // namespace

bool ReadWavPcm16(const std::string& path, WavData& out, std::string* outError) {
    out = WavData{};
    std::error_code ec;
    const auto fsPath = ToFsPath(path);
    const auto totalFileSize = std::filesystem::file_size(fsPath, ec);
    if (ec) {
        if (outError) *outError = "Cannot access input WAV file.";
        return false;
    }

    std::ifstream file(fsPath, std::ios::binary);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open input WAV file.";
        return false;
    }

    unsigned char riffHeader[12]{};
    if (!file.read(reinterpret_cast<char*>(riffHeader), 12)) {
        if (outError) *outError = "File is too small to be a WAV file.";
        return false;
    }
    if (std::memcmp(riffHeader, "RIFF", 4) != 0 || std::memcmp(riffHeader + 8, "WAVE", 4) != 0) {
        if (outError) *outError = "Missing RIFF/WAVE header.";
        return false;
    }

    bool hasFmt = false;
    bool hasData = false;
    std::uint16_t audioFormat = 0;
    std::uint16_t bitsPerSample = 0;

    while (file.good()) {
        unsigned char chunkHdr[8]{};
        if (!file.read(reinterpret_cast<char*>(chunkHdr), 8)) {
            break;
        }
        const std::uint32_t chunkSize = ReadU32(chunkHdr + 4);
        const auto curPos = file.tellg();
        if (curPos < 0 || static_cast<std::uintmax_t>(curPos) + chunkSize > totalFileSize) {
            if (outError) *outError = "Corrupt WAV chunk exceeds file size.";
            return false;
        }

        if (std::memcmp(chunkHdr, "fmt ", 4) == 0) {
            if (chunkSize < 16 || chunkSize > 4096) {
                if (outError) *outError = "Invalid fmt chunk size.";
                return false;
            }
            std::vector<unsigned char> fmt(chunkSize);
            if (!file.read(reinterpret_cast<char*>(fmt.data()), static_cast<std::streamsize>(chunkSize))) {
                if (outError) *outError = "Truncated fmt chunk.";
                return false;
            }
            audioFormat = ReadU16(fmt.data());
            out.channels = ReadU16(fmt.data() + 2);
            out.sampleRate = ReadU32(fmt.data() + 4);
            bitsPerSample = ReadU16(fmt.data() + 14);
            hasFmt = true;
        } else if (std::memcmp(chunkHdr, "data", 4) == 0) {
            if (chunkSize % 2 != 0 || chunkSize > 256u * 1024u * 1024u) {
                if (outError) *outError = "Unsupported data chunk size.";
                return false;
            }
            out.samples.resize(chunkSize / 2);
            if (chunkSize > 0 && !file.read(reinterpret_cast<char*>(out.samples.data()), static_cast<std::streamsize>(chunkSize))) {
                if (outError) *outError = "Truncated audio data chunk.";
                return false;
            }
            hasData = true;
        } else {
            file.seekg(static_cast<std::streamoff>(chunkSize), std::ios::cur);
            if (file.fail()) {
                if (outError) *outError = "Failed skipping WAV metadata chunk.";
                return false;
            }
        }

        // RIFF chunks are word-aligned (2-byte boundary).
        if ((chunkSize & 1u) != 0u) {
            const auto afterPos = file.tellg();
            if (afterPos >= 0 && static_cast<std::uintmax_t>(afterPos) < totalFileSize) {
                file.seekg(1, std::ios::cur);
            }
        }
    }

    if (!hasFmt || !hasData) {
        if (outError) *outError = "WAV file missing fmt or data chunk.";
        return false;
    }
    if (audioFormat != 1 || bitsPerSample != 16) {
        if (outError) *outError = "Only uncompressed 16-bit PCM WAV files are supported.";
        return false;
    }
    if (out.channels == 0 || out.channels > 8 || out.sampleRate < 8000 || out.sampleRate > 192000) {
        if (outError) *outError = "Unsupported channel count or sample rate.";
        return false;
    }
    if (out.samples.size() % out.channels != 0) {
        if (outError) *outError = "WAV data chunk is not aligned to whole multi-channel frames.";
        return false;
    }
    return true;
}

bool WriteWavPcm16(const std::string& path, const WavData& data, std::string* outError) {
    if (data.channels == 0 || data.channels > 8 || data.sampleRate == 0) {
        if (outError) *outError = "Invalid WAV format metadata.";
        return false;
    }
    constexpr std::size_t kMaxSamples = 128u * 1024u * 1024u;
    if (data.samples.size() > kMaxSamples || data.samples.size() % data.channels != 0) {
        if (outError) *outError = "WAV buffer size exceeds limit or is misaligned.";
        return false;
    }

    std::ofstream file(ToFsPath(path), std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open output WAV file for writing.";
        return false;
    }

    const std::uint32_t dataBytes = static_cast<std::uint32_t>(data.samples.size() * sizeof(std::int16_t));
    const std::uint32_t byteRate = data.sampleRate * data.channels * 2u;
    const std::uint16_t blockAlign = static_cast<std::uint16_t>(data.channels * 2u);

    file.write("RIFF", 4);
    WriteU32(file, 36u + dataBytes);
    file.write("WAVE", 4);

    file.write("fmt ", 4);
    WriteU32(file, 16u);
    WriteU16(file, 1u); // PCM
    WriteU16(file, data.channels);
    WriteU32(file, data.sampleRate);
    WriteU32(file, byteRate);
    WriteU16(file, blockAlign);
    WriteU16(file, 16u); // bits per sample

    file.write("data", 4);
    WriteU32(file, dataBytes);
    if (dataBytes > 0) {
        file.write(reinterpret_cast<const char*>(data.samples.data()), static_cast<std::streamsize>(dataBytes));
    }

    if (!file.good()) {
        if (outError) *outError = "Write error while saving output WAV.";
        return false;
    }
    return true;
}

} // namespace ts3ve::wav
