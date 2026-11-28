# Deploy Qt runtime files next to the executable for a self-contained Windows build.
# macOS and Linux use their native deployment tools in build.ps1 / package commands.

if(WIN32)
    get_filename_component(_qt_prefix "${Qt6Core_DIR}/../../../" ABSOLUTE)
    if(NOT _qt_deploy_runtime OR NOT EXISTS "${_qt_deploy_runtime}")
        set(_qt_deploy_runtime "${_qt_prefix}/bin/windeployqt.exe"
            CACHE FILEPATH "Path to windeployqt.exe" FORCE)
    endif()

    if(EXISTS "${_qt_deploy_runtime}")
        # 裁剪 windeployqt 的产物：
        #   --no-translations        本程序没有 .qm 翻译文件
        #   --no-system-d3d-compiler 不部署系统 D3D 编译器 d3dcompiler_47.dll（Widgets 用不到）
        #   --no-opengl-sw           未使用软件 OpenGL（opengl32sw.dll 约 20 MB）
        # 注意：--no-system-d3d-compiler 并**不**阻止 dxcompiler.dll / dxil.dll 的部署
        #       （Qt 6.10 实测仍会部署，见下方 DXC 处理段）。
        # 必须保留：Qt6Svg.dll、imageformats/qsvg.dll、iconengines/qsvgicon.dll
        #           —— 界面 QSS 通过 :/arrow-up.svg 使用 SVG，删掉会导致图标/箭头丢失。
        # 下面的裁剪脚本只触碰 sqldrivers 目录与 dxcompiler/dxil，其它插件目录一律不动。
        set(_qt_trim_script "${CMAKE_CURRENT_BINARY_DIR}/deploy_qt_trim.cmake")
        file(WRITE "${_qt_trim_script}" [=[
# 由 cmake/DeployQt.cmake 生成，仅用于裁剪 windeployqt 产出的无用 SQL 驱动。
# 特点：
#   * 只保留 sqldrivers 下文件名以 qsqlite 开头的驱动（Release 环境即 qsqlite.dll）；
#   * 目录不存在、插件不存在都不报错（可重入，支持重复构建/增量构建）；
#   * 只删除 sqldrivers 内的 *.dll，不碰 imageformats/iconengines 等其它目录。
if(NOT DEFINED _qt_deploy_dir OR NOT IS_DIRECTORY "${_qt_deploy_dir}")
    return()
endif()

set(_qt_sql_dir "${_qt_deploy_dir}/sqldrivers")
if(IS_DIRECTORY "${_qt_sql_dir}")
    file(GLOB _qt_sql_plugins "${_qt_sql_dir}/*.dll")
    foreach(_qt_plugin IN LISTS _qt_sql_plugins)
        get_filename_component(_qt_plugin_name "${_qt_plugin}" NAME)
        string(TOLOWER "${_qt_plugin_name}" _qt_plugin_lower)
        if(_qt_plugin_lower MATCHES "^qsqlite")
            message(STATUS "DeployQt: keeping SQL driver ${_qt_plugin_name}")
        else()
            file(REMOVE "${_qt_plugin}")
            message(STATUS "DeployQt: removed unused SQL driver ${_qt_plugin_name}")
        endif()
    endforeach()
endif()

# Qt6Svg.dll 与 SVG 插件必须存在，否则界面箭头等 SVG 图标会失效。
set(_qt_required
    "${_qt_deploy_dir}/Qt6Svg.dll"
    "${_qt_deploy_dir}/imageformats/qsvg.dll"
    "${_qt_deploy_dir}/iconengines/qsvgicon.dll")
foreach(_qt_file IN LISTS _qt_required)
    if(EXISTS "${_qt_file}")
        message(STATUS "DeployQt: verified ${_qt_file}")
    else()
        message(WARNING "DeployQt: expected SVG runtime file is missing: ${_qt_file}")
    endif()
endforeach()

# DXC 着色器编译器只有 Qt Quick / QRhi 的 D3D12 后端在运行时会动态加载：
#   dxcompiler.dll 约 24 MB、dxil.dll 约 1.4 MB。
# 本程序是纯 Qt Widgets + QSS，导入表里没有这两个 DLL（可用
# `objdump -p ModbusMonitor.exe Qt6Gui.dll | findstr /i dx` 复核）。
# Qt 6.10 的 windeployqt 即使带 --no-system-d3d-compiler 仍会部署它们
# （该开关管的是 d3dcompiler_47.dll）；对应的 --no-system-dxc-compiler
# 在较老的 Qt 上会因“未知选项”直接报错退出，所以这里用“部署后删除”
# 这一与 Qt 版本无关的做法。若将来改用 Qt Quick，请删掉这一段。
foreach(_qt_file IN ITEMS
        "${_qt_deploy_dir}/dxcompiler.dll"
        "${_qt_deploy_dir}/dxil.dll")
    if(EXISTS "${_qt_file}")
        file(REMOVE "${_qt_file}")
        message(STATUS "DeployQt: removed unused DXC runtime ${_qt_file}")
    endif()
endforeach()
]=])
        add_custom_command(TARGET ModbusMonitor POST_BUILD
            COMMAND "${_qt_deploy_runtime}"
                --no-translations
                --no-system-d3d-compiler
                --no-opengl-sw
                "$<TARGET_FILE:ModbusMonitor>"
            COMMAND "${CMAKE_COMMAND}"
                "-D_qt_deploy_dir=$<TARGET_FILE_DIR:ModbusMonitor>"
                -P "${_qt_trim_script}"
            COMMENT "Deploying Qt runtime and trimming unused SQL drivers"
            VERBATIM
        )
    else()
        message(WARNING
            "windeployqt.exe not found at ${_qt_deploy_runtime}; "
            "the executable will be built without Qt runtime deployment.")
    endif()
endif()
