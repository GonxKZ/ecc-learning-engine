# The programs that are installed. They have to end well, which with a
# sanitizer also means without memory errors, and write the right figures.

if(TARGET ecscope_minimal)
  ecscope_add_run_test(app.minimal ecscope_minimal
    OUTPUT "After one second:
  EntityID\\(0:1\\) is at \\(1, 0\\)
  EntityID\\(1:1\\) is at \\(0, 8\\)
  EntityID\\(2:1\\) is at \\(5, 5\\)
$")
endif()

if(TARGET ecscope_console)
  ecscope_add_run_test(app.console ecscope_console
    OUTPUT
      "ECScope ${PROJECT_VERSION}"
      "10 / 2 = 5"
      "10 / 0 is an error: Invalid argument"
      "10000 entities created"
      "10000 entities have a Transform"
      "1000 of 1000 components found"
      "10000 entities rotated"
      "1000 entities destroyed"
      "9000 entities are left"
      "Archetype with 1 component: 9000 entities")
endif()
