cmake_minimum_required(VERSION 3.21)
project(DetectionUiBench LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2)
qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(DetectionUiBench main.cpp)
qt_add_qml_module(DetectionUiBench
    URI DetectionBench
    VERSION 1.0
    QML_FILES Main.qml DetectionToggle.qml MockDetectionController.qml
)
target_link_libraries(DetectionUiBench PRIVATE Qt6::Quick Qt6::QuickControls2)

if(ANDROID)
    set_target_properties(DetectionUiBench PROPERTIES
        QT_ANDROID_PACKAGE_NAME "org.qtproject.detectionuibench"
        QT_ANDROID_APP_NAME "Detection UI Bench"
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 35
        QT_ANDROID_COMPILE_SDK_VERSION 35
    )
endif()
