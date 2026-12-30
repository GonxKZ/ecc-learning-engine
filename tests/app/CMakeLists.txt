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
      "Two entities: EntityID\\(0:1\\) and EntityID\\(1:1\\)"
      "a new one uses its index: EntityID\\(0:2\\)"
      "The old ID is not valid any more"
      "10 / 2 = 5"
      "10 / 0 is an error: Invalid argument"
      "10000 entities created"
      "10000 entities have a Transform"
      "1000 of 1000 components found"
      "10000 entities rotated"
      "2000 entities given a Velocity"
      "2000 entities moved"
      "500 entities without their Velocity again"
      "A query finds 8500 entities that do not move"
      "Cannot destroy an entity while the registry 'Global_Registry' is being iterated"
      "1000 entities destroyed"
      "9000 entities are left"
      "Archetype with 1 component: 8000 entities"
      "Archetype with 2 components: 1000 entities"
      "Entities: 9000 of the 10000 created"
      "Archetypes: 2, with 3 arrays of components"
      "Components: 188000 bytes")
endif()
