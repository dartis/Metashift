foreach(example IN ITEMS quickstart config convert yaml_settings)
  add_executable(metashift_${example} ${example}.cpp)
  target_link_libraries(metashift_${example} PRIVATE metashift::metashift)
endforeach()
