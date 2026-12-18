cmake_minimum_required(VERSION 3.28...3.30)

# add_core_module uses the target name to check TARGET existence; since the
# encoder subdirectory creates 'win-mediafoundation-encoder' (not 'encoder'),
# we add the subdirectory directly and register the correct target name.
if(OS_WINDOWS AND CMAKE_VS_PLATFORM_NAME STREQUAL "ARM64")
  add_subdirectory(encoder)
  if(TARGET win-mediafoundation-encoder)
    target_enable(win-mediafoundation-encoder)
  endif()
endif()
