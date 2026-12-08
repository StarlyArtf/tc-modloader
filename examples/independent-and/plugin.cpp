#include "tc_component_types.h"
#include <string>

extern "C" TC_MOD_EXPORT int tc_mod_load(const TCHost* host, TCPlugin* plugin) {
    if (!host || !plugin || host->api_version != TC_MOD_API_VERSION) return 1;
    tc::component_types::ApiV3 api{};
    if (!tc::component_types::tableV3(host, &api)) return 2;
    const tc::component_types::IndependentDefinition definition{
        sizeof(definition), TC_INDEPENDENT_KIND_DEFINITION_VERSION_1, 9,
        "Independent AND", "builtin/AND", 0, 0
    };
    uint32_t kind = 0;
    const int result = tc::component_types::registerIndependent(api, &definition, &kind);
    if (result != TC_COMPONENT_TYPES_OK) {
        const auto* error = tc::component_types::errorText(result);
        if (host->log) host->log(host->context, error);
        return 3;
    }
    const auto message = "Independent AND registered as kind " + std::to_string(kind);
    if (host->log) host->log(host->context, message.c_str());
    return 0;
}
