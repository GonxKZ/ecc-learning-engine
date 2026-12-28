// Reads one element past the end. AddressSanitizer has to stop it.
#include <vector>

int main(int argc, char**) {
    const std::vector<int> numbers(4, 0);
    // argc is 1. Written this way, the compiler does not see the error.
    return numbers.data()[argc + 3];
}
