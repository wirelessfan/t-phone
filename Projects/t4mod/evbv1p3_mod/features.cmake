add_compile_definitions(U560_COMMUNICATION_MODULE=1)

list(APPEND T4MOD_PRODUCT_COMPILE_DEFINITIONS
    ENABLE_U560_BATTERY_POWER=0
    CHARGE_EN_GPIO=10
)
if(DEFINED PRODUCT_PRIVATE_COMPONENTS)
    foreach(component_dir IN LISTS PRODUCT_PRIVATE_COMPONENTS)
        if(NOT EXISTS "${component_dir}/component.cmake")
            message(FATAL_ERROR "Private component is missing component.cmake: ${component_dir}")
        endif()
        include("${component_dir}/component.cmake")
    endforeach()
endif()
