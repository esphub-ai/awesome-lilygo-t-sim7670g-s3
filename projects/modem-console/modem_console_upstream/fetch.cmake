include(FetchContent)

FetchContent_Declare(esp_protocols_modem_console
    URL https://github.com/espressif/esp-protocols/archive/84c29095ad5631c21f479f928582568a6ab1a824.tar.gz
    URL_HASH SHA256=754922bfda5403731a31f27b66854d77c0347a4af51e31a82ac722dc97ae8557
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    PATCH_COMMAND git apply --no-index --ignore-space-change --whitespace=nowarn "${CMAKE_CURRENT_LIST_DIR}/esphub.patch"
)
FetchContent_MakeAvailable(esp_protocols_modem_console)

set(_mc_dir "${esp_protocols_modem_console_SOURCE_DIR}/components/esp_modem/examples/modem_console/main")
set(modem_console_sources
    "${_mc_dir}/modem_console_main.cpp"
    "${_mc_dir}/console_helper.cpp"
    "${_mc_dir}/command/my_module_dce.cpp"
    "${_mc_dir}/httpget_handle.c"
    "${_mc_dir}/ping_handle.c"
)
set(modem_console_include_dirs
    "${_mc_dir}"
    "${_mc_dir}/command"
)
set_source_files_properties("${_mc_dir}/modem_console_main.cpp" PROPERTIES
    COMPILE_DEFINITIONS app_main=modem_console_upstream_main
)
