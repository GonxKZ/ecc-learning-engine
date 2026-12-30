// What the sanitizers leave out in the programs that draw, because it happens
// inside the libraries of the system. They look for these functions by name.
// NOLINTBEGIN(bugprone-reserved-identifier)

// If there is no screen, GLFW unloads libX11, and with it goes the last pointer
// to the memory that this library had for itself.
extern "C" const char* __lsan_default_suppressions() { return "leak:_glfwConnectX11"; }

// Mesa is not compiled with ThreadSanitizer, which therefore does not see how
// its threads wait for one another.
extern "C" const char* __tsan_default_suppressions() { return "race:libgallium"; }

// NOLINTEND(bugprone-reserved-identifier)
