#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cerrno>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "../../src/simulation_jit.hpp"
#include "simplexc_blob.hpp"

namespace {
constexpr std::streamoff maxInputSize = 16'000'000;
constexpr std::streamoff maxBlobSize = 64 << 20;
constexpr auto usage = "Usage: tc-jit-opt <input.bin> <entry-offset> <new-output.bin>\n"
                       "       tc-jit-opt --simplexc <blob.bin> <blob.offsets> <new-output.bin>\n";

int64_t parseEntry(const wchar_t* argument, size_t size) {
    const std::wstring_view text(argument);
    if (text.empty() || text.front() < L'0' || text.front() > L'9') {
        throw std::runtime_error("Entry must be a nonnegative decimal or hexadecimal offset");
    }
    const int base = text.rfind(L"0x", 0) == 0 || text.rfind(L"0X", 0) == 0 ? 16 : 10;
    wchar_t* end = nullptr;
    errno = 0;
    const auto entry = std::wcstoull(argument, &end, base);
    if (errno == ERANGE || *end != L'\0' || entry >= size) {
        throw std::runtime_error("Entry must be a valid byte offset within the input");
    }
    return static_cast<int64_t>(entry);
}

std::vector<uint8_t> readCode(const wchar_t* path, std::streamoff limit) {
    std::ifstream file(std::filesystem::path(path), std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Could not open input file");
    const auto size = file.tellg();
    if (size <= 0 || size > limit) {
        throw std::runtime_error("Input must contain between 1 and " + std::to_string(limit) + " bytes");
    }
    std::vector<uint8_t> code(static_cast<size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(code.data()), size)) {
        throw std::runtime_error("Could not read input file");
    }
    return code;
}

void writeNewFile(const wchar_t* path, const std::vector<uint8_t>& code) {
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS) {
            throw std::runtime_error("Output file already exists");
        }
        throw std::system_error(static_cast<int>(error), std::system_category(),
                                "Could not create output file");
    }
    DWORD written = 0;
    const bool complete = WriteFile(file, code.data(), static_cast<DWORD>(code.size()),
                                    &written, nullptr) && written == code.size();
    const bool closed = CloseHandle(file);
    if (!complete || !closed) {
        if (!DeleteFileW(path)) throw std::runtime_error("Could not write or remove incomplete output file");
        throw std::runtime_error("Could not write output file");
    }
}

void report(bool optimized, int64_t entry, size_t inputSize, size_t outputSize) {
    std::cout << "status=" << (optimized ? "optimized" : "unchanged") << " entry=" << entry
              << " input_bytes=" << inputSize << " output_bytes=" << outputSize << '\n';
}
} // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc == 2 && std::wstring_view(argv[1]) == L"--help") {
        std::cout << usage << "Raw mode accepts decimal or 0x-prefixed entry offsets.\n"
                             "simplexc mode reads the original blob and its --offsets-out JSON.\n";
        return 0;
    }
    const bool simplexc = argc >= 2 && std::wstring_view(argv[1]) == L"--simplexc";
    if (argc != (simplexc ? 5 : 4)) {
        std::cerr << usage;
        return 2;
    }
    try {
        if (simplexc) {
            auto blob = readCode(argv[2], maxBlobSize);
            const auto layout = simplexc_blob::readLayout(argv[3], blob);
            const auto changed = simplexc_blob::optimize(blob, layout);
            writeNewFile(argv[4], blob);
            report(changed.value_or(0) != 0, static_cast<int64_t>(layout.entry), blob.size(), blob.size());
            if (changed) std::cout << "rewritten_regions=" << *changed << '\n';
            else std::cout << "reason=unsupported_control_flow_or_encoding\n";
            return 0;
        }
        const auto input = readCode(argv[1], maxInputSize);
        const auto entry = parseEntry(argv[2], input.size());
        const auto result = tc::simulation_jit::optimize(input.data(), input.size(), entry);
        const bool optimized = !result.code.empty();
        const auto& output = optimized ? result.code : input;
        writeNewFile(argv[3], output);
        report(optimized, optimized ? result.entry : entry, input.size(), output.size());
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "tc-jit-opt: " << error.what() << '\n';
        return 1;
    }
}
