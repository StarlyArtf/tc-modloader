#pragma once

#include "core.hpp"
#include "independent_kinds.hpp"
#include <optional>

namespace tc::independent_kinds {

struct KindBinding {
    uint8_t savedKind;
    KindIdentity identity;
};

namespace save_detail {

inline std::wstring conventionalPath(std::wstring path) {
    if (path.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + path.substr(8);
    if (path.size() > 6 && path.rfind(L"\\\\?\\", 0) == 0 && path[5] == L':') path.erase(0, 4);
    return path;
}

inline fs::path absolutePath(const fs::path& path) {
    const auto native = path.wstring();
    if (native.rfind(L"\\\\?\\", 0) != 0) return fs::absolute(path);
    // std::filesystem::absolute would reinterpret the prefix as a UNC share.
    const auto conventional = conventionalPath(native);
    return conventional.size() + 32 < MAX_PATH ? fs::path(conventional) : path;
}

struct Paths {
    fs::path circuit, bindings, transaction, oldCircuit, oldBindings, nextCircuit, nextBindings;

    explicit Paths(const fs::path& path)
        : circuit(absolutePath(path)), bindings(circuit), transaction(circuit), oldCircuit(circuit),
          oldBindings(circuit), nextCircuit(circuit), nextBindings(circuit) {
        bindings += L".tcmod.json";
        transaction += L".tcmod-transaction.json";
        oldCircuit += L".tcmod-old-circuit";
        oldBindings += L".tcmod-old-bindings";
        nextCircuit += L".tcmod-next-circuit";
        nextBindings += L".tcmod-next-bindings";
    }
};

// Serialize saves and recovery across game instances using the same circuit.
class CircuitLock {
public:
    explicit CircuitLock(const fs::path& path) {
        // The game passes extended Win32 paths. MinGW's weakly_canonical
        // cannot canonicalize their prefix, even for an existing file.
        const fs::path lockPath(conventionalPath(path.wstring()));
        std::error_code error;
        auto resolved = fs::weakly_canonical(lockPath, error);
        if (error) resolved = fs::absolute(lockPath).lexically_normal();
        auto canonical = resolved.wstring();
        if (!canonical.empty()) CharLowerBuffW(canonical.data(), static_cast<DWORD>(canonical.size()));
        const auto digest = hash(fs::path(canonical).u8string());
        const std::wstring name = L"Local\\tc-modloader-circuit-" +
                                  std::wstring(digest.begin(), digest.end());
        handle_ = CreateMutexW(nullptr, FALSE, name.c_str());
        if (handle_) {
            const auto result = WaitForSingleObject(handle_, 30000);
            if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED) return;
            CloseHandle(handle_);
        }
        throw std::runtime_error("Cannot lock circuit: " + path.u8string());
    }

    ~CircuitLock() {
        ReleaseMutex(handle_);
        CloseHandle(handle_);
    }

    CircuitLock(const CircuitLock&) = delete;
    CircuitLock& operator=(const CircuitLock&) = delete;

private:
    HANDLE handle_ = nullptr;
};

inline void validate(const std::vector<KindBinding>& bindings) {
    std::set<uint8_t> kinds;
    std::set<std::pair<std::string, uint64_t>> identities;
    for (const auto& binding : bindings) {
        if (binding.savedKind < kFirstKind) throw std::runtime_error("Invalid extension kind");
        if (!valid_id(binding.identity.modId)) throw std::runtime_error("Invalid extension Mod ID");
        if (!kinds.insert(binding.savedKind).second ||
            !identities.emplace(binding.identity.modId, binding.identity.localId).second) {
            throw std::runtime_error("Invalid extension bindings: duplicate kind or identity");
        }
    }
}

inline std::string encode(const std::string& circuit, const std::vector<KindBinding>& bindings) {
    validate(bindings);
    J entries = J::array();
    for (const auto& binding : bindings) {
        entries.push_back({{"kind", binding.savedKind}, {"mod_id", binding.identity.modId},
                           {"local_id", binding.identity.localId}});
    }
    return J{{"version", 1}, {"circuit_sha256", hash(circuit)}, {"bindings", entries}}.dump(2);
}

inline std::vector<KindBinding> decode(const std::string& circuit, const std::string& text) {
    try {
        const auto doc = J::parse(text);
        if (!doc.at("version").is_number_integer() || doc.at("version") != 1) {
            throw std::runtime_error("unsupported version");
        }
        if (doc.at("circuit_sha256").get<std::string>() != hash(circuit)) {
            throw std::runtime_error("circuit digest mismatch");
        }
        const auto& entries = doc.at("bindings");
        if (!entries.is_array() || entries.empty() || entries.size() > kLastKind - kFirstKind + 1) {
            throw std::runtime_error("invalid binding count");
        }
        std::vector<KindBinding> bindings;
        bindings.reserve(entries.size());
        for (const auto& entry : entries) {
            const auto& kind = entry.at("kind");
            const auto& local = entry.at("local_id");
            if (!kind.is_number_unsigned() || kind.get<uint64_t>() > kLastKind ||
                !local.is_number_unsigned()) {
                throw std::runtime_error("invalid kind or local ID");
            }
            bindings.push_back({kind.get<uint8_t>(), {entry.at("mod_id").get<std::string>(),
                                                      local.get<uint64_t>()}});
        }
        validate(bindings);
        return bindings;
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string("Mod extension file is invalid: ") + error.what());
    }
}

inline std::optional<std::string> readIfExists(const fs::path& path) {
    if (!fs::exists(path)) return std::nullopt;
    return read(path);
}

inline J digest(const std::optional<std::string>& bytes) {
    return bytes ? J(hash(*bytes)) : J(nullptr);
}

inline bool matches(const fs::path& path, const J& expected) {
    return digest(readIfExists(path)) == expected;
}

inline void replace(const fs::path& staging, const fs::path& path) {
    if (!MoveFileExW(staging.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        throw std::runtime_error("Cannot replace circuit file: " + path.u8string());
    }
}

inline void writeDurable(const fs::path& path, const std::string& bytes) {
    fs::create_directories(path.parent_path());
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Cannot stage circuit file: " + path.u8string());
    }
    DWORD written = 0;
    const bool ok = bytes.size() <= MAXDWORD &&
                    WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                    written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok) throw std::runtime_error("Cannot flush circuit file: " + path.u8string());
}

inline void stage(const fs::path& path, const std::optional<std::string>& bytes) {
    if (bytes) writeDurable(path, *bytes);
    else fs::remove(path);
}

inline void restore(const fs::path& path, const fs::path& backup, const fs::path& staging,
                    const J& previousDigest) {
    if (previousDigest.is_null()) {
        fs::remove(path);
    } else {
        writeDurable(staging, read(backup));
        replace(staging, path);
    }
}

inline void clearJournal(const Paths& paths) {
    fs::remove(paths.transaction);
    fs::remove(paths.oldCircuit);
    fs::remove(paths.oldBindings);
    fs::remove(paths.nextCircuit);
    fs::remove(paths.nextBindings);
}

inline void recover(const Paths& paths) {
    if (!fs::exists(paths.transaction)) return;
    const auto journal = J::parse(read(paths.transaction));
    if (!journal.at("version").is_number_integer() || journal.at("version") != 1) {
        throw std::runtime_error("Cannot recover circuit transaction: unknown journal version");
    }
    const auto& newCircuit = journal.at("new_circuit");
    const auto& newBindings = journal.at("new_bindings");
    if (matches(paths.circuit, newCircuit) && matches(paths.bindings, newBindings)) {
        clearJournal(paths);
        return;
    }
    const auto& oldCircuit = journal.at("old_circuit");
    const auto& oldBindings = journal.at("old_bindings");
    const bool circuitRestored = matches(paths.circuit, oldCircuit);
    const bool bindingsRestored = matches(paths.bindings, oldBindings);
    if ((!circuitRestored && !matches(paths.oldCircuit, oldCircuit)) ||
        (!bindingsRestored && !matches(paths.oldBindings, oldBindings))) {
        throw std::runtime_error("Cannot recover circuit transaction: backup digest mismatch");
    }
    if (!circuitRestored) restore(paths.circuit, paths.oldCircuit, paths.nextCircuit, oldCircuit);
    if (!bindingsRestored) restore(paths.bindings, paths.oldBindings, paths.nextBindings, oldBindings);
    clearJournal(paths);
}

} // namespace save_detail

inline void recoverCircuitPair(const fs::path& circuit) {
    const save_detail::CircuitLock lock(circuit);
    save_detail::recover(save_detail::Paths(circuit));
}

inline std::optional<std::vector<KindBinding>> readKindBindings(const fs::path& circuit,
                                                              const std::string& bytes) {
    const save_detail::CircuitLock lock(circuit);
    const auto bindings = save_detail::readIfExists(save_detail::Paths(circuit).bindings);
    if (!bindings) return std::nullopt;
    return save_detail::decode(bytes, *bindings);
}

inline void writeCircuitPair(const fs::path& circuit, const std::string& bytes,
                             const std::vector<KindBinding>& bindings) {
    using namespace save_detail;
    const CircuitLock lock(circuit);
    const Paths paths(circuit);
    recover(paths);
    const auto previousCircuit = readIfExists(paths.circuit);
    const auto previousBindings = readIfExists(paths.bindings);
    if (previousBindings) {
        if (!previousCircuit) throw std::runtime_error("Mod extension file has no matching circuit");
        decode(*previousCircuit, *previousBindings);
    }
    const std::optional<std::string> nextBindings = bindings.empty()
        ? std::nullopt : std::optional<std::string>(encode(bytes, bindings));
    const J journal{{"version", 1}, {"old_circuit", digest(previousCircuit)},
                    {"old_bindings", digest(previousBindings)}, {"new_circuit", hash(bytes)},
                    {"new_bindings", digest(nextBindings)}};
    auto journalStaging = paths.transaction;
    journalStaging += L".tmp";
    try {
        stage(paths.oldCircuit, previousCircuit);
        stage(paths.oldBindings, previousBindings);
        writeDurable(paths.nextCircuit, bytes);
        stage(paths.nextBindings, nextBindings);
        writeDurable(journalStaging, journal.dump());
        replace(journalStaging, paths.transaction);
    } catch (...) {
        clearJournal(paths);
        fs::remove(journalStaging);
        throw;
    }
    try {
        replace(paths.nextCircuit, paths.circuit);
        if (nextBindings) replace(paths.nextBindings, paths.bindings);
        else fs::remove(paths.bindings);
    } catch (...) {
        recover(paths);
        throw;
    }
    clearJournal(paths);
}

} // namespace tc::independent_kinds
