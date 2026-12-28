# Installs the modules so that another project finds them with
# find_package(ECScope).

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

function(ecscope_install_package)
  set(config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/ECScope")

  get_property(modules GLOBAL PROPERTY ECSCOPE_MODULES)
  if(modules)
    list(TRANSFORM modules PREPEND "ecscope_" OUTPUT_VARIABLE targets)
    install(TARGETS ${targets} EXPORT ECScopeTargets FILE_SET HEADERS)
    install(EXPORT ECScopeTargets NAMESPACE ECScope:: DESTINATION "${config_dir}")
  endif()

  get_property(packages GLOBAL PROPERTY ECSCOPE_PACKAGES)
  list(REMOVE_DUPLICATES packages)
  list(TRANSFORM packages REPLACE "(.+)" "find_dependency(\\1)")
  list(JOIN packages "\n" ECSCOPE_FIND_DEPENDENCIES)
  configure_package_config_file(
    "${PROJECT_SOURCE_DIR}/cmake/ECScopeConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/ECScopeConfig.cmake"
    INSTALL_DESTINATION "${config_dir}")
  # Until version 1.0 a new minor version may break what uses the previous one.
  write_basic_package_version_file(
    "${PROJECT_BINARY_DIR}/ECScopeConfigVersion.cmake"
    COMPATIBILITY SameMinorVersion)
  install(FILES
    "${PROJECT_BINARY_DIR}/ECScopeConfig.cmake"
    "${PROJECT_BINARY_DIR}/ECScopeConfigVersion.cmake"
    DESTINATION "${config_dir}")

  install(FILES
    "${PROJECT_SOURCE_DIR}/LICENSE"
    "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}")
  install(DIRECTORY "${PROJECT_SOURCE_DIR}/third_party/licenses"
    DESTINATION "${CMAKE_INSTALL_DOCDIR}/third_party")
endfunction()
