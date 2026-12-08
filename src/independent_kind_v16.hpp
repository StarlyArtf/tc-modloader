#pragma once

#include "independent_kind_save.hpp"
#include "snappy_raw.hpp"

namespace tc::independent_kinds {

namespace v16_detail {

class Reader {
public:
    explicit Reader(const std::vector<unsigned char>& bytes) : bytes_(bytes) {}

    uint64_t number(size_t width) {
        const size_t start = offset_;
        skip(width);
        uint64_t value = 0;
        for (size_t index = 0; index < width; ++index) {
            value |= static_cast<uint64_t>(bytes_[start + index]) << (8 * index);
        }
        return value;
    }

    void skip(size_t count) {
        if (count > remaining()) throw std::runtime_error("Truncated v16 circuit");
        offset_ += count;
    }

    void string() { skip(static_cast<size_t>(number(2))); }

    size_t count(size_t minimumRecordSize) {
        const auto count = number(8);
        if (count > remaining() / minimumRecordSize) {
            throw std::runtime_error("Invalid v16 circuit record count");
        }
        return static_cast<size_t>(count);
    }

    size_t remaining() const { return bytes_.size() - offset_; }
    size_t offset() const { return offset_; }

private:
    const std::vector<unsigned char>& bytes_;
    size_t offset_ = 0;
};

inline uint16_t component(Reader& reader) {
    const auto kind = static_cast<uint16_t>(reader.number(2));
    reader.skip(4 + 1 + 8); // position, flags, instance ID
    reader.string(); // name
    reader.string(); // second component string added after v14
    reader.skip(static_cast<size_t>(reader.number(2)) * 8); // settings values
    reader.skip(8 + 2 + 8 + 1 + 16 + 1 + 1); // data, width, flags and initialization
    const auto subcomponents = reader.number(2);
    for (uint64_t index = 0; index < subcomponents; ++index) {
        reader.skip(16); // parent and child IDs
        reader.string();
        reader.skip(16); // mode and bit width
    }
    const auto settings = reader.number(2);
    for (uint64_t index = 0; index < settings; ++index) {
        reader.string();
        reader.string();
    }
    if (kind == 0x4e) {
        reader.skip(8); // custom prototype ID
        reader.skip(static_cast<size_t>(reader.number(2)) * 16); // custom tail
    }
    return kind;
}

struct Record {
    uint16_t kind;
    size_t offset;
};

inline std::vector<Record> inspect(const std::string& bytes, std::vector<unsigned char>& raw) {
    constexpr size_t maxCircuitBytes = 32u << 20;
    if (bytes.empty() || bytes.front() != 16 || bytes.size() > maxCircuitBytes) {
        throw std::runtime_error("Expected a v16 circuit within the supported size");
    }
    if (!snappy_raw::decode(reinterpret_cast<const unsigned char*>(bytes.data()) + 1,
                            bytes.size() - 1, maxCircuitBytes, raw, true)) {
        throw std::runtime_error("Cannot decompress v16 circuit");
    }
    Reader reader(raw);
    const auto palette = reader.number(8);
    reader.skip(4 + 8 + 8 + 1 + 8);
    reader.skip(static_cast<size_t>(reader.number(2)) * 8); // header IDs
    reader.string();
    reader.skip(1 + 2);
    reader.string(); // length-prefixed header bytes
    reader.string();
    if (palette) reader.skip(512);

    const auto components = reader.count(62);
    std::vector<Record> kinds;
    kinds.reserve(components);
    for (size_t index = 0; index < components; ++index) {
        const auto offset = reader.offset();
        kinds.push_back({component(reader), offset});
    }
    const auto wires = reader.count(9);
    for (size_t index = 0; index < wires; ++index) {
        reader.skip(1);
        reader.string();
        reader.skip(4);
        while (reader.number(2) & 0x1fff) {}
    }
    if (reader.remaining()) throw std::runtime_error("Unexpected data at the end of v16 circuit");
    return kinds;
}

inline Registry::Handle resolveExtension(uint16_t kind, const std::vector<KindBinding>& bindings,
                                        const Registry& registry) {
    if (kind > kLastKind) throw std::runtime_error("Unsupported v16 kind " + std::to_string(kind));
    const auto binding = std::find_if(bindings.begin(), bindings.end(),
        [kind](const KindBinding& item) { return item.savedKind == kind; });
    if (binding == bindings.end()) {
        throw std::runtime_error("Missing Mod extension binding for kind " + std::to_string(kind));
    }
    const auto type = registry.find(binding->identity);
    if (!type) {
        throw std::runtime_error("Missing Mod component " + binding->identity.modId + " / " +
                                 std::to_string(binding->identity.localId));
    }
    return type;
}

// The temporary input is consumed by the native v16 parser in this process.
// A single Snappy literal preserves every field except the selected kinds.
inline std::string literalCircuit(const std::vector<unsigned char>& raw) {
    std::string result(1, 16);
    auto remaining = raw.size();
    while (remaining >= 128) {
        result.push_back(static_cast<char>((remaining & 127) | 128));
        remaining >>= 7;
    }
    result.push_back(static_cast<char>(remaining));
    auto length = raw.size() - 1;
    if (length < 60) {
        result.push_back(static_cast<char>(length << 2));
    } else {
        unsigned lengthBytes = 1;
        for (auto high = length >> 8; high; high >>= 8) ++lengthBytes;
        result.push_back(static_cast<char>((59 + lengthBytes) << 2));
        for (unsigned index = 0; index < lengthBytes; ++index) {
            result.push_back(static_cast<char>(length & 255));
            length >>= 8;
        }
    }
    result.append(reinterpret_cast<const char*>(raw.data()), raw.size());
    return result;
}

} // namespace v16_detail

inline std::vector<uint16_t> v16Kinds(const std::string& bytes) {
    std::vector<unsigned char> raw;
    const auto records = v16_detail::inspect(bytes, raw);
    std::vector<uint16_t> kinds;
    kinds.reserve(records.size());
    for (const auto& record : records) kinds.push_back(record.kind);
    return kinds;
}

inline uint8_t resolveSavedKind(uint16_t kind, const std::vector<KindBinding>& bindings,
                                const Registry& registry) {
    if (kind < kFirstKind) return static_cast<uint8_t>(kind);
    return v16_detail::resolveExtension(kind, bindings, registry)->kind;
}

struct V16KindRewrite {
    size_t index;
    uint8_t prototype;
    uint8_t kind;
};

struct PreparedV16Load {
    std::string nativeInput;
    size_t componentCount = 0;
    std::vector<V16KindRewrite> rewrites;
};

inline PreparedV16Load prepareV16Load(const std::string& bytes,
                                      const std::vector<KindBinding>& bindings,
                                      const Registry& registry) {
    std::vector<unsigned char> raw;
    const auto records = v16_detail::inspect(bytes, raw);
    PreparedV16Load result;
    result.componentCount = records.size();
    for (size_t index = 0; index < records.size(); ++index) {
        const auto& record = records[index];
        if (record.kind < kFirstKind) continue;
        const auto type = v16_detail::resolveExtension(record.kind, bindings, registry);
        const auto prototype = type->definition.prototypeKind;
        raw[record.offset] = prototype;
        raw[record.offset + 1] = 0;
        result.rewrites.push_back({index, prototype, type->kind});
    }
    if (!result.rewrites.empty()) result.nativeInput = v16_detail::literalCircuit(raw);
    return result;
}

inline void restoreV16Kinds(const PreparedV16Load& prepared, unsigned char* records,
                            size_t count, size_t stride) {
    if (!records || count != prepared.componentCount || !stride || count > SIZE_MAX / stride) {
        throw std::runtime_error("Game v16 parser returned an unexpected component array");
    }
    for (const auto& rewrite : prepared.rewrites) {
        if (rewrite.index >= count || records[stride * rewrite.index] != rewrite.prototype) {
            throw std::runtime_error("Game v16 parser returned an unexpected prototype kind");
        }
    }
    for (const auto& rewrite : prepared.rewrites) records[stride * rewrite.index] = rewrite.kind;
}

inline std::vector<uint8_t> resolveV16Kinds(const std::string& bytes,
                                         const std::vector<KindBinding>& bindings,
                                         const Registry& registry) {
    const auto stored = v16Kinds(bytes);
    std::vector<uint8_t> resolved;
    resolved.reserve(stored.size());
    for (const auto kind : stored) {
        resolved.push_back(resolveSavedKind(kind, bindings, registry));
    }
    return resolved;
}

struct V16Circuit {
    std::string bytes;
    std::vector<uint8_t> kinds;
};

inline V16Circuit readV16Circuit(const fs::path& circuit, const Registry& registry) {
    const save_detail::CircuitLock lock(circuit);
    const save_detail::Paths paths(circuit);
    save_detail::recover(paths);
    auto bytes = read(circuit);
    const auto extension = save_detail::readIfExists(paths.bindings);
    const auto bindings = extension ? save_detail::decode(bytes, *extension) : std::vector<KindBinding>{};
    auto kinds = resolveV16Kinds(bytes, bindings, registry);
    return {std::move(bytes), std::move(kinds)};
}

inline void writeV16Circuit(const fs::path& circuit, const std::string& bytes,
                             const Registry& registry) {
    const auto kinds = v16Kinds(bytes);
    std::set<uint16_t> unique(kinds.begin(), kinds.end());
    std::vector<KindBinding> bindings;
    for (const auto kind : unique) {
        if (kind < kFirstKind) continue;
        const auto type = kind <= kLastKind ? registry.find(static_cast<uint8_t>(kind)) : Registry::Handle{};
        if (!type) throw std::runtime_error("Cannot save unregistered v16 kind " + std::to_string(kind));
        bindings.push_back({type->kind, type->definition.identity});
    }
    writeCircuitPair(circuit, bytes, bindings);
}

} // namespace tc::independent_kinds
