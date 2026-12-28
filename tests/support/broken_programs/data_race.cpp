// Two threads write the same variable without agreeing. ThreadSanitizer has to
// report it.
#include <thread>

int main() {
    int counter = 0;
    std::thread other([&counter] {
        for (int i = 0; i < 1000; ++i) ++counter;
    });
    for (int i = 0; i < 1000; ++i) ++counter;
    other.join();
    return counter < 0 ? 1 : 0;
}
