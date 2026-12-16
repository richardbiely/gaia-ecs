set(PROJ_NAME "gaia_example_app")
add_executable(${PROJ_NAME} src/main.cpp)

target_include_directories(${PROJ_NAME}
  PRIVATE ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(${PROJ_NAME} PRIVATE gaia_example_dll)

if(WIN32)
  add_custom_command(TARGET ${PROJ_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:gaia_example_dll>
      $<TARGET_FILE_DIR:${PROJ_NAME}>)
endif()

if(BUILD_TESTING)
  add_test(NAME gaia_example_app COMMAND gaia_example_app)
endif()
