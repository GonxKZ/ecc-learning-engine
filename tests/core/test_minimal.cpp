// Minimal test to validate basic ECScope functionality
#include "testing/test_framework.hpp"
#include "core/types.hpp"
#include "core/id.hpp"
#include <iostream>
#include <vector>
#include <cstring>

using namespace ecscope::testing;

// Simple core test that just validates basic functionality
class MinimalCoreTest : public TestCase {
public:
    MinimalCoreTest() : TestCase("Minimal Core Test", TestCategory::UNIT) {}

    void run() override {
        // Test basic types
        ecscope::core::u32 test_u32 = 42;
        ecscope::core::u64 test_u64 = 1234567890ULL;

        ASSERT_EQ(test_u32, 42);
        ASSERT_EQ(test_u64, 1234567890ULL);

        // Test EntityID creation
        ecscope::core::EntityID id1(1, 0);
        ecscope::core::EntityID id2(2, 0);

        ASSERT_TRUE(id1.is_valid());
        ASSERT_TRUE(id2.is_valid());
        ASSERT_NE(id1, id2);

        // Test EntityID comparison
        ASSERT_LT(id1, id2);

        // Test invalid ID
        ecscope::core::EntityID invalid_id;
        ASSERT_FALSE(invalid_id.is_valid());

        std::cout << "Minimal core test passed - EntityID: " << id1 << std::endl;
    }
};

// Simple memory test
class MinimalMemoryTest : public TestCase {
public:
    MinimalMemoryTest() : TestCase("Minimal Memory Test", TestCategory::MEMORY) {}

    void run() override {
        // Test basic memory operations
        void* ptr = std::malloc(1024);
        ASSERT_NE(ptr, nullptr);

        // Initialize memory
        std::memset(ptr, 0xAA, 1024);

        // Check first and last bytes
        unsigned char* byte_ptr = static_cast<unsigned char*>(ptr);
        ASSERT_EQ(byte_ptr[0], 0xAA);
        ASSERT_EQ(byte_ptr[1023], 0xAA);

        std::free(ptr);

        std::cout << "Minimal memory test passed" << std::endl;
    }
};

// Simple benchmark
class MinimalBenchmark : public BenchmarkTest {
public:
    MinimalBenchmark() : BenchmarkTest("Minimal Benchmark", 1000) {}

    void benchmark() override {
        // Simple operation to benchmark
        volatile int sum = 0;
        for (int i = 0; i < 100; ++i) {
            sum += i;
        }
        // Prevent optimization
        (void)sum;
    }
};

// Test suite registration
void register_minimal_tests() {
    auto& registry = TestRegistry::instance();

    registry.register_test(std::make_unique<MinimalCoreTest>());
    registry.register_test(std::make_unique<MinimalMemoryTest>());
    registry.register_test(std::make_unique<MinimalBenchmark>());
}

// Main function for standalone execution
int main() {
    std::cout << "Running minimal ECScope validation tests..." << std::endl;

    register_minimal_tests();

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

    std::cout << "\nMinimal Tests Summary: " << passed << " passed, " << failed << " failed" << std::endl;
    std::cout << "ECScope basic functionality: " << (failed == 0 ? "WORKING" : "ISSUES DETECTED") << std::endl;

    return failed > 0 ? 1 : 0;
}