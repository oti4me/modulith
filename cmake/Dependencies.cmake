# Build-time and developer dependencies, fetched only in developer mode (D-011).
# Each is pinned by commit hash; the tag is noted for readability.

include(FetchContent)

FetchContent_Declare(Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG 08092139210881f01a34e60c5f2fd6afa0ea4024 # v3.16.1
  GIT_SHALLOW FALSE
  SYSTEM
  FIND_PACKAGE_ARGS 3)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
