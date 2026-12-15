set(PROJ_NAME "gaia_example_app")
add_executable(${PROJ_NAME} src/main.cpp)

target_include_directories(${PROJ_NAME}
  PRIVATE ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(${PROJ_NAME} PRIVATE gaia_example_dll)

if(BUILD_TESTING)
  add_test(NAME gaia_example_app COMMAND gaia_example_app)
endif()
