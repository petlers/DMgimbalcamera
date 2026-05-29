# ROS2 视觉检测与达妙电机 MIT 控制项目

基于 ROS2 集成工业相机、MobileNet-SSD 目标检测、达妙电机 MIT 力矩 / 位置 / 速度混合控制的机器人运动与视觉开发平台。

适用于机械臂、云台、移动机器人、视觉伺服等场景。

---

## 一、项目功能

| 模块 | 功能说明 |
|------|----------|
| **工业相机** | 大恒相机图像采集与实时显示 |
| **电机驱动** | 达妙电机串口驱动、使能、位置 / 力矩控制 |
| **MIT 控制** | 柔顺控制算法（位置 + 速度 + 前馈力矩） |
| **轨迹生成** | 正弦轨迹自动生成与电机往复运动 |
| **目标检测** | MobileNet-SSD 轻量化目标检测 |
| **图像加速** | OpenCV 图像处理 + TensorRT 模型加速 |
| **通信协议** | CAN 总线数据通过串口封装传输 |

---

## 二、环境依赖

- ROS2 (Humble / Foxy / Galactic 等)
- OpenCV
- TensorRT
- 达妙电机驱动库
- 大恒相机 SDK (Galaxy SDK)

---

## 三、快速启动

### 1. 启动相机节点

```bash
ros2 run galaxy_camera_ros2 galaxy_camera_node
ros2 run rqt_image_view rqt_image_view
```

### 2、启动达妙电机驱动
```bash
ros2 launch dm_motor_driver dm_motor_launch.py
```

### 3、电机使能
```bash
ros2 topic pub /enable_motor std_msgs/msg/Bool "{data: true}" --once
```

### 4、电机正弦往复控制
```bash
while true; do
  ros2 topic pub /joint_commands sensor_msgs/msg/JointState "{position: [0.3, 0.0]}" --once
  sleep 1
  ros2 topic pub /joint_commands sensor_msgs/msg/JointState "{position: [-0.3, 0.0]}" --once
  sleep 1
done
```

### 4、 启动视觉检测
```bash
ros2 run mobilenet_detector mobilenet_detector
```


