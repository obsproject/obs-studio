project(obs-cmocka)

find_package(CMocka CONFIG REQUIRED)

# Serializer test
add_executable(test_serializer test_serializer.c)
target_include_directories(test_serializer PRIVATE ${CMOCKA_INCLUDE_DIR})
target_link_libraries(test_serializer PRIVATE OBS::libobs ${CMOCKA_LIBRARIES})
add_test(test_serializer ${CMAKE_CURRENT_BINARY_DIR}/test_serializer)

# darray test
add_executable(test_darray test_darray.c)
target_include_directories(test_darray PRIVATE ${CMOCKA_INCLUDE_DIR})
target_link_libraries(test_darray PRIVATE OBS::libobs ${CMOCKA_LIBRARIES})

add_test(test_darray ${CMAKE_CURRENT_BINARY_DIR}/test_darray)

# bitstream test
add_executable(test_bitstream test_bitstream.c)
target_include_directories(test_bitstream PRIVATE ${CMOCKA_INCLUDE_DIR})
target_link_libraries(test_bitstream PRIVATE OBS::libobs ${CMOCKA_LIBRARIES})

add_test(test_bitstream ${CMAKE_CURRENT_BINARY_DIR}/test_bitstream)

# OS path test
add_executable(test_os_path test_os_path.c)
target_include_directories(test_os_path PRIVATE ${CMOCKA_INCLUDE_DIR})
target_link_libraries(test_os_path PRIVATE OBS::libobs ${CMOCKA_LIBRARIES})

add_test(test_os_path ${CMAKE_CURRENT_BINARY_DIR}/test_os_path)

# V4L2 hotplug test
if(OS_LINUX AND ENABLE_V4L2 AND ENABLE_UDEV)
  find_package(Libv4l2 REQUIRED)
  find_package(FFmpeg REQUIRED COMPONENTS avcodec avutil avformat)

  set(v4l2_dir "${CMAKE_SOURCE_DIR}/plugins/linux-v4l2")

  add_executable(test_v4l2_hotplug test_v4l2_hotplug.c)
  target_sources(
    test_v4l2_hotplug
    PRIVATE
      "${v4l2_dir}/v4l2-controls.c"
      "${v4l2_dir}/v4l2-decoder.c"
      "${v4l2_dir}/v4l2-helpers.c"
      "${v4l2_dir}/v4l2-input.c"
  )
  target_compile_definitions(test_v4l2_hotplug PRIVATE HAVE_UDEV)
  target_include_directories(test_v4l2_hotplug PRIVATE ${CMOCKA_INCLUDE_DIR})
  target_link_libraries(
    test_v4l2_hotplug
    PRIVATE OBS::libobs Libv4l2::Libv4l2 FFmpeg::avcodec FFmpeg::avformat FFmpeg::avutil ${CMOCKA_LIBRARIES}
  )

  add_test(test_v4l2_hotplug ${CMAKE_CURRENT_BINARY_DIR}/test_v4l2_hotplug)
endif()
