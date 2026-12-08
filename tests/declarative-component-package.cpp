#include "../src/core.hpp"
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const tc::Mod& find(const tc::Core& core, const std::string& id) {
    const auto match = std::find_if(core.mods.begin(), core.mods.end(),
        [&](const tc::Mod& mod) { return mod.id == id; });
    require(match != core.mods.end(), "fixture missing from scan");
    return *match;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) return 2;
    try {
        tc::Core core(argv[1]);
        core.scan();
        const auto& components = find(core, "components");
        require(components.error.empty(), components.error.c_str());
        require(components.files.empty() && components.native.empty(), "private files leaked into another payload");
        require(components.components.size() == 6, "missing private files");
        for (std::string name : {"first", "second"}) {
            for (std::string file : {"component.yaml", "sprite.png", "logic.si"}) {
                const auto path = name + "/" + file;
                require(components.components.at("components/" + path) == std::string("\0\xff", 2) + path,
                    "wrong private file bytes");
            }
        }
        require(find(core, "native").error.empty(), "native package was rejected");
        require(!find(core, "orphan").error.empty(), "native files accepted without entry");
        require(!find(core, "empty").error.empty(), "empty package was accepted");
        for (std::string id : {"resource1", "resource2"}) {
            require(find(core, id).error.empty() && find(core, id).files.size() == 1,
                "ordinary resource package was rejected");
        }

        core.apply({"components", "native", "resource1", "resource2"});
        require(core.enabled("components") && core.state.at("files").size() == 2,
            "components were not enabled independently of overlays");
        require(!tc::fs::exists(core.root / "components"), "component files written into the game");
        require(core.applied_package_matches(find(core, "components")), "applied digest did not match");

        tc::fs::copy_file(argv[2], core.root / "mods/components.mod", tc::fs::copy_options::overwrite_existing);
        core.scan();
        require(!core.applied_package_matches(find(core, "components")), "replacement matched the old digest");
        core.apply(core.enabled_set());
        require(core.applied_package_matches(find(core, "components")), "replacement not accepted on reapply");
        require(find(core, "components").components.at("components/second/logic.si") ==
            std::string("\0\xff", 2) + "second/logic.sichanged", "replacement bytes not retained");

        std::cout << "Declarative component packages passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
