cmake_minimum_required(VERSION 3.10)
project(mobilenet_detector)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic -O2)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(cv_bridge REQUIRED)
find_package(OpenCV REQUIRED)
find_package(std_msgs REQUIRED)
find_package(geometry_msgs REQUIRED)

add_executable(mobilenet_detector_node src/mobilenet_detector.cpp)

ament_target_dependencies(mobilenet_detector_node
  rclcpp
  sensor_msgs
  cv_bridge
  OpenCV
  std_msgs
  geometry_msgs
)

target_include_directories(mobilenet_detector_node PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_link_libraries(mobilenet_detector_node 
  ${OpenCV_LIBS}
)

install(TARGETS mobilenet_detector_node
  DESTINATION lib/${PROJECT_NAME}
)

install(DIRECTORY
  launch
  models
  DESTINATION share/${PROJECT_NAME}/
)

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  set(ament_cmake_copyright_FOUND TRUE)
  set(ament_cmake_cpplint_FOUND TRUE)
  ament_lint_auto_find_test_dependencies()
endif()

ament_package()


add_executable(cable_line_detector src/cable_line_detector.cpp)
target_link_libraries(cable_line_detector ${OpenCV_LIBS})
install(TARGETS cable_line_detector DESTINATION lib/${PROJECT_NAME})


add_executable(cable_curve_detector src/cable_curve_detector_pure.cpp)
target_link_libraries(cable_curve_detector ${OpenCV_LIBS})
install(TARGETS cable_curve_detector DESTINATION lib/${PROJECT_NAME})

add_executable(cable_region_detector src/cable_region_detector.cpp)
target_link_libraries(cable_region_detector ${OpenCV_LIBS})
install(TARGETS cable_region_detector DESTINATION lib/${PROJECT_NAME})