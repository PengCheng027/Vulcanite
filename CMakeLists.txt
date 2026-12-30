cmake_minimum_required(VERSION 3.20)

# ===== 项目 =====
project(Vulcanite VERSION 0.1.0 LANGUAGES CXX)

# ===== 全局编译选项 =====
if(MSVC)
    add_compile_options(/W3 /utf-8)
else()
    add_compile_options(-Wall -Wextra)
endif()

# Debug 构建定义 VULCANITE_DEBUG(启用日志)与 VULCANITE_ENABLE_ASSERTS(启用断言)
if(CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_CONFIGURATION_TYPES MATCHES "Debug")
    add_compile_definitions(VULCANITE_DEBUG)
    add_compile_definitions(VULCANITE_ENABLE_ASSERTS)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ===== 输出目录统一到 bin/ =====
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

# ===== 第三方库:spdlog (子模块,编译模式) =====
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
add_subdirectory(Vendor/spdlog)

# ===== 第三方库:GLFW (子模块,静态库) =====
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(Vendor/glfw)

# ===== Vulkan SDK (需 VULKAN_SDK 环境变量,缺失时用 setup_vulkan.py 安装) =====
if(NOT DEFINED ENV{VULKAN_SDK})
    message(WARNING "未检测到 VULKAN_SDK 环境变量!请运行: python setup_vulkan.py --auto")
endif()
find_package(Vulkan REQUIRED)

# ===== 第三方库:ImGui (submodule,docking 分支) =====
# ImGui 仓库不自带 CMakeLists,所以不能 add_subdirectory,必须显式列出源码。
set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/Vendor/imgui)

if(EXISTS ${IMGUI_DIR}/imgui.cpp)
    set(IMGUI_SOURCES
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
        ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp
    )

    add_library(imgui STATIC ${IMGUI_SOURCES})

    target_include_directories(imgui PUBLIC
        ${IMGUI_DIR}
        ${IMGUI_DIR}/backends
    )

    # glfw: GLFW/glfw3.h 与链接;Vulkan::Vulkan: vulkan 头 + loader
    target_link_libraries(imgui PUBLIC glfw Vulkan::Vulkan)

    # 第三方代码不参与本项目的警告要求
    if(MSVC)
        target_compile_options(imgui PRIVATE /W0)
    endif()

    # 在 VS 解决方案资源管理器里归到 Vendor/imgui 分组
    source_group(TREE ${IMGUI_DIR} PREFIX "Vendor/imgui" FILES ${IMGUI_SOURCES})

    message(STATUS "ImGui: ${IMGUI_DIR}")
else()
    message(WARNING "未找到 Vendor/imgui,请先执行: git submodule update --init --recursive")
endif()

# ===== 第三方单头文件库:EnTT(header-only ECS)=====
# 文件位置:Vendor/entt/entt.hpp(约 3.6MB 的合并单头文件,包含 ECS 核心 + meta 等全部模块)
set(ENTT_DIR ${CMAKE_SOURCE_DIR}/Vendor/entt)
set(ENTT_HEADER ${ENTT_DIR}/entt.hpp)

if(EXISTS ${ENTT_HEADER})
    # header-only:用 INTERFACE 目标承载 include 路径,不产生编译产物
    add_library(entt INTERFACE)

    # 两个 include 根都提供:
    #   Vendor      → 支持习惯写法 #include <entt/entt.hpp>
    #   Vendor/entt → 支持简写       #include <entt.hpp>
    # SYSTEM:不把 EnTT 内部的模板警告带进本项目 /W3 输出
    target_include_directories(entt SYSTEM INTERFACE
        ${CMAKE_SOURCE_DIR}/Vendor
        ${ENTT_DIR}
    )

    message(STATUS "EnTT: ${ENTT_HEADER}")
else()
    message(WARNING "未找到 Vendor/entt/entt.hpp,请把 EnTT 的单头文件放到 Vendor/entt/entt.hpp")
endif()

# ===== 第三方库:nlohmann/json(git submodule,header-only)=====
# 子模块路径:Vendor/json(source: https://github.com/nlohmann/json.git, 固定在 v3.12.0)
# 头文件入口:single_include/nlohmann/json.hpp → 支持 #include <nlohmann/json.hpp>
# 初始化/更新子模块:git submodule update --init --recursive
set(NLOHMANN_JSON_DIR ${CMAKE_SOURCE_DIR}/Vendor/json)
set(NLOHMANN_JSON_INCLUDE_DIR ${NLOHMANN_JSON_DIR}/single_include)
set(NLOHMANN_JSON_HEADER ${NLOHMANN_JSON_INCLUDE_DIR}/nlohmann/json.hpp)

if(EXISTS ${NLOHMANN_JSON_HEADER})
    add_library(nlohmann_json INTERFACE)
    # SYSTEM:不把 nlohmann/json 内部的模板警告带进本项目输出
    target_include_directories(nlohmann_json SYSTEM INTERFACE ${NLOHMANN_JSON_INCLUDE_DIR})
    message(STATUS "nlohmann/json: ${NLOHMANN_JSON_HEADER}")
else()
    message(WARNING "未找到 Vendor/json/single_include/nlohmann/json.hpp,请执行: git submodule update --init --recursive")
endif()

# ============================================================================
#  着色器:源码收集 + 随构建自动编译(glslc)
#    源码目录:Vulcanite/assets/shader
#    输出目录:Vulcanite/assets/spir_v
#    命名映射:<文件名>.<扩展名>.spv(按完整文件名,保证多套着色器不互相覆盖)
#    例:shader_base.vert -> shader_base.vert.spv   shader_alt.frag -> shader_alt.frag.spv
#  源码未变化时 glslc 不会重复执行(由 DEPENDS 驱动增量)
# ============================================================================
set(SHADER_SRC_DIR ${CMAKE_SOURCE_DIR}/Vulcanite/assets/shader)
set(SHADER_OUT_DIR ${CMAKE_SOURCE_DIR}/Vulcanite/assets/spir_v)

file(GLOB_RECURSE VULCANITE_SHADERS CONFIGURE_DEPENDS
    ${SHADER_SRC_DIR}/*.vert
    ${SHADER_SRC_DIR}/*.frag
    ${SHADER_SRC_DIR}/*.comp
    ${SHADER_SRC_DIR}/*.glsl
)

# 查找 glslc:优先用 FindVulkan 给出的路径,否则从 VULKAN_SDK/Bin 找
if(Vulkan_GLSLC_EXECUTABLE)
    set(GLSLC_EXECUTABLE ${Vulkan_GLSLC_EXECUTABLE})
else()
    find_program(GLSLC_EXECUTABLE NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin")
endif()
if(NOT GLSLC_EXECUTABLE)
    message(FATAL_ERROR "未找到 glslc!请安装 Vulkan SDK 并确保 VULKAN_SDK 环境变量有效(可运行: python setup_vulkan.py --auto)")
endif()
message(STATUS "glslc: ${GLSLC_EXECUTABLE}")

file(MAKE_DIRECTORY ${SHADER_OUT_DIR})

set(SHADER_SPV_OUTPUTS "")
foreach(SHADER_SRC ${VULCANITE_SHADERS})
    get_filename_component(SHADER_EXT  ${SHADER_SRC} EXT)
    get_filename_component(SHADER_NAME ${SHADER_SRC} NAME_WE)
    get_filename_component(SHADER_FILE ${SHADER_SRC} NAME)

    # 输出名 = 源文件名 + ".spv":shader_base.vert -> shader_base.vert.spv
    set(SHADER_SPV ${SHADER_OUT_DIR}/${SHADER_FILE}.spv)

    add_custom_command(
        OUTPUT  ${SHADER_SPV}
        COMMAND ${GLSLC_EXECUTABLE} ${SHADER_SRC} -o ${SHADER_SPV}
        DEPENDS ${SHADER_SRC}
        COMMENT "Compiling shader: ${SHADER_FILE}"
        VERBATIM
    )
    list(APPEND SHADER_SPV_OUTPUTS ${SHADER_SPV})
endforeach()

# ALL:每次构建都参与检查(DEPENDS 未变化则跳过实际编译)
if(SHADER_SPV_OUTPUTS)
    add_custom_target(CompileShaders ALL DEPENDS ${SHADER_SPV_OUTPUTS})
endif()

# ============================================================================
#  引擎静态库 (Vulcanite)
#  收集 Vulcanite/src 下所有源码,排除入口 main.cpp(入口属于应用层)
# ============================================================================
file(GLOB_RECURSE VULCANITE_CPP CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/Vulcanite/src/*.cpp
)
file(GLOB_RECURSE VULCANITE_HPP CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/Vulcanite/src/*.h
)

# 引擎是库,不含 main 入口
list(FILTER VULCANITE_CPP EXCLUDE REGEX "main\\.cpp$")

source_group(TREE ${CMAKE_SOURCE_DIR}/Vulcanite/src PREFIX "Source Files" FILES ${VULCANITE_CPP})
source_group(TREE ${CMAKE_SOURCE_DIR}/Vulcanite/src PREFIX "Header Files" FILES ${VULCANITE_HPP})

# 着色器源码:归入 VS 的 "Shaders" 分组;HEADER_FILE_ONLY 避免 MSVC 尝试编译 GLSL
if(VULCANITE_SHADERS)
    set_source_files_properties(${VULCANITE_SHADERS} PROPERTIES HEADER_FILE_ONLY TRUE)
    source_group(TREE ${SHADER_SRC_DIR} PREFIX "Shaders" FILES ${VULCANITE_SHADERS})
endif()

add_library(Vulcanite STATIC
    ${VULCANITE_CPP}
    ${VULCANITE_HPP}
    ${VULCANITE_SHADERS}
)

# PUBLIC:让链接引擎的目标(SandBox)自动继承依赖与 include 路径
target_link_libraries(Vulcanite PUBLIC spdlog::spdlog glfw Vulkan::Vulkan)
if(TARGET imgui)
    target_link_libraries(Vulcanite PUBLIC imgui)
endif()
if(TARGET entt)
    target_link_libraries(Vulcanite PUBLIC entt)
endif()
if(TARGET nlohmann_json)
    target_link_libraries(Vulcanite PUBLIC nlohmann_json)
endif()
target_include_directories(Vulcanite PUBLIC
    ${CMAKE_SOURCE_DIR}/Vulcanite/src
    ${CMAKE_SOURCE_DIR}/Vendor/glm
    ${CMAKE_SOURCE_DIR}/Vendor/stb
)

# ===== 第三方单头文件库:stb(header-only)=====
# 头文件不参与编译;只把它列进 target_sources 是为了在 VS 解决方案资源管理器里可见,
# 方便点开查看。真正的实现由 Vulcanite/src/Utils/StbImage.cpp 里的
# STB_IMAGE_IMPLEMENTATION 生成(只能在一个 .cpp 里定义,否则重复符号)。
set(VULCANITE_VENDOR_HEADERS
    ${CMAKE_SOURCE_DIR}/Vendor/stb/stb_image.h
)
if(EXISTS ${CMAKE_SOURCE_DIR}/Vendor/stb/stb_image_write.h)
    list(APPEND VULCANITE_VENDOR_HEADERS ${CMAKE_SOURCE_DIR}/Vendor/stb/stb_image_write.h)
endif()
source_group(TREE ${CMAKE_SOURCE_DIR}/Vendor/stb PREFIX "Vendor" FILES ${VULCANITE_VENDOR_HEADERS})
target_sources(Vulcanite PRIVATE ${VULCANITE_VENDOR_HEADERS})

# ===== EnTT 单头文件(仅为了在 VS 解决方案资源管理器里可见,不参与编译)=====
if(EXISTS ${ENTT_HEADER})
    source_group(TREE ${ENTT_DIR} PREFIX "Vendor/entt" FILES ${ENTT_HEADER})
    target_sources(Vulcanite PRIVATE ${ENTT_HEADER})
endif()

# ===== nlohmann/json 单头文件(仅为了在 VS 解决方案资源管理器里可见,不参与编译)=====
if(EXISTS ${NLOHMANN_JSON_HEADER})
    source_group(TREE ${NLOHMANN_JSON_DIR} PREFIX "Vendor/json" FILES ${NLOHMANN_JSON_HEADER})
    target_sources(Vulcanite PRIVATE ${NLOHMANN_JSON_HEADER})
endif()

# ============================================================================
#  示例应用 (SandBox) —— 引擎的使用者
# ============================================================================
file(GLOB_RECURSE SANDBOX_CPP CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/SandBox/src/*.cpp
)
file(GLOB_RECURSE SANDBOX_HPP CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/SandBox/src/*.h
)

source_group(TREE ${CMAKE_SOURCE_DIR}/SandBox/src PREFIX "Source Files" FILES ${SANDBOX_CPP})
source_group(TREE ${CMAKE_SOURCE_DIR}/SandBox/src PREFIX "Header Files" FILES ${SANDBOX_HPP})

add_executable(SandBox
    ${SANDBOX_CPP}
    ${SANDBOX_HPP}
)

target_link_libraries(SandBox PRIVATE Vulcanite)

# 确保 spv 编译完成后,再执行下面的资产复制
if(TARGET CompileShaders)
    add_dependencies(SandBox CompileShaders)
endif()

# ===== 构建后把 spir_v(着色器编译产物)复制到 exe 旁边 =====
add_custom_command(TARGET SandBox POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${SHADER_OUT_DIR}
    $<TARGET_FILE_DIR:SandBox>/assets/spir_v
    COMMENT "Copying spir_v to SandBox output directory"
)

# ===== 构建后把 textures 复制到 exe 旁边(运行时用相对路径 assets/textures/... 读取)=====
if(EXISTS ${CMAKE_SOURCE_DIR}/Vulcanite/assets/textures)
    add_custom_command(TARGET SandBox POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/Vulcanite/assets/textures
        $<TARGET_FILE_DIR:SandBox>/assets/textures
        COMMENT "Copying textures to SandBox output directory"
    )
endif()

# ===== VS 调试时工作目录设为 exe 所在目录(相对路径 assets/... 直接命中) =====
set_target_properties(SandBox PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY $<TARGET_FILE_DIR:SandBox>
)

# ============================================================================
#  独立可执行项目:VulcaniteInut (exe,可单独运行)
#  目前只包含一个最小入口;后续可在此项目里接 ImGuiLayer / 自己的示例层。
# ============================================================================
file(GLOB_RECURSE VULCANITE_INUT_CPP CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/VulcaniteInut/src/*.cpp
)
file(GLOB_RECURSE VULCANITE_INUT_HPP CONFIGURE_DEPENDS
    ${CMAKE_SOURCE_DIR}/VulcaniteInut/src/*.h
)

if(NOT VULCANITE_INUT_CPP)
    message(FATAL_ERROR "VulcaniteInut/src 下没有源码,无法创建 VulcaniteInut 可执行项目")
endif()

source_group(TREE ${CMAKE_SOURCE_DIR}/VulcaniteInut/src PREFIX "Source Files" FILES ${VULCANITE_INUT_CPP})
source_group(TREE ${CMAKE_SOURCE_DIR}/VulcaniteInut/src PREFIX "Header Files" FILES ${VULCANITE_INUT_HPP})

# ===== ImGuizmo (vendored, MIT): ViewPort 变换 Gizmo =====
set(IMGUIZMO_DIR ${CMAKE_SOURCE_DIR}/Vendor/ImGuizmo)
set(IMGUIZMO_SOURCES
    ${IMGUIZMO_DIR}/ImGuizmo.cpp
    ${IMGUIZMO_DIR}/ImGuizmo.h
)
if(EXISTS ${IMGUIZMO_DIR}/ImGuizmo.cpp)
    message(STATUS "ImGuizmo: ${IMGUIZMO_DIR}")
    source_group(TREE ${IMGUIZMO_DIR} PREFIX "Vendor/ImGuizmo" FILES ${IMGUIZMO_SOURCES})
    if(MSVC)
        # 第三方代码不参与本项目的警告要求
        set_source_files_properties(${IMGUIZMO_DIR}/ImGuizmo.cpp PROPERTIES COMPILE_OPTIONS "/W0")
    endif()
else()
    message(WARNING "未找到 Vendor/ImGuizmo,ViewPort 变换 Gizmo 将无法编译")
endif()

add_executable(VulcaniteInut
    ${VULCANITE_INUT_CPP}
    ${VULCANITE_INUT_HPP}
    ${IMGUIZMO_SOURCES}
)

target_link_libraries(VulcaniteInut PRIVATE Vulcanite)

# 允许 VulcaniteInut 源码用项目相对路径包含自己的头文件,例如 "Window/EditorWindow.h"。
# (带引号的 include 先相对“当前文件所在目录”找,所以子文件夹里的 .cpp 直接写 "Window/EditorWindow.h"
#  是找不到的;加上 src 作为 include 根之后就能解析)
target_include_directories(VulcaniteInut PRIVATE ${CMAKE_SOURCE_DIR}/VulcaniteInut/src)
target_include_directories(VulcaniteInut PRIVATE ${IMGUIZMO_DIR})

# 先编译着色器,再复制资产(与 SandBox 逻辑保持一致,保证 exe 可独立运行)
if(TARGET CompileShaders)
    add_dependencies(VulcaniteInut CompileShaders)
endif()

add_custom_command(TARGET VulcaniteInut POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${SHADER_OUT_DIR}
    $<TARGET_FILE_DIR:VulcaniteInut>/assets/spir_v
    COMMENT "Copying spir_v to VulcaniteInut output directory"
)

if(EXISTS ${CMAKE_SOURCE_DIR}/Vulcanite/assets/textures)
    add_custom_command(TARGET VulcaniteInut POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/Vulcanite/assets/textures
        $<TARGET_FILE_DIR:VulcaniteInut>/assets/textures
        COMMENT "Copying textures to VulcaniteInut output directory"
    )
endif()

set_target_properties(VulcaniteInut PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY $<TARGET_FILE_DIR:VulcaniteInut>
)

# ===== 让 VS 默认以 SandBox 作为启动项目(否则会尝试运行 Vulcanite.lib 而报"不是 Win32 程序") =====
set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT SandBox)
