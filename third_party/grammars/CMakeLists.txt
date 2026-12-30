# SPDX-FileCopyrightText: 2026 The Ord authors
# SPDX-License-Identifier: Apache-2.0

# The grammars are modules that Ord loads when it shows the first text of a language, so that
# they cost nothing at launch. For each one there is a file with its color rules.
include(GNUInstallDirs)
# The same flags in all builds, so that the compiler cache has the code after the first one
foreach(kind DEBUG RELEASE RELWITHDEBINFO)
    set(CMAKE_C_FLAGS_${kind} "-O2 -DNDEBUG")
endforeach()
add_custom_target(ord_grammars)

function(ord_add_grammar name)
    set(source ${PROJECT_SOURCE_DIR}/third_party/grammars)
    set(files ${source}/${name}/src/parser.c)
    if(EXISTS ${source}/${name}/src/scanner.c)
        list(APPEND files ${source}/${name}/src/scanner.c)
    endif()
    add_library(ord_grammar_${name} MODULE ${files})
    target_include_directories(ord_grammar_${name} PRIVATE ${source}/${name}/src)
    set_target_properties(ord_grammar_${name} PROPERTIES PREFIX "" OUTPUT_NAME ${name}
        LIBRARY_OUTPUT_DIRECTORY ${ORD_GRAMMAR_FOLDER} C_STANDARD 11 C_VISIBILITY_PRESET hidden
        AUTOMOC OFF)
    target_compile_options(ord_grammar_${name} PRIVATE -w) # the code of others

    set(rules)
    foreach(file ${ARGN} ${name}/highlights.scm)
        if(EXISTS ${source}/${file})
            list(APPEND rules ${source}/${file})
        endif()
    endforeach()
    if(EXISTS ${PROJECT_SOURCE_DIR}/src/core/queries/${name}.scm)
        list(APPEND rules ${PROJECT_SOURCE_DIR}/src/core/queries/${name}.scm)
    endif()
    add_custom_command(OUTPUT ${ORD_GRAMMAR_FOLDER}/${name}.scm
        COMMAND ${CMAKE_COMMAND} -E cat ${rules} > ${ORD_GRAMMAR_FOLDER}/${name}.scm
        DEPENDS ${rules} VERBATIM)
    add_custom_target(ord_rules_${name} DEPENDS ${ORD_GRAMMAR_FOLDER}/${name}.scm)
    add_dependencies(ord_grammars ord_grammar_${name} ord_rules_${name})
    install(TARGETS ord_grammar_${name} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/ord/grammars)
    install(FILES ${ORD_GRAMMAR_FOLDER}/${name}.scm
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/ord/grammars)
endfunction()

foreach(name bash c csharp css go hcl html java javascript json kotlin markdown markdown_inline
        python rust swift yaml zig)
    ord_add_grammar(${name})
endforeach()
# These begin with the rules of the language that they extend.
ord_add_grammar(cpp c/highlights.scm)
ord_add_grammar(typescript javascript/highlights.scm)
ord_add_grammar(tsx javascript/highlights.scm javascript/highlights-jsx.scm
    typescript/highlights.scm)
