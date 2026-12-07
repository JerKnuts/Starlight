set_project("pso_test")
set_arch("x64")
set_languages("c++20")
add_rules("mode.release")
target("pso_test")
    set_kind("binary")
    add_files("pso_test.cpp")
    add_syslinks("d3d12", "dxgi")

