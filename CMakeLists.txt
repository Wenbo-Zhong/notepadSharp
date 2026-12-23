cmake_minimum_required(VERSION 3.16)
project(notepadSharp VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # Static CRT. Windows 7 still needs the Universal C Runtime update (KB2999226).
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
if(WIN32)
    # Reserve room for the bounded embedded parser stack on both Windows toolchains.
    if(MSVC)
        add_link_options(/STACK:8388608)
    else()
        add_link_options(-Wl,--stack,8388608)
    endif()
endif()

# Vendored Boost.Regex 1.90.0, header-only standalone; no runtime DLL or download.
add_library(boost_regex INTERFACE)
target_include_directories(boost_regex SYSTEM INTERFACE ${CMAKE_SOURCE_DIR}/third_party/boost_regex/include)
target_compile_definitions(boost_regex INTERFACE BOOST_REGEX_STANDALONE)

include(cmake/Icu.cmake)

set(SCINTILLA_DIR ${CMAKE_SOURCE_DIR}/third_party/scintilla)
set(LEXILLA_DIR ${CMAKE_SOURCE_DIR}/third_party/lexilla)

file(GLOB LEXILLA_LEXERS CONFIGURE_DEPENDS ${LEXILLA_DIR}/lexers/Lex*.cxx)
file(GLOB LEXILLA_LEXLIB CONFIGURE_DEPENDS ${LEXILLA_DIR}/lexlib/*.cxx)

add_library(lexilla STATIC
    src/NativeLanguages.cpp
    ${LEXILLA_DIR}/src/Lexilla.cxx
    ${LEXILLA_LEXERS}
    ${LEXILLA_LEXLIB})
target_include_directories(lexilla PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${LEXILLA_DIR}/include
    ${LEXILLA_DIR}/lexlib
    ${SCINTILLA_DIR}/include)
# wxSTC exports an older CreateLexer with the same name. Bind our factory and
# internal lexer implementations locally so disk limits use the vendored code.
target_compile_definitions(lexilla PUBLIC LEXILLA_NO_EXPORT CreateLexer=NotepadSharpCreateLexer)
set_target_properties(lexilla PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
if(MSVC)
    target_compile_options(lexilla PRIVATE /utf-8 /W3 /EHsc /D_CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(lexilla PRIVATE -Wall -Wno-unused-parameter)
endif()

include(CTest)
# Pinned sources are part of the repository; normal builds need no network.
set(_editor_build_testing ${BUILD_TESTING})
set(BUILD_TESTING OFF)
set(CMARK_TESTS OFF CACHE BOOL "" FORCE)
set(CMARK_SHARED OFF CACHE BOOL "" FORCE)
set(CMARK_STATIC ON CACHE BOOL "" FORCE)
add_subdirectory(third_party/cmark-gfm EXCLUDE_FROM_ALL)
add_subdirectory(third_party/quickjs EXCLUDE_FROM_ALL)
set(BUILD_TESTING ${_editor_build_testing})
add_library(document_hashes STATIC third_party/hash-library/md5.cpp third_party/hash-library/sha1.cpp
    third_party/hash-library/sha256.cpp third_party/hash-library/sha3.cpp third_party/hash-library/crc32.cpp)
target_include_directories(document_hashes PUBLIC third_party/hash-library)
file(READ third_party/document-js/standalone.js NS_PRETTIER)
file(READ third_party/document-js/parser-babel.js NS_BABEL)
file(READ third_party/document-js/format.js NS_FORMAT)
file(READ third_party/document-js/math.js NS_MATH)
function(ns_script_chunks input output)
    string(LENGTH "${${input}}" size)
    set(position 0)
    set(result "")
    while(position LESS size)
        math(EXPR count "${size}-${position}")
        if(count GREATER 8192)
            set(count 8192)
            # Avoid dividing a UTF-8 code point between C++ source literals.
            math(EXPR boundary "${position}+${count}")
            string(SUBSTRING "${${input}}" ${boundary} 1 byte)
            string(HEX "${byte}" hex)
            while(hex MATCHES "^[89a-fA-F]")
                math(EXPR count "${count}-1")
                math(EXPR boundary "${position}+${count}")
                string(SUBSTRING "${${input}}" ${boundary} 1 byte)
                string(HEX "${byte}" hex)
            endwhile()
        endif()
        string(SUBSTRING "${${input}}" ${position} ${count} chunk)
        string(APPEND result "R\"NSJS(${chunk})NSJS\",\n")
        math(EXPR position "${position}+${count}")
    endwhile()
    set(${output} "${result}" PARENT_SCOPE)
endfunction()
ns_script_chunks(NS_PRETTIER NS_PRETTIER_CHUNKS)
ns_script_chunks(NS_BABEL NS_BABEL_CHUNKS)
ns_script_chunks(NS_FORMAT NS_FORMAT_CHUNKS)
ns_script_chunks(NS_MATH NS_MATH_CHUNKS)
configure_file(cmake/DocumentScripts.h.in generated/DocumentScripts.h @ONLY)
include(cmake/BundledApis.cmake)
include(cmake/BundledFunctions.cmake)
include(cmake/BundledToolbar.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    third_party/document-js/standalone.js third_party/document-js/parser-babel.js
    third_party/document-js/format.js third_party/document-js/math.js)
add_library(pugixml STATIC third_party/pugixml/src/pugixml.cpp)
target_include_directories(pugixml PUBLIC third_party/pugixml/src)
file(GLOB LUA_SOURCES CONFIGURE_DEPENDS third_party/lua/src/*.c)
list(FILTER LUA_SOURCES EXCLUDE REGEX "/lua(c)?\\.c$")
add_library(lua_runtime STATIC ${LUA_SOURCES})
target_include_directories(lua_runtime PUBLIC third_party/lua/src)
if(UNIX)
    target_link_libraries(lua_runtime PUBLIC m)
endif()

find_package(wxWidgets CONFIG QUIET)
if(TARGET wx::core)
    set(wxWidgets_LIBRARIES wx::core wx::base wx::stc wx::aui wx::html)
else()
    find_package(wxWidgets REQUIRED COMPONENTS core base stc aui html)
    include(${wxWidgets_USE_FILE})
endif()

file(GLOB SCINTILLA_CORE CONFIGURE_DEPENDS ${SCINTILLA_DIR}/src/*.cxx)
add_library(native_editor STATIC ${SCINTILLA_CORE} platform/wx/NativeEditor.cpp)
target_include_directories(native_editor PRIVATE ${SCINTILLA_DIR}/src ${SCINTILLA_DIR}/include)
target_compile_definitions(native_editor PRIVATE SCI_NAMESPACE Scintilla=NotepadSharpNative)
set_target_properties(native_editor PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_link_libraries(native_editor PUBLIC ${wxWidgets_LIBRARIES})
if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
    target_sources(native_editor PRIVATE
        ${SCINTILLA_DIR}/cocoa/PlatCocoa.mm ${SCINTILLA_DIR}/cocoa/ScintillaCocoa.mm
        ${SCINTILLA_DIR}/cocoa/ScintillaView.mm ${SCINTILLA_DIR}/cocoa/InfoBar.mm
        platform/wx/NativeEditor.mm)
    target_include_directories(native_editor PRIVATE ${SCINTILLA_DIR}/src ${SCINTILLA_DIR}/include ${SCINTILLA_DIR}/cocoa)
    target_compile_definitions(native_editor PRIVATE SCI_NAMESPACE)
    target_compile_options(native_editor PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
    set_target_properties(native_editor PROPERTIES CXX_VISIBILITY_PRESET hidden OBJCXX_VISIBILITY_PRESET hidden)
    target_link_libraries(native_editor PUBLIC ${wxWidgets_LIBRARIES} "-framework Cocoa" "-framework CoreText" "-framework QuartzCore")
elseif(WIN32)
    target_sources(native_editor PRIVATE platform/wx/NativeEditorMSW.cpp
        ${SCINTILLA_DIR}/win32/PlatWin.cxx ${SCINTILLA_DIR}/win32/ScintillaWin.cxx
        ${SCINTILLA_DIR}/win32/HanjaDic.cxx ${SCINTILLA_DIR}/win32/ListBox.cxx
        ${SCINTILLA_DIR}/win32/SurfaceGDI.cxx ${SCINTILLA_DIR}/win32/SurfaceD2D.cxx)
    target_include_directories(native_editor PRIVATE ${SCINTILLA_DIR}/win32)
    target_compile_definitions(native_editor PRIVATE UNICODE _UNICODE NOMINMAX
        Scintilla_RegisterClasses=NotepadSharp_RegisterClasses Scintilla_ReleaseResources=NotepadSharp_ReleaseResources)
    target_link_libraries(native_editor PUBLIC imm32 ole32 oleaut32 advapi32 gdi32 user32 shell32)
    if(MSVC)
        target_compile_options(native_editor PRIVATE /utf-8 /EHsc /D_CRT_SECURE_NO_WARNINGS)
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
    target_sources(native_editor PRIVATE platform/wx/NativeEditorGTK.cpp
        ${SCINTILLA_DIR}/gtk/PlatGTK.cxx ${SCINTILLA_DIR}/gtk/ScintillaGTK.cxx
        ${SCINTILLA_DIR}/gtk/ScintillaGTKAccessible.cxx ${SCINTILLA_DIR}/gtk/scintilla-marshal.c)
    target_include_directories(native_editor PRIVATE ${SCINTILLA_DIR}/gtk)
    target_compile_definitions(native_editor PRIVATE GTK
        scintilla_get_type=notepadsharp_scintilla_get_type scintilla_new=notepadsharp_scintilla_new
        scintilla_set_id=notepadsharp_scintilla_set_id scintilla_send_message=notepadsharp_scintilla_send_message
        scintilla_release_resources=notepadsharp_scintilla_release_resources
        scintilla_object_get_type=notepadsharp_scintilla_object_get_type
        scintilla_object_new=notepadsharp_scintilla_object_new
        scintilla_object_send_message=notepadsharp_scintilla_object_send_message
        scnotification_get_type=notepadsharp_scnotification_get_type)
    target_link_libraries(native_editor PUBLIC PkgConfig::GTK3)
endif()

add_library(disk_change_history STATIC src/DiskChangeHistory.cpp
    ${SCINTILLA_DIR}/src/ChangeHistory.cxx ${SCINTILLA_DIR}/src/RunStyles.cxx
    ${SCINTILLA_DIR}/src/CaseConvert.cxx ${SCINTILLA_DIR}/src/UniConversion.cxx)
target_include_directories(disk_change_history PRIVATE src ${SCINTILLA_DIR}/include ${SCINTILLA_DIR}/src)
# Keep the shared sparse engine separate from the native widget's ABI.
target_compile_definitions(disk_change_history PRIVATE Scintilla=NotepadSharpHistory)

add_library(notepadsharp_core STATIC
    src/App.cpp src/TextEncoding.cpp src/Session.cpp src/SessionArchive.cpp src/NppImport.cpp src/NppPreferences.cpp src/NppSession.cpp src/DialogTranslations.cpp src/EditorExtras.cpp src/CodeTools.cpp src/NppMacros.cpp src/NppCommands.cpp
    src/FolderSearch.cpp src/NddBatch.cpp src/ReferenceFeatures.cpp src/FileTracking.cpp src/SearchOptions.cpp
    src/UnicodeRegex.cpp src/IcuData.cpp src/IcuRegex.cpp src/Search.cpp src/Navigator.cpp src/Settings.cpp src/VisualDecorations.cpp src/Toolbar.cpp
    src/FolderSearchTask.cpp src/AtomicFile.cpp src/AdvancedEditing.cpp src/CodeIntelligence.cpp src/BundledApis.cpp src/BundledFunctions.cpp src/FunctionRuleStore.cpp src/LanguagePreferences.cpp src/AutomaticInput.cpp src/TextAlgorithms.cpp
    src/VersionHistory.cpp src/FileFollower.cpp src/DiskFollow.cpp src/DiskStorage.cpp src/Recovery.cpp src/DocumentTools.cpp src/StreamArtifacts.cpp src/DocumentJavascript.cpp src/Markdown.cpp src/Tools.cpp src/CommandTrust.cpp
    src/CustomLanguages.cpp src/UdlLexer.cpp src/ScriptPlugins.cpp src/Extensions.cpp src/Comparison.cpp src/DiskDocument.cpp src/DiskLines.cpp src/DiskRegex.cpp src/DiskRewrite.cpp src/DiskComparison.cpp src/LineTransforms.cpp src/DiskTransforms.cpp src/DiskBookmarks.cpp src/DiskNavigation.cpp src/DiskBytes.cpp
    src/StartupOptions.cpp src/PathCompletion.cpp src/SearchHistory.cpp src/NppSearchHistory.cpp src/SearchHistoryPublication.cpp src/ConfigurationPublication.cpp src/Workspace.cpp src/LanguageDefaults.cpp src/Theme.cpp src/UdlXml.cpp src/UdlLibrary.cpp src/BoundedFile.cpp src/DirectorySync.cpp src/DiffLines.cpp
    src/DiskNativeSearch.cpp src/DiskSyntax.cpp src/DiskSelections.cpp src/DiskNativeBuffer.cpp ${SCINTILLA_DIR}/src/RESearch.cxx ${SCINTILLA_DIR}/src/CharClassify.cxx)
find_package(Threads REQUIRED)
find_package(CURL 7.85 REQUIRED)
target_sources(notepadsharp_core PRIVATE src/UpdateWorkflow.cpp)
target_compile_definitions(notepadsharp_core PUBLIC NOTEPADSHARP_VERSION="${PROJECT_VERSION}")
target_include_directories(notepadsharp_core PUBLIC src ${SCINTILLA_DIR}/include PRIVATE ${SCINTILLA_DIR}/src ${LEXILLA_DIR}/lexlib third_party/picosha2
    ${CMAKE_BINARY_DIR}/generated third_party/cmark-gfm/src third_party/cmark-gfm/extensions
    ${CMAKE_BINARY_DIR}/third_party/cmark-gfm/src ${CMAKE_BINARY_DIR}/third_party/cmark-gfm/extensions)
target_link_libraries(notepadsharp_core PUBLIC lexilla boost_regex icu_regex Threads::Threads CURL::libcurl
    libcmark-gfm_static libcmark-gfm-extensions_static pugixml lua_runtime qjs document_hashes disk_change_history)
if(MSVC)
    target_compile_options(notepadsharp_core PRIVATE /utf-8 /W4 /EHsc)
else()
    target_compile_options(notepadsharp_core PRIVATE -Wall -Wextra)
endif()
if(WIN32)
    target_compile_definitions(notepadsharp_core PUBLIC _WIN32_WINNT=0x0601 WINVER=0x0601 UNICODE _UNICODE)
endif()
if(APPLE)
    target_sources(notepadsharp_core PRIVATE src/PlatformTrash.mm)
    target_compile_options(notepadsharp_core PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
    target_link_libraries(notepadsharp_core PUBLIC "-framework Foundation")
elseif(WIN32)
    target_sources(notepadsharp_core PRIVATE src/PlatformTrash.cpp)
    target_link_libraries(notepadsharp_core PUBLIC shell32 ole32 uuid advapi32 shlwapi)
else()
    pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0 gio-unix-2.0)
    target_sources(notepadsharp_core PRIVATE src/PlatformTrash.cpp)
    target_link_libraries(notepadsharp_core PUBLIC PkgConfig::GIO)
endif()

if(WIN32)
    add_executable(notepadSharp WIN32 platform/wx/Main.cpp)
    target_compile_definitions(notepadSharp PRIVATE _WIN32_WINNT=0x0601 WINVER=0x0601 UNICODE _UNICODE)
    if(MSVC)
        target_compile_options(notepadSharp PRIVATE /utf-8 /W4 /EHsc)
        target_link_options(notepadSharp PRIVATE "/SUBSYSTEM:WINDOWS,6.01")
    else()
        target_compile_options(notepadSharp PRIVATE -Wall -Wextra)
        target_link_options(notepadSharp PRIVATE -static -static-libgcc -static-libstdc++
            -Wl,--major-subsystem-version,6,--minor-subsystem-version,1)
    endif()
    if(MINGW)
        # WinLibs GCC injects a default manifest; keep the application's DPI manifest alone.
        execute_process(COMMAND ${CMAKE_CXX_COMPILER} -dumpspecs OUTPUT_VARIABLE gcc_specs)
        string(REGEX MATCH "\\*endfile:[\r\n]+([^\r\n]+)" endfile_spec "${gcc_specs}")
        if(endfile_spec MATCHES "default-manifest")
            string(REPLACE "%{!shared:%:if-exists(default-manifest.o%s)}" "" endfile_spec "${endfile_spec}")
            file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/app-manifest.specs" "${endfile_spec}\n")
            target_link_options(notepadSharp PRIVATE "-specs=${CMAKE_CURRENT_BINARY_DIR}/app-manifest.specs")
        endif()
    endif()
    target_sources(notepadSharp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/icu-data.rc")
    target_sources(notepadSharp PRIVATE platform/win32/notepadsharp.rc)
    set_property(SOURCE platform/win32/notepadsharp.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/platform/win32/app.manifest")
    target_link_libraries(notepadSharp PRIVATE comctl32 comdlg32 shell32 gdiplus)
elseif(APPLE)
    add_executable(notepadSharp MACOSX_BUNDLE platform/wx/Main.cpp)
    set_target_properties(notepadSharp PROPERTIES MACOSX_BUNDLE_INFO_PLIST
        "${CMAKE_SOURCE_DIR}/platform/wx/Info.plist.in")
else()
    add_executable(notepadSharp platform/wx/Main.cpp)
endif()
target_include_directories(notepadSharp PRIVATE ${wxWidgets_INCLUDE_DIRS} ${SCINTILLA_DIR}/include ${LEXILLA_DIR}/include)
if(MSVC)
    target_compile_options(notepadSharp PRIVATE /utf-8 /W4 /EHsc)
else()
    target_compile_options(notepadSharp PRIVATE -Wall -Wextra)
endif()

add_library(workflow_native STATIC)
target_include_directories(workflow_native PUBLIC platform/wx)
target_link_libraries(workflow_native PUBLIC ${wxWidgets_LIBRARIES})
if(APPLE)
    target_sources(workflow_native PRIVATE platform/wx/WorkflowNative.mm)
    target_compile_options(workflow_native PRIVATE "-fobjc-arc")
    target_link_libraries(workflow_native PUBLIC "-framework Cocoa")
else()
    target_sources(workflow_native PRIVATE platform/wx/WorkflowNative.cpp)
    if(WIN32)
        target_link_libraries(workflow_native PUBLIC shell32 ole32 uuid)
    else()
        target_link_libraries(workflow_native PUBLIC PkgConfig::GIO)
    endif()
endif()
add_library(notepadsharp_ui STATIC
    ui/wx/MainFrame.cpp ui/wx/NddBatch.cpp ui/wx/NddBatchDialog.cpp ui/wx/FileWorkflow.cpp ui/wx/SearchDialog.cpp)
if(APPLE)
    target_sources(notepadsharp_ui PRIVATE platform/wx/NativeMessageDialog.mm platform/wx/AppleDesign.mm)
    set_source_files_properties(platform/wx/AppleDesign.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
target_include_directories(notepadsharp_ui PUBLIC ui/wx platform/wx)
target_link_libraries(notepadsharp_ui PUBLIC notepadsharp_core native_editor workflow_native)
if(MSVC)
    target_compile_options(notepadsharp_ui PRIVATE /utf-8 /W4 /EHsc)
else()
    target_compile_options(notepadsharp_ui PRIVATE -Wall -Wextra)
endif()
if(WIN32)
    target_link_libraries(notepadsharp_ui PUBLIC comctl32 comdlg32 shell32 gdiplus)
endif()
target_link_libraries(notepadSharp PRIVATE notepadsharp_ui)
target_include_directories(notepadSharp PRIVATE src ${SCINTILLA_DIR}/include)

# Offline font distribution: embedded on Windows, beside the executable elsewhere.
if(APPLE)
    set(NOTEPADSHARP_RESOURCE_DIR "$<TARGET_BUNDLE_CONTENT_DIR:notepadSharp>/Resources")
    set(NOTEPADSHARP_FONT_DIR "${NOTEPADSHARP_RESOURCE_DIR}/Fonts")
else()
    set(NOTEPADSHARP_RESOURCE_DIR "$<TARGET_FILE_DIR:notepadSharp>")
    set(NOTEPADSHARP_FONT_DIR "${NOTEPADSHARP_RESOURCE_DIR}/fonts")
endif()
add_custom_command(TARGET notepadSharp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets/fonts" "${NOTEPADSHARP_FONT_DIR}")
add_custom_command(TARGET notepadSharp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${NOTEPADSHARP_RESOURCE_DIR}/licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/COPYING"
        "${NOTEPADSHARP_RESOURCE_DIR}/licenses/COPYING"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/LICENSE.txt"
        "${NOTEPADSHARP_RESOURCE_DIR}/licenses/NotepadSharp-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/notepad-minus-minus/NOTICE.md"
        "${NOTEPADSHARP_RESOURCE_DIR}/licenses/NotepadMinusMinus-NOTICE.md"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/third_party/boost_regex/LICENSE_1_0.txt"
        "${NOTEPADSHARP_RESOURCE_DIR}/licenses/Boost-LICENSE_1_0.txt")
add_custom_command(TARGET notepadSharp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/icu/LICENSE"
        "${NOTEPADSHARP_RESOURCE_DIR}/licenses/ICU-LICENSE.txt")
foreach(_license "scintilla/License.txt" "lexilla/License.txt"
    "wxwidgets-license/licence.txt" "wxwidgets-license/lgpl.txt" "wxwidgets-license/NOTICE.md"
    "cmark-gfm/COPYING" "pugixml/LICENSE.md" "picosha2/LICENSE" "lua/LICENSE.txt"
    "quickjs/LICENSE" "hash-library/LICENSE" "document-js/Prettier-LICENSE" "document-js/MathJax-LICENSE"
    "notepadplusplus-api/LICENSE")
    string(REPLACE "/" "-" _license_name "${_license}")
    add_custom_command(TARGET notepadSharp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/${_license}"
            "${NOTEPADSHARP_RESOURCE_DIR}/licenses/${_license_name}")
endforeach()
if(NOT WIN32)
    add_custom_command(TARGET notepadSharp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${NOTEPADSHARP_RESOURCE_DIR}/unicode"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/icu/icudt78l.dat"
            "${NOTEPADSHARP_RESOURCE_DIR}/unicode/icudt78l.dat")
endif()
include(cmake/ReleasePackage.cmake)
include(CTest)
if(BUILD_TESTING)
    add_executable(disk_tests tests/DiskTests.cpp)
    target_link_libraries(disk_tests PRIVATE notepadsharp_core)
    add_executable(disk_benchmark EXCLUDE_FROM_ALL tests/DiskBenchmark.cpp)
    target_link_libraries(disk_benchmark PRIVATE notepadsharp_core)
    if(WIN32)
        target_sources(disk_benchmark PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/icu-data.rc")
        if(MSVC)
            target_compile_options(disk_benchmark PRIVATE /utf-8 /EHsc)
        endif()
    else()
        add_custom_command(TARGET disk_benchmark POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:disk_benchmark>/unicode"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/icu/icudt78l.dat"
                "$<TARGET_FILE_DIR:disk_benchmark>/unicode/icudt78l.dat")
    endif()
    if(WIN32)
        target_sources(disk_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/icu-data.rc")
        if(MSVC)
            target_compile_options(disk_tests PRIVATE /utf-8 /EHsc)
        endif()
    else()
        add_custom_command(TARGET disk_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:disk_tests>/unicode"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/icu/icudt78l.dat"
                "$<TARGET_FILE_DIR:disk_tests>/unicode/icudt78l.dat")
    endif()
    add_test(NAME disk_documents COMMAND disk_tests)
    add_test(NAME charset_state_core COMMAND disk_tests --charset-only)
    set_tests_properties(charset_state_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME disk_follow_core COMMAND disk_tests --follow-only)
    add_test(NAME disk_storage_core COMMAND disk_tests --storage-only)
    set_tests_properties(disk_storage_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    set_tests_properties(disk_follow_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME navigation_symbols_core COMMAND disk_tests --symbols-only)
    add_test(NAME directory_sync_core COMMAND disk_tests --directory-sync-only)
    set_tests_properties(directory_sync_core PROPERTIES TIMEOUT 180)
    set_tests_properties(navigation_symbols_core PROPERTIES TIMEOUT 180)
    add_executable(editor_tests tests/EditorTests.cpp)
    if(APPLE)
        set_source_files_properties(tests/EditorTests.cpp PROPERTIES LANGUAGE OBJCXX)
    endif()
    target_link_libraries(editor_tests PRIVATE notepadsharp_ui)
    if(APPLE)
        set_target_properties(editor_tests PROPERTIES MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_GUI_IDENTIFIER "org.notepadsharp.editor-tests"
            MACOSX_BUNDLE_BUNDLE_NAME "NotepadSharp Editor Tests")
        target_sources(editor_tests PRIVATE tests/NativeEditorTests.mm tests/NativeMessageCocoaTests.mm)
        set_source_files_properties(tests/NativeEditorTests.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    endif()
    add_dependencies(editor_tests notepadSharp)
    target_compile_definitions(editor_tests PRIVATE NS_PARITY_APP_EXECUTABLE="$<TARGET_FILE:notepadSharp>")
    target_include_directories(editor_tests PRIVATE src platform/wx ${SCINTILLA_DIR}/include)
    if(APPLE)
        target_link_libraries(editor_tests PRIVATE "-framework CoreText" "-framework CoreFoundation")
    endif()
    if(WIN32)
        target_link_libraries(editor_tests PRIVATE shell32)
        target_sources(editor_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/icu-data.rc")
        target_compile_definitions(editor_tests PRIVATE _WIN32_WINNT=0x0601 WINVER=0x0601 UNICODE _UNICODE)
        if(MSVC)
            target_compile_options(editor_tests PRIVATE /utf-8 /EHsc)
        endif()
    elseif(APPLE)
        add_custom_command(TARGET editor_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:editor_tests>/Resources"
            COMMAND ${CMAKE_COMMAND} -E create_symlink
                "$<TARGET_BUNDLE_CONTENT_DIR:notepadSharp>/Resources/unicode"
                "$<TARGET_BUNDLE_CONTENT_DIR:editor_tests>/Resources/unicode")
    else()
        add_custom_command(TARGET editor_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:editor_tests>/unicode"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/icu/icudt78l.dat"
                "$<TARGET_FILE_DIR:editor_tests>/unicode/icudt78l.dat")
    endif()
    set(NS_EDITOR_TEST_COMMAND editor_tests)
    if(APPLE)
        set(NS_EDITOR_TEST_COMMAND /bin/bash "${CMAKE_SOURCE_DIR}/cmake/RunMacEditorTests.sh"
            "$<TARGET_BUNDLE_DIR:editor_tests>")
    endif()
    add_test(NAME editor_behavior COMMAND ${NS_EDITOR_TEST_COMMAND})
    if(UNIX AND NOT APPLE)
        add_executable(gtk_layout_tests tests/GTKLayoutTests.cpp)
        target_include_directories(gtk_layout_tests PRIVATE ${SCINTILLA_DIR}/src ${SCINTILLA_DIR}/include)
        target_compile_definitions(gtk_layout_tests PRIVATE GTK SCI_NAMESPACE Scintilla=NotepadSharpNative)
        target_link_libraries(gtk_layout_tests PRIVATE native_editor PkgConfig::GTK3)
        add_test(NAME native_gtk_layout_core COMMAND gtk_layout_tests)
    endif()
    # Complete GUI regression includes the native matrices plus session and print preparation.
    # The full native layout/encoded-selection matrices exceeded the aggregate
    # 600-second deadline. Keep their individual deadlines and assertions.
    set_tests_properties(editor_behavior PROPERTIES TIMEOUT 3600)
    add_test(NAME native_macro_core COMMAND ${NS_EDITOR_TEST_COMMAND} --native-core-only)
    set_tests_properties(native_macro_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME native_line_core COMMAND ${NS_EDITOR_TEST_COMMAND} --native-lines-only)
    set_tests_properties(native_line_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME disk_syntax_core COMMAND ${NS_EDITOR_TEST_COMMAND} --syntax-only)
    add_test(NAME disk_commands_core COMMAND ${NS_EDITOR_TEST_COMMAND} --commands-only)
    add_test(NAME completion_core COMMAND ${NS_EDITOR_TEST_COMMAND} --completion-only)
    add_test(NAME npp_compatibility_core COMMAND ${NS_EDITOR_TEST_COMMAND} --npp-only)
    add_test(NAME cross_document_macro_core COMMAND ${NS_EDITOR_TEST_COMMAND} --macro-workflow-only)
    set_tests_properties(cross_document_macro_core PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME native_direction_core COMMAND ${NS_EDITOR_TEST_COMMAND} --native-direction-only)
    add_test(NAME change_history_core COMMAND ${NS_EDITOR_TEST_COMMAND} --change-history-only)
    set_tests_properties(change_history_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    set_tests_properties(native_direction_core PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
    add_test(NAME external_tools_core COMMAND ${NS_EDITOR_TEST_COMMAND} --tools-only)
    add_test(NAME search_compatibility_core COMMAND ${NS_EDITOR_TEST_COMMAND} --search-only)
    add_test(NAME selection_parity_core COMMAND ${NS_EDITOR_TEST_COMMAND} --selection-parity-only)
    add_test(NAME theme_parity_core COMMAND ${NS_EDITOR_TEST_COMMAND} --theme-parity-only)
    add_test(NAME editing_parity_core COMMAND ${NS_EDITOR_TEST_COMMAND} --editing-parity-only)
    add_test(NAME column_editing_core COMMAND ${NS_EDITOR_TEST_COMMAND} --column-only)
    set_tests_properties(column_editing_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME native_language_core COMMAND ${NS_EDITOR_TEST_COMMAND} --native-language-only)
    set_tests_properties(native_language_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME goto_position_core COMMAND ${NS_EDITOR_TEST_COMMAND} --goto-only)
    set_tests_properties(goto_position_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME eol_mode_core COMMAND ${NS_EDITOR_TEST_COMMAND} --eol-only)
    add_test(NAME macro_runner_core COMMAND ${NS_EDITOR_TEST_COMMAND} --macro-runner-only)
    set_tests_properties(macro_runner_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME result_source_search_core COMMAND ${NS_EDITOR_TEST_COMMAND} --result-search-only)
    set_tests_properties(result_source_search_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME run_dialog_core COMMAND ${NS_EDITOR_TEST_COMMAND} --run-dialog-only)
    add_test(NAME six_gap_acceptance COMMAND ${NS_EDITOR_TEST_COMMAND} --six-gaps-only)
    set_tests_properties(six_gap_acceptance PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    add_test(NAME additional_parity_acceptance COMMAND ${NS_EDITOR_TEST_COMMAND} --additional-parity-only)
    set_tests_properties(additional_parity_acceptance PROPERTIES TIMEOUT 240 RUN_SERIAL TRUE)
    set_tests_properties(run_dialog_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(eol_mode_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME utility_panel_parity_core COMMAND ${NS_EDITOR_TEST_COMMAND} --panels-parity-only)
    add_test(NAME preferences_parity_core COMMAND ${NS_EDITOR_TEST_COMMAND} --preferences-parity-only)
    set_tests_properties(preferences_parity_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(utility_panel_parity_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(theme_parity_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(editing_parity_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(selection_parity_core PROPERTIES TIMEOUT 180)
    set_tests_properties(search_compatibility_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(external_tools_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(npp_compatibility_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(completion_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    set_tests_properties(disk_commands_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    set_tests_properties(disk_syntax_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME disk_display_core COMMAND ${NS_EDITOR_TEST_COMMAND} --display-only)
    set_tests_properties(disk_display_core PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    add_test(NAME resource_limits_core COMMAND ${NS_EDITOR_TEST_COMMAND} --limits-only)
    set_tests_properties(resource_limits_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME disk_selection_core COMMAND ${NS_EDITOR_TEST_COMMAND} --selections-only)
    add_test(NAME disk_bookmark_editor COMMAND ${NS_EDITOR_TEST_COMMAND} --bookmarks-only)
    set_tests_properties(disk_bookmark_editor PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    set_tests_properties(disk_selection_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME disk_session_core COMMAND ${NS_EDITOR_TEST_COMMAND} --sessions-only)
    set_tests_properties(disk_session_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME disk_publication_core COMMAND ${NS_EDITOR_TEST_COMMAND} --publication-only)
    set_tests_properties(disk_publication_core PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    add_test(NAME disk_hidden_edits COMMAND ${NS_EDITOR_TEST_COMMAND} --hidden-edits-only)
    set_tests_properties(disk_hidden_edits PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME disk_operations_editor COMMAND ${NS_EDITOR_TEST_COMMAND} --disk-operations-only)
    set_tests_properties(disk_operations_editor PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME udl_compatibility_core COMMAND ${NS_EDITOR_TEST_COMMAND} --udl-only)
    set_tests_properties(udl_compatibility_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME navigation_panel_core COMMAND ${NS_EDITOR_TEST_COMMAND} --symbol-panel-only)
    add_test(NAME main_tabs_core COMMAND ${NS_EDITOR_TEST_COMMAND} --main-tabs-only)
    add_test(NAME visual_workflow_core COMMAND ${NS_EDITOR_TEST_COMMAND} --visual-workflow-only)
    set_tests_properties(visual_workflow_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME view_sync_core COMMAND ${NS_EDITOR_TEST_COMMAND} --view-sync-only)
    add_test(NAME file_operations_core COMMAND ${NS_EDITOR_TEST_COMMAND} --file-parity-only)
    set_tests_properties(file_operations_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    set_tests_properties(view_sync_core PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
    add_test(NAME disk_viewport_core COMMAND ${NS_EDITOR_TEST_COMMAND} --viewport-only)
    set_tests_properties(disk_viewport_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME disk_follow_editor COMMAND ${NS_EDITOR_TEST_COMMAND} --follow-only)
    set_tests_properties(disk_follow_editor PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    set_tests_properties(main_tabs_core PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    add_test(NAME directory_sync_panel COMMAND ${NS_EDITOR_TEST_COMMAND} --extensions-only)
    set_tests_properties(directory_sync_panel PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
    set_tests_properties(navigation_panel_core PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
endif()
