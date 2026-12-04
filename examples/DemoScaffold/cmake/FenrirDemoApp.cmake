# fenrir_add_demo_app(<name> SOURCES <files>... [SCRIPTS <dir>] [ASSETS <dirs>...])
#
# Makes the demo app <name> (GLOSSARY.md: demo app): an executable from SOURCES linking FenrirDemoScaffold, with its
# asset root, the folder `assets` beside the executable, holding the shared examples/assets, the demo UI kit's files
# (examples/DemoScaffold/assets) and then each ASSETS directory (relative to the calling CMakeLists.txt), copied over it
# after every build. An app's project file, `<name>.project.json5` beside its CMakeLists.txt (ADR-0084), is copied beside
# the executable too, when the app has one. With the tests on, it registers
# the app's smoke runs in CTest, one per backend: <name>-Smoke-null everywhere, and <name>-Smoke-opengl labelled gl,
# reported skipped without an OpenGL 4.6 context. They pass `--project` with the copied file when there is one.
#
# SCRIPTS names the directory of the app's C# scripts project, `<name>.Scripts.csproj`. With scripting built
# (FENRIR_ENABLE_SCRIPTING) it is built against the scripting SDK and the contracts (Fenrir.Input, Fenrir.Window,
# Fenrir.Assets, Fenrir.Renderer, Fenrir.DebugDraw and the scaffold's Fenrir.Demo, whose folders it gets as -p:Fenrir<Name>ContractDir=,
# and Fenrir.Physics's, Fenrir.Skeleton's, Fenrir.Animation's, Fenrir.Text's, Fenrir.Painter's and Fenrir.UI's too when
# their scripting extensions are built (the scaffold installs the last three for every app), with the Razor components' folder,
# -p:FenrirUIRazorContractDir=), with Fenrir.Demo.Razor.props added (-p:CustomAfterMicrosoftCommonTargets=), which
# imports Fenrir.UI.Razor.InRepo.props and gives a project with .razor files of its own the scaffold's shared Razor
# components (examples/DemoScaffold/Managed/Fenrir.Demo.Razor),
# and copied to `scripts/` beside the executable, with the contracts and what scripting needs at run time; the app's
# sources get FENRIR_DEMO_SCRIPT_ASSEMBLY, its path relative to the executable's directory, for
# DemoConfig::scriptAssembly. Without scripting, SCRIPTS is ignored.
include_guard(GLOBAL)

set(FENRIR_DEMO_SHARED_ASSETS "${CMAKE_CURRENT_LIST_DIR}/../../assets" CACHE INTERNAL "")
# The shared Razor components and the props that adds them to every demo app's scripts project.
set(FENRIR_DEMO_RAZOR_PROPS "${CMAKE_CURRENT_LIST_DIR}/../Managed/Fenrir.Demo.Razor.props" CACHE INTERNAL "")
set(FENRIR_DEMO_RAZOR_DIR "${CMAKE_CURRENT_LIST_DIR}/../Managed/Fenrir.Demo.Razor" CACHE INTERNAL "")

# The scripting extensions the scaffold installs for every app, whose contracts go beside each executable: the
# packages' it installs, with FenrirUI's and the text and painter ones under it where they are built.
set(fenrir_demo_extensions Input Window Assets Renderer DebugDraw)
if(TARGET FenrirUIScripting)
    list(APPEND fenrir_demo_extensions Text Painter UI)
endif()
set(FENRIR_DEMO_SCRIPTING_EXTENSIONS "${fenrir_demo_extensions}" CACHE INTERNAL "The scripting extensions the scaffold installs")

# How many frames each scene runs in a demo app's CTest smoke runs.
set(FENRIR_DEMO_SMOKE_FRAMES 60 CACHE STRING "Frames per scene in the demo apps' CTest smoke runs (FENRIR_DEMO_SMOKE)")

function(fenrir_add_demo_app name)
    cmake_parse_arguments(PARSE_ARGV 1 demo "" "SCRIPTS" "SOURCES;ASSETS")
    if(NOT demo_SOURCES)
        message(FATAL_ERROR "fenrir_add_demo_app(${name}): SOURCES is required")
    endif()
    if(demo_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "fenrir_add_demo_app(${name}): unknown arguments ${demo_UNPARSED_ARGUMENTS}")
    endif()

    add_executable(${name} ${demo_SOURCES})
    target_link_libraries(${name} PRIVATE FenrirDemoScaffold)

    # The asset root: the shared assets first, then the app's own, so an app's file replaces a shared one of its name.
    set(asset_root "$<TARGET_FILE_DIR:${name}>/assets")
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${FENRIR_DEMO_SHARED_ASSETS}" "${asset_root}"
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${FENRIR_DEMO_SCAFFOLD_ASSETS}" "${asset_root}"
        COMMENT "Copying the shared demo assets and the demo UI kit's files into ${name}'s asset root"
        VERBATIM
    )
    foreach(assets_dir IN LISTS demo_ASSETS)
        cmake_path(ABSOLUTE_PATH assets_dir BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE)
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${assets_dir}" "${asset_root}"
            COMMENT "Copying ${name}'s own assets into its asset root"
            VERBATIM
        )
    endforeach()

    # The project file beside the executable, where the smoke runs name it; its empty asset root is the `assets` beside it.
    set(project_file_name "${name}.project.json5")
    set(project_file "${CMAKE_CURRENT_SOURCE_DIR}/${project_file_name}")
    set(project_args "")
    if(EXISTS "${project_file}")
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${project_file}" "$<TARGET_FILE_DIR:${name}>"
            COMMENT "Copying ${name}'s project file beside it"
            VERBATIM
        )
        set(project_args --project "$<TARGET_FILE_DIR:${name}>/${project_file_name}")
    endif()

    if(demo_SCRIPTS AND FENRIR_ENABLE_SCRIPTING)
        fenrir_add_demo_scripts(${name} "${demo_SCRIPTS}")
    elseif(FENRIR_ENABLE_SCRIPTING)
        # The scaffold links the scripting host whenever scripting is built, so an app with no scripts of its own still
        # needs its run-time files and the contracts of the extensions the scaffold installs beside the executable.
        fenrir_deploy_scripting(${name} EXTENSIONS ${FENRIR_DEMO_SCRIPTING_EXTENSIONS})
    endif()

    # Every scene, whatever FENRIR_DEMO_SCENE and FENRIR_DEMO_KEYS the shell has: empty is unset.
    if(FENRIR_BUILD_TESTS)
        add_test(NAME ${name}-Smoke-null COMMAND ${name} ${project_args})
        set_tests_properties(${name}-Smoke-null PROPERTIES
            ENVIRONMENT "FENRIR_DEMO_SMOKE=${FENRIR_DEMO_SMOKE_FRAMES};FENRIR_DEMO_BACKEND=null;FENRIR_DEMO_SCENE=;FENRIR_DEMO_KEYS="
            TIMEOUT 300
            LABELS demo
        )
        # Skipped (exit code 4) without a display or an OpenGL 4.6 core context, as the renderer's GL tests are.
        add_test(NAME ${name}-Smoke-opengl COMMAND ${name} ${project_args})
        set_tests_properties(${name}-Smoke-opengl PROPERTIES
            ENVIRONMENT "FENRIR_DEMO_SMOKE=${FENRIR_DEMO_SMOKE_FRAMES};FENRIR_DEMO_BACKEND=opengl;FENRIR_DEMO_SCENE=;FENRIR_DEMO_KEYS="
            SKIP_RETURN_CODE 4
            TIMEOUT 300
            LABELS "demo;gl"
        )
    endif()
endfunction()

# fenrir_add_demo_scripts(<name> <dir>): builds the demo app <name>'s scripts project <dir>/<name>.Scripts.csproj and
# deploys it, the contracts and scripting's run-time files beside the executable (see fenrir_add_demo_app's SCRIPTS).
function(fenrir_add_demo_scripts name scripts_dir)
    cmake_path(ABSOLUTE_PATH scripts_dir BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE)
    set(project "${scripts_dir}/${name}.Scripts.csproj")
    if(NOT EXISTS "${project}")
        message(FATAL_ERROR "fenrir_add_demo_app(${name}): SCRIPTS has no ${name}.Scripts.csproj in ${scripts_dir}")
    endif()
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${scripts_dir}/*.cs" "${scripts_dir}/*.razor" "${scripts_dir}/*.razor.css")
    list(FILTER sources EXCLUDE REGEX "/(obj|bin)/")
    file(GLOB shared_razor CONFIGURE_DEPENDS "${FENRIR_DEMO_RAZOR_DIR}/*.razor")

    # Built into a folder of its own, then copied beside the executable: the contracts are compile-time only (the host
    # shares its own copies), so the folder holds the scripts alone.
    set(out "${CMAKE_CURRENT_BINARY_DIR}/${name}-scripts")
    # Physics, Skeleton, Animation, Text, Painter and UI are the app's to install, not the scaffold's, but each one's
    # contract is passed like the others when it is built, and the UI's Razor contracts with it.
    set(optional_args "")
    set(optional_depends "")
    foreach(optional IN ITEMS Physics Skeleton Animation Text Painter UI RazorComponents UIRazor)
        string(TOUPPER "${optional}" OPTIONAL_UPPER)
        if(TARGET Fenrir${optional}Contract)
            fenrir_scripting_contract_dll(${optional} optional_dll)
            list(APPEND optional_args "-p:Fenrir${optional}ContractDir=${FENRIR_${OPTIONAL_UPPER}_CONTRACT_DIR}/")
            list(APPEND optional_depends Fenrir${optional}Contract "${optional_dll}")
        endif()
    endforeach()
    add_custom_command(
        OUTPUT "${out}/${name}.Scripts.dll"
        COMMAND "${IRIS_DOTNET_EXECUTABLE}" build "${project}" --configuration Release --output "${out}" -nologo -v:q
            "-p:FenrirScriptingSdk=${FENRIR_SCRIPTING_CONTRACT_DIR}/"
            "-p:FenrirInputContractDir=${FENRIR_INPUT_CONTRACT_DIR}/"
            "-p:FenrirWindowContractDir=${FENRIR_WINDOW_CONTRACT_DIR}/"
            "-p:FenrirAssetsContractDir=${FENRIR_ASSETS_CONTRACT_DIR}/"
            "-p:FenrirRendererContractDir=${FENRIR_RENDERER_CONTRACT_DIR}/"
            "-p:FenrirDebugDrawContractDir=${FENRIR_DEBUGDRAW_CONTRACT_DIR}/"
            "-p:FenrirDemoContractDir=${FENRIR_DEMO_CONTRACT_DIR}/"
            ${optional_args}
            "-p:CustomAfterMicrosoftCommonTargets=${FENRIR_DEMO_RAZOR_PROPS}"
            "-p:BaseIntermediateOutputPath=${CMAKE_CURRENT_BINARY_DIR}/${name}-scripts-obj/"
        DEPENDS ${sources} "${project}" "${FENRIR_DEMO_RAZOR_PROPS}" ${shared_razor}
            FenrirScriptingContract "${FENRIR_SCRIPTING_CONTRACT_DIR}/Fenrir.Scripting.dll"
            "${FENRIR_SCRIPTING_CONTRACT_DIR}/Fenrir.Math.dll"
            FenrirInputContract "${FENRIR_INPUT_CONTRACT_DIR}/Fenrir.Input.dll"
            FenrirWindowContract "${FENRIR_WINDOW_CONTRACT_DIR}/Fenrir.Window.dll"
            FenrirAssetsContract "${FENRIR_ASSETS_CONTRACT_DIR}/Fenrir.Assets.dll"
            FenrirRendererContract "${FENRIR_RENDERER_CONTRACT_DIR}/Fenrir.Renderer.dll"
            FenrirDebugDrawContract "${FENRIR_DEBUGDRAW_CONTRACT_DIR}/Fenrir.DebugDraw.dll"
            FenrirDemoContract "${FENRIR_DEMO_CONTRACT_DIR}/Fenrir.Demo.dll"
            ${optional_depends}
        COMMENT "Building ${name}'s C# scripts"
        VERBATIM
    )
    add_custom_target(${name}Scripts DEPENDS "${out}/${name}.Scripts.dll")
    add_custom_target(${name}DeployScripts
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${name}>/scripts"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${out}/${name}.Scripts.dll" "${out}/${name}.Scripts.deps.json"
            "$<TARGET_FILE_DIR:${name}>/scripts"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${FENRIR_DEMO_CONTRACT_DIR}/Fenrir.Demo.dll"
            "$<TARGET_FILE_DIR:${name}>"
        VERBATIM
    )
    add_dependencies(${name}DeployScripts ${name}Scripts FenrirDemoContract)
    add_dependencies(${name} ${name}DeployScripts)
    target_compile_definitions(${name} PRIVATE FENRIR_DEMO_SCRIPT_ASSEMBLY="scripts/${name}.Scripts.dll")

    # The scaffold installs every package's extension (DemoScripting.cpp), so their contracts go beside the executable.
    fenrir_deploy_scripting(${name} EXTENSIONS ${FENRIR_DEMO_SCRIPTING_EXTENSIONS})
endfunction()
