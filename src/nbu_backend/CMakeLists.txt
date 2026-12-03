add_library(nbu_backend STATIC
        asmGenerator/x86CodeGen/x86CodeGen.cpp
)

if(WIN32)
    target_compile_definitions(nbu_backend PUBLIC HOST_OS_ENUM=TargetOS::Windows)
elseif(APPLE)
    target_compile_definitions(nbu_backend PUBLIC HOST_OS_ENUM=TargetOS::MacOS)
else()
    target_compile_definitions(nbu_backend PUBLIC HOST_OS_ENUM=TargetOS::Linux)
endif()

target_include_directories(nbu_backend
        PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/asmGenerator/x86CodeGen
)

target_link_libraries(nbu_backend
        PRIVATE
        nbu_ir
)