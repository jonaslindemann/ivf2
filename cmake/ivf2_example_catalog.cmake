# ivf2_example_catalog.cmake - the example launcher's catalog
#
# ivf2_write_example_catalog(<launcher target>
#     INDEX <docs/docs/examples/index.md> EXAMPLES_DIR <examples/> THUMBNAILS_DIR <png dir>
#     DOCS_URL <base URL of the published user guide>)
#
# Reads the example index of the user guide (one "## Section" per hall, a table
# "| Example | Shows | Guide |" per section) and the examples registered with
# ivf2_example_subdirectory() (global property IVF2_EXAMPLE_TARGETS), then
#  - writes <launcher dir>/launcher/catalog.json (file(GENERATE), so executable names are
#    resolved per configuration: Debug postfix, .exe),
#  - adds the target <launcher target>_data, which copies each example's sources to
#    <launcher dir>/launcher/src/<name>/ and the thumbnails to <launcher dir>/launcher/thumbs/.
#
# Examples listed in the index but not built get "available": false and what they need;
# built examples missing from the index go to the hall "Unsorted" with a warning.

# Options that turn examples on, for examples listed in the index but not built. Names
# not listed here (cursor1, ...) are in examples/ but not in the build.
set(_ivf2_catalog_requires
    "assimp1=IVF2_WITH_ASSIMP=ON"
    "music_scene1=IVF2_BUILD_MUSIC=ON"
    "rigid_body1=IVF2_BUILD_PHYSICS=ON"
    "physics_joints1=IVF2_BUILD_PHYSICS=ON"
    "physics_sandbox1=IVF2_BUILD_PHYSICS=ON and IVF2_BUILD_VIS=ON"
    "vis_readers1=IVF2_BUILD_VIS=ON and IVF2_WITH_VTK_XML=ON"
    "vis_*=IVF2_BUILD_VIS=ON")

function(_ivf2_catalog_requires name out)
    set(result "not part of the build (examples/CMakeLists.txt)")
    foreach(entry IN LISTS _ivf2_catalog_requires)
        string(FIND "${entry}" "=" eq)
        string(SUBSTRING "${entry}" 0 ${eq} pattern)
        math(EXPR start "${eq} + 1")
        string(SUBSTRING "${entry}" ${start} -1 option)
        string(REPLACE "*" ".*" regex "^${pattern}$")
        if(name MATCHES "${regex}")
            set(result "${option}")
            break()
        endif()
    endforeach()
    set(${out} "${result}" PARENT_SCOPE)
endfunction()

# A string as a JSON string literal.
function(_ivf2_json_string value out)
    string(REPLACE "\\" "\\\\" value "${value}")
    string(REPLACE "\"" "\\\"" value "${value}")
    string(REPLACE "\t" " " value "${value}")
    set(${out} "\"${value}\"" PARENT_SCOPE)
endfunction()

# Guide link of the index (relative to docs/docs/examples/) as a URL of the published guide.
function(_ivf2_guide_url link base out)
    set(anchor "")
    string(FIND "${link}" "#" hash)
    if(hash GREATER_EQUAL 0)
        string(SUBSTRING "${link}" ${hash} -1 anchor)
        string(SUBSTRING "${link}" 0 ${hash} link)
    endif()
    if(link STREQUAL "" OR link MATCHES "^https?://")
        set(${out} "${link}${anchor}" PARENT_SCOPE)
        return()
    endif()
    cmake_path(SET page NORMALIZE "examples/${link}")
    string(REGEX REPLACE "\\.md$" "" page "${page}")
    string(REGEX REPLACE "(^|/)index$" "" page "${page}")
    if(NOT page STREQUAL "")
        string(APPEND page "/")
    endif()
    set(${out} "${base}${page}${anchor}" PARENT_SCOPE)
endfunction()

# Files of an example shown by the launcher: the main source first, CMakeLists.txt last.
function(_ivf2_catalog_sources dir name out)
    file(GLOB files RELATIVE "${dir}" "${dir}/*.cpp" "${dir}/*.h" "${dir}/*.hpp" "${dir}/*.md")
    list(SORT files)
    foreach(main ${name}.cpp main.cpp)
        if(main IN_LIST files)
            list(REMOVE_ITEM files ${main})
            list(PREPEND files ${main})
            break()
        endif()
    endforeach()
    if(EXISTS "${dir}/CMakeLists.txt")
        list(APPEND files CMakeLists.txt)
    endif()
    set(${out} "${files}" PARENT_SCOPE)
endfunction()

function(ivf2_write_example_catalog launcher)
    cmake_parse_arguments(ARG "" "INDEX;EXAMPLES_DIR;THUMBNAILS_DIR;DOCS_URL" "" ${ARGN})
    get_property(registered GLOBAL PROPERTY IVF2_EXAMPLE_TARGETS)

    # Rebuild the catalog when the index changes.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ARG_INDEX}")

    # Lines of the index. Semicolons and brackets would confuse CMake's lists: replace them
    # while splitting and restore them per line.
    file(READ "${ARG_INDEX}" text)
    string(REPLACE "\r" "" text "${text}")
    string(REPLACE ";" "<ivf2-semi>" text "${text}")
    string(REPLACE "[" "<ivf2-lb>" text "${text}")
    string(REPLACE "]" "<ivf2-rb>" text "${text}")
    string(REPLACE "\n" ";" lines "${text}")

    set(halls "")
    set(hall "")
    set(listed "")
    set(exhibits_json "")
    set(source_dirs "")
    set(row_count 0)

    foreach(line IN LISTS lines)
        if(line MATCHES "^## +(.+)$")
            string(STRIP "${CMAKE_MATCH_1}" hall)
            if(hall STREQUAL "Running the examples")
                set(hall "")
            else()
                list(APPEND halls "${hall}")
            endif()
            continue()
        endif()
        if(hall STREQUAL "" OR NOT line MATCHES "^ *\\| *`")
            continue()
        endif()

        # | `name`[, `name2`] | shows | guide |
        string(REPLACE "|" ";" cells "${line}")
        list(LENGTH cells cell_count)
        if(cell_count LESS 3)
            message(FATAL_ERROR "Example catalog: cannot read the table row '${line}' in ${ARG_INDEX}")
        endif()
        list(GET cells 1 names_cell)
        list(GET cells 2 shows)
        set(guide_cell "")
        if(cell_count GREATER 3)
            list(GET cells 3 guide_cell)
        endif()
        foreach(var shows guide_cell)
            string(REPLACE "<ivf2-semi>" ";" ${var} "${${var}}")
            string(REPLACE "<ivf2-lb>" "[" ${var} "${${var}}")
            string(REPLACE "<ivf2-rb>" "]" ${var} "${${var}}")
            string(STRIP "${${var}}" ${var})
        endforeach()
        string(REPLACE "`" "" shows "${shows}")
        string(REGEX REPLACE "\\[([^]]*)\\]\\([^)]*\\)" "\\1" shows "${shows}") # links -> text
        set(guide "")
        set(guide_title "")
        if(guide_cell MATCHES "\\[([^]]*)\\]\\(([^)]+)\\)")
            set(guide_title "${CMAKE_MATCH_1}")
            _ivf2_guide_url("${CMAKE_MATCH_2}" "${ARG_DOCS_URL}" guide)
        endif()

        string(REGEX MATCHALL "`[^`]+`" names "${names_cell}")
        foreach(quoted IN LISTS names)
            string(REPLACE "`" "" name "${quoted}")
            list(APPEND listed ${name})
            math(EXPR row_count "${row_count} + 1")

            if(name IN_LIST registered)
                set(available true)
                set(exe "$<TARGET_FILE_NAME:${name}>")
                set(requires "")
            else()
                set(available false)
                set(exe "")
                _ivf2_catalog_requires(${name} requires)
            endif()
            _ivf2_catalog_sources("${ARG_EXAMPLES_DIR}/${name}" ${name} files)
            if(files)
                list(APPEND source_dirs ${name})
            endif()
            set(sources_json "")
            foreach(f IN LISTS files)
                if(NOT sources_json STREQUAL "")
                    string(APPEND sources_json ", ")
                endif()
                string(APPEND sources_json "\"src/${name}/${f}\"")
            endforeach()
            set(thumb "")
            if(EXISTS "${ARG_THUMBNAILS_DIR}/${name}.png")
                set(thumb "thumbs/${name}.png")
            endif()

            _ivf2_json_string("${name}" j_name)
            _ivf2_json_string("${hall}" j_hall)
            _ivf2_json_string("${shows}" j_shows)
            _ivf2_json_string("${guide}" j_guide)
            _ivf2_json_string("${guide_title}" j_guide_title)
            _ivf2_json_string("${requires}" j_requires)
            if(NOT exhibits_json STREQUAL "")
                string(APPEND exhibits_json ",\n")
            endif()
            string(APPEND exhibits_json
                "    {\"name\": ${j_name}, \"hall\": ${j_hall}, \"shows\": ${j_shows},\n"
                "     \"guide\": ${j_guide}, \"guideTitle\": ${j_guide_title},\n"
                "     \"exe\": \"${exe}\", \"sources\": [${sources_json}],\n"
                "     \"thumb\": \"${thumb}\", \"available\": ${available}, \"requires\": ${j_requires}}")
        endforeach()
    endforeach()

    if(row_count EQUAL 0)
        message(FATAL_ERROR "Example catalog: no examples found in ${ARG_INDEX}")
    endif()

    # Built examples the index does not list
    set(unsorted "")
    foreach(name IN LISTS registered)
        if(NOT name IN_LIST listed)
            list(APPEND unsorted ${name})
        endif()
    endforeach()
    if(unsorted)
        string(REPLACE ";" ", " unsorted_text "${unsorted}")
        message(WARNING "Example catalog: ${unsorted_text} not listed in ${ARG_INDEX}; "
                        "the launcher shows them in the hall \"Unsorted\"")
        list(APPEND halls "Unsorted")
        foreach(name IN LISTS unsorted)
            _ivf2_catalog_sources("${ARG_EXAMPLES_DIR}/${name}" ${name} files)
            list(APPEND source_dirs ${name})
            set(sources_json "")
            foreach(f IN LISTS files)
                if(NOT sources_json STREQUAL "")
                    string(APPEND sources_json ", ")
                endif()
                string(APPEND sources_json "\"src/${name}/${f}\"")
            endforeach()
            set(thumb "")
            if(EXISTS "${ARG_THUMBNAILS_DIR}/${name}.png")
                set(thumb "thumbs/${name}.png")
            endif()
            string(APPEND exhibits_json ",\n"
                "    {\"name\": \"${name}\", \"hall\": \"Unsorted\", \"shows\": \"\",\n"
                "     \"guide\": \"\", \"guideTitle\": \"\",\n"
                "     \"exe\": \"$<TARGET_FILE_NAME:${name}>\", \"sources\": [${sources_json}],\n"
                "     \"thumb\": \"${thumb}\", \"available\": true, \"requires\": \"\"}")
        endforeach()
    endif()

    set(halls_json "")
    foreach(h IN LISTS halls)
        _ivf2_json_string("${h}" j_h)
        if(NOT halls_json STREQUAL "")
            string(APPEND halls_json ", ")
        endif()
        string(APPEND halls_json "${j_h}")
    endforeach()

    set(out_dir "$<TARGET_FILE_DIR:${launcher}>/launcher")
    file(GENERATE OUTPUT "${out_dir}/catalog.json" CONTENT
        "{\n  \"version\": 1,\n  \"halls\": [${halls_json}],\n  \"exhibits\": [\n${exhibits_json}\n  ]\n}\n")

    # Sources and thumbnails next to the launcher
    if(CMAKE_VERSION VERSION_LESS 3.26)
        set(copy_dir copy_directory)
    else()
        set(copy_dir copy_directory_if_different)
    endif()
    set(commands "")
    list(REMOVE_DUPLICATES source_dirs)
    foreach(name IN LISTS source_dirs)
        _ivf2_catalog_sources("${ARG_EXAMPLES_DIR}/${name}" ${name} files)
        list(TRANSFORM files PREPEND "${ARG_EXAMPLES_DIR}/${name}/")
        list(APPEND commands COMMAND ${CMAKE_COMMAND} -E make_directory "${out_dir}/src/${name}"
                             COMMAND ${CMAKE_COMMAND} -E copy_if_different ${files} "${out_dir}/src/${name}")
    endforeach()
    add_custom_target(${launcher}_data
        ${commands}
        COMMAND ${CMAKE_COMMAND} -E ${copy_dir} "${ARG_THUMBNAILS_DIR}" "${out_dir}/thumbs"
        COMMENT "Copying example sources and thumbnails for ${launcher}"
        VERBATIM)
    set_target_properties(${launcher}_data PROPERTIES FOLDER "examples")
    add_dependencies(${launcher} ${launcher}_data)
    if(registered)
        add_dependencies(${launcher} ${registered})
    endif()
endfunction()
