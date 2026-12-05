file(GLOB_RECURSE NS_TOOLBAR_FILES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/third_party/notepadplusplus-toolbar/icons/*.ico"
    "${CMAKE_SOURCE_DIR}/third_party/notepadplusplus-toolbar/icons/*.bmp")
set(NS_TOOLBAR_DATA "")
set(NS_TOOLBAR_ENTRIES "")
set(toolbar_index 0)
foreach(icon_file IN LISTS NS_TOOLBAR_FILES)
    file(READ "${icon_file}" icon_hex HEX)
    string(REGEX REPLACE "(..)" "0x\\1," icon_bytes "${icon_hex}")
    file(RELATIVE_PATH icon_name "${CMAKE_SOURCE_DIR}/third_party/notepadplusplus-toolbar" "${icon_file}")
    string(APPEND NS_TOOLBAR_DATA "static const unsigned char icon${toolbar_index}[] = {${icon_bytes}};\n")
    string(APPEND NS_TOOLBAR_ENTRIES
        "{\"${icon_name}\",{reinterpret_cast<const char *>(icon${toolbar_index}),sizeof(icon${toolbar_index})}},\n")
    math(EXPR toolbar_index "${toolbar_index}+1")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${NS_TOOLBAR_FILES})
configure_file("${CMAKE_SOURCE_DIR}/cmake/BundledToolbar.h.in"
    "${CMAKE_BINARY_DIR}/generated/BundledToolbarData.h" @ONLY)
