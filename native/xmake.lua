set_project("LSCNativeBridge")
set_arch("x64")
set_languages("c++23")
add_rules("mode.debug", "mode.release", "mode.releasedbg")
option("commonlibsf_dir")
    set_default("deps/commonlibsf")
    set_showmenu(true)
option_end()
option("diagnostic_no_gameplay_reads")
    set_default(false)
    set_showmenu(true)
option_end()
option("diagnostic_no_save_selection")
    set_default(false)
    set_showmenu(true)
option_end()
includes(path.join(os.getenv("LSC_COMMONLIBSF") or "deps/commonlibsf", "xmake.lua"))
target("LSCNativeBridge")
    add_rules("commonlibsf.plugin", {
        name = "Transit Report Native Bridge",
        author = "Transit Report",
        description = "Experimental read-only player snapshot for loading-screen information"
    })
    add_files("src/*.cpp")
    -- The repository's VERSION file is the only place the plugin version is set.
    on_load(function (target)
        local version = io.readfile(path.join(os.projectdir(), "..", "VERSION")):trim()
        target:set("version", version)
        target:add("defines", 'TR_VERSION="' .. version .. '"')
    end)
    if has_config("diagnostic_no_gameplay_reads") then
        add_defines("LSC_DIAGNOSTIC_NO_GAMEPLAY_READS")
    end
    if has_config("diagnostic_no_save_selection") then
        add_defines("LSC_DIAGNOSTIC_NO_SAVE_SELECTION")
    end
    add_syslinks("user32","shell32","ole32","windowscodecs","xaudio2")
    set_installdir("staged")
