include_directories (${PROJECT_SOURCE_DIR}/src) 

remove_definitions(-DHAVE_PTHREADS)
remove_definitions(-DHAVE_GNUTLS)

add_executable(otemplate otemplate.c parser.c tags.c variables.c list.c functions.c tag_builtins.c load.c
							../../src/onion/log.c ../../src/onion/block.c ../../src/onion/codecs.c ../../src/onion/dict.c ../../src/onion/low.c 
							../common/updateassets.c)

if (CMAKE_SYSTEM_NAME  STREQUAL "Linux")
  target_link_libraries(otemplate ${CMAKE_DL_LIBS})
endif (CMAKE_SYSTEM_NAME STREQUAL "Linux")

# Templatetag plugins resolve tag_* symbols from the otemplate executable itself.
set_target_properties(otemplate PROPERTIES ENABLE_EXPORTS TRUE)

install(TARGETS otemplate DESTINATION ${CMAKE_INSTALL_BINDIR})

add_subdirectory(templatetags)

# otemplate loads libi18n.so at runtime from its own templatetags dir.
add_dependencies(otemplate i18n)
