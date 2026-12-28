ecscope_add_test(ecs
  SOURCES
    changes_while_iterating_test.cpp
    dependency_resolver_test.cpp
    ecs_concepts_guide_test.cpp
    ecs_system_page_test.cpp
    entity_directory_test.cpp
    query_test.cpp
    registry_growth_test.cpp
    registry_random_test.cpp
    registry_test.cpp
    registry_threads_test.cpp
    signature_test.cpp
    system_test.cpp
    transform_test.cpp
  MODULES ecs)

# The types of component are numbered for the whole program, and this test uses
# them all.
ecscope_add_test(ecs_limit
  SOURCES component_limit_test.cpp
  MODULES ecs)
