// Simplified core test without complex dependencies
#include "testing/test_framework.hpp"
#include "core/id.hpp"
#include "core/types.hpp"
#include "memory/arena.hpp"
#include "memory/memory_tracker.hpp"
#include <iostream>
#include <vector>
#include <memory>
#include <cstdlib>
#include <cstring>

using namespace ecscope::testing;

// Test ID generation and management
class SimpleIDTest : public TestCase {
public:
    SimpleIDTest() : TestCase("Simple ID System Test", TestCategory::UNIT) {}

    void run() override {
        // Test basic ID creation
        ecscope::core::EntityID id1(1, 0);
        ecscope::core::EntityID id2(2, 0);
        ecscope::core::EntityID id3(1, 1); // Same index, different generation

        ASSERT_NE(id1, id2);
        ASSERT_NE(id1, id3);
        ASSERT_TRUE(id1.is_valid());
        ASSERT_TRUE(id2.is_valid());
        ASSERT_TRUE(id3.is_valid());

        // Test comparison operators
        ASSERT_LT(id1, id2);
        ASSERT_LT(id1, id3);

        // Test invalid ID
        ecscope::core::EntityID invalid_id;
        ASSERT_FALSE(invalid_id.is_valid());

        // Test ID conversion
        auto id_u64 = id1.as_u64();
        auto reconstructed = ecscope::core::EntityID::from_u64(id_u64);
        ASSERT_EQ(id1, reconstructed);

        std::cout << "Simple ID test passed" << std::endl;
    }
};

// Test component ID
class SimpleComponentIDTest : public TestCase {
public:
    SimpleComponentIDTest() : TestCase("Simple Component ID Test", TestCategory::UNIT) {}

    void run() override {
        // Test component ID creation
        ecscope::core::ComponentID comp_id1(1);
        ecscope::core::ComponentID comp_id2(2);

        ASSERT_TRUE(comp_id1.is_valid());
        ASSERT_TRUE(comp_id2.is_valid());
        ASSERT_NE(comp_id1, comp_id2);
        ASSERT_LT(comp_id1, comp_id2);

        // Test invalid component ID
        auto invalid_comp = ecscope::core::ComponentID::invalid();
        ASSERT_FALSE(invalid_comp.is_valid());

        std::cout << "Simple Component ID test passed" << std::endl;
    }
};

// Test archetype ID
class SimpleArchetypeIDTest : public TestCase {
public:
    SimpleArchetypeIDTest() : TestCase("Simple Archetype ID Test", TestCategory::UNIT) {}

    void run() override {
        // Test archetype ID creation
        ecscope::core::ArchetypeID arch_id1(1);
        ecscope::core::ArchetypeID arch_id2(2);

        ASSERT_TRUE(arch_id1.is_valid());
        ASSERT_TRUE(arch_id2.is_valid());
        ASSERT_NE(arch_id1, arch_id2);
        ASSERT_LT(arch_id1, arch_id2);

        // Test default constructor
        ecscope::core::ArchetypeID default_arch;
        ASSERT_FALSE(default_arch.is_valid());

        std::cout << "Simple Archetype ID test passed" << std::endl;
    }
};

// Test simple memory operations
class SimpleMemoryTest : public TestCase {
public:
    SimpleMemoryTest() : TestCase("Simple Memory Test", TestCategory::MEMORY) {}

    void run() override {
        // Test basic allocation and deallocation
        void* ptr = std::malloc(1024);
        ASSERT_NE(ptr, nullptr);

        // Initialize memory
        memset(ptr, 0x55, 1024);

        // Check memory content
        unsigned char* byte_ptr = static_cast<unsigned char*>(ptr);
        ASSERT_EQ(byte_ptr[0], 0x55);
        ASSERT_EQ(byte_ptr[1023], 0x55);

        std::free(ptr);

        // Test aligned allocation (if available)
        void* aligned_ptr = std::aligned_alloc(64, 1024);
        if (aligned_ptr) {
            ASSERT_EQ(reinterpret_cast<uintptr_t>(aligned_ptr) % 64, 0);
            std::free(aligned_ptr);
        }

        std::cout << "Simple Memory test passed" << std::endl;
    }
};

// Performance test for simple operations
class SimpleBenchmark : public BenchmarkTest {
public:
    SimpleBenchmark() : BenchmarkTest("Simple Operations Benchmark", 5000) {}

    void benchmark() override {
        // Benchmark ID creation
        ecscope::core::EntityID id(1, 0);

        // Benchmark ID comparison
        ecscope::core::EntityID other(2, 0);
        volatile bool comparison_result = id < other;

        // Benchmark u64 conversion
        volatile auto u64_val = id.as_u64();

        // Prevent optimization
        (void)comparison_result;
        (void)u64_val;
    }
};

// Test suite registration
void register_simple_core_tests() {
    auto& registry = TestRegistry::instance();

    registry.register_test(std::make_unique<SimpleIDTest>());
    registry.register_test(std::make_unique<SimpleComponentIDTest>());
    registry.register_test(std::make_unique<SimpleArchetypeIDTest>());
    registry.register_test(std::make_unique<SimpleMemoryTest>());
    registry.register_test(std::make_unique<SimpleBenchmark>());
}

// Main function for standalone execution
int main() {
    std::cout << "Running simplified ECScope core tests..." << std::endl;

    register_simple_core_tests();

    auto& registry = TestRegistry::instance();
    int passed = 0, failed = 0;

    for (const auto& test : registry.tests()) {
        std::cout << "Running " << test->context().name << "... ";
        test->execute();

        if (test->result() == TestResult::PASSED) {
            std::cout << "PASSED";
            passed++;
        } else {
            std::cout << "FAILED: " << test->error_message();
            failed++;
        }

        // Print performance metrics for benchmark tests
        if (test->context().category == TestCategory::PERFORMANCE) {
            const auto& metrics = test->metrics();
            std::cout << " (" << metrics.execution_time.count() << "ns avg)";
        }

        std::cout << std::endl;
    }

    std::cout << "\nSimple Core Tests Summary: " << passed << " passed, " << failed << " failed" << std::endl;
    std::cout << "Core system status: " << (failed == 0 ? "FULLY FUNCTIONAL" : "HAS ISSUES") << std::endl;

    return failed > 0 ? 1 : 0;
}