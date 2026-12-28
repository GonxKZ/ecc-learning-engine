#include <ecscope/ecs/dependency_resolver.hpp>

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace {

using ecscope::ecs::System;
using ecscope::ecs::SystemContext;
using ecscope::ecs::SystemPhase;
using ecscope::ecs::dependency::DependencyResolver;

class EmptySystem final : public System {
public:
    using System::System;
    void update(const SystemContext&) override {}
};

std::vector<std::string> names(const std::vector<System*>& systems) {
    std::vector<std::string> result;
    for (const System* system : systems) result.push_back(system->name());
    return result;
}

TEST(DependencyResolver, PutsEachSystemAfterTheOnesItDependsOn) {
    EmptySystem render("Render");
    EmptySystem input("Input");
    EmptySystem physics("Physics");
    physics.depends_on("Input");
    render.depends_on("Physics");
    DependencyResolver resolver;
    resolver.add_system(&render);
    resolver.add_system(&input);
    resolver.add_system(&physics);

    EXPECT_EQ(names(resolver.resolve_execution_order(SystemPhase::Update)),
              (std::vector<std::string>{"Input", "Physics", "Render"}));
}

TEST(DependencyResolver, RejectsSystemsThatWaitForEachOther) {
    EmptySystem first("First");
    EmptySystem second("Second");
    EmptySystem third("Third");
    first.depends_on("Third");
    second.depends_on("First");
    third.depends_on("Second");
    DependencyResolver resolver;
    for (System* system : {&first, &second, &third}) resolver.add_system(system);

    EXPECT_THROW(resolver.resolve_execution_order(SystemPhase::Update), std::runtime_error);
}

}  // namespace
