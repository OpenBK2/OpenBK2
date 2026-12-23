# Exercise the real bindings with a keyboard stub and no window or input device.
add_unit_test(DefaultKey System Misc MemoryLib SOURCES ../Bind.cpp)
target_compile_definitions(DefaultKey_test PRIVATE INPUT_STATIC_DEFINE)
