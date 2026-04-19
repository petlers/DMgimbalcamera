### ==================  具体运行步骤 ======================== ###

### 一、摄像头节点
ros2 run galaxy_camera_ros2 galaxy_camera_node
ros2 run rqt_image_view rqt_image_view

### 二、电机节点
### 1
ros2 launch dm_motor_driver dm_motor_launch.py
[dm_motor_node-1] [INFO] [1775572959.108838784] [dm_motor_driver]: 已连接串口: /dev/ttyACM0 @ 921600
[dm_motor_node-1] [INFO] [1775572959.110756263] [dm_motor_driver]: 添加电机 ID=1, Type=0
[dm_motor_node-1] [INFO] [1775572959.110923532] [dm_motor_driver]: 添加电机 ID=2, Type=0
[dm_motor_node-1] [INFO] [1775572959.114502267] [dm_motor_driver]: 达妙电机驱动节点启动完成


### 2 使能
ros2 topic pub /enable_motor std_msgs/msg/Bool "{data: true}" --once
##
[dm_motor_node-1] [INFO] [1775572987.238995872] [dm_motor_driver]: 电机 1 已使能
[dm_motor_node-1] [INFO] [1775572987.339810327] [dm_motor_driver]: 电机 2 已使能

### 3 连续发送正弦波
while true; do
  ros2 topic pub /joint_commands sensor_msgs/msg/JointState "{position: [0.3, 0.0]}" --once
  sleep 1
  ros2 topic pub /joint_commands sensor_msgs/msg/JointState "{position: [-0.3, 0.0]}" --once
  sleep 1
done

### 三、Mobilenet视觉检测节点
ros2 mobilenet_detector mobilenet_detector





### ======================================== MIT算法 ========================================== ###

### MIT 控制公式   
MIT是直接控制 力矩 + 位置 + 速度 的混合控制
              τ= τff + Kp⋅(p_target−p_actual)+Kd⋅(v_target−v_actual) 

定义：
τff：前馈力矩 tau
Kp：位置刚度 
Kd：速度阻尼
p_target−p_actual  目标位置 - 实际位置

​代码中
self.controller.controlMIT(motor2, self.default_kp, self.default_kd, pos, vel, tau)


在dm_motor_lib.py里的Motor类里
这三个是当前位置速度力矩的当前值
self.state_q = float(0)
self.state_dq = float(0)
self.state_tau = float(0)




### 前馈力矩
当tau为0时，就纯反馈控制
tau就是用来提前补偿负载

机械臂场景下：
当电机垂直安装时，tau为0就没有重力补偿，电机会在重力作用下一直往下掉，位置环要产生很大误差才能拉住。

所以需要加上重力前馈来抵消重力下坠

                         τff = mg ⋅ L ⋅ sin(θ)

mg：负载重量
L ：质心到旋转轴的距离     
θ ：当前俯仰角（水平=0，向上+，向下-），   由 motor2.getPosition() 获取

### 目标位置的公式

                                p(t)=A⋅sin(ωt)

A： 摆幅   self.sway_amplitude
T： 周期   self.sway_period
t: 经过时间     elapsed
ω: 角频率  2*math.pi / self.sway_period





### 目标速度的公式 = 目标位置对时间的求导

                               v(t)=Aω⋅cos(ωt)


如果将目标速度设置为0
会导致整个系统的速度部分变成纯阻力，电机”刹车“自己    Kd ⋅ (0 - v_actual) = -Kd ⋅ v_actual
会严重影响位置环的跟踪
为什么？
比如位置环输出正向推力，而速度环一直反向刹车（-Kd ⋅ v_actual）。合力效果就是导致严重滞后，电机始终追不上目标轨迹。

如果加大Kp试图补偿位置环，想减少滞后。但速度环的阻力是非线性的，系统会变成欠阻尼震荡。
电机：冲→刹→冲过头→拉回→冲...

其实是能量内耗，电流大但运动小



### ================================= MobileNet + SSD ===========================================


输入图像 (320×320)
    ↓
MobileNet 骨干网络（轻量特征提取）
    ↓
SSD 多尺度特征层（6层：20×20 → 1×1）
    ↓
每个特征点生成多个 Anchor（先验框）
    ↓
分类分支（背景/电缆）+ 回归分支（框坐标）
    ↓
NMS 后处理 → 最终检测结果







###  ============================== SSD配置结构体，超参数配置 ====================================
<!-- struct SSDConfig {
    int input_size = 320;    //网络输入320x320
    std::vector<int> feature_map_sizes = {20, 10, 5, 3, 2, 1};       // 6个特征层大小
    std::vector<std::vector<int>> aspect_ratios = {{2, 3}, {2, 3}, {2, 3}, {2, 3}, {2, 3}, {2, 3}};   // 每层的长宽比
    std::vector<float> min_sizes = {60.0f, 105.0f, 150.0f, 195.0f, 240.0f, 285.0f};   // 每层最小Anchor尺寸（像素）
    std::vector<float> max_sizes = {105.0f, 150.0f, 195.0f, 240.0f, 285.0f, 330.0f};  // 每层最大Anchor尺寸
    std::vector<float> box_coder_weights = {10.0f, 10.0f, 5.0f, 5.0f};                // 框编解码权重
    float confidence_threshold = 0.5f;       // 置信度阈值：低于0.5的检测丢弃
    float nms_threshold = 0.45f;              // NMS阈值：IoU>0.45认为是同一个目标
    int max_detections = 300;                // 最多保留300个候选框
}; -->


SSD需要在6个不同尺度的特征图上检测
大特征图（20×20）→ 小感受野 → 检测 小目标
小特征图（1×1）→ 大感受野 → 检测 大目标

Q：为什么特征图越大，感受野越小，而是检测小目标？
卷积的本质是

输入图像: 320×320
    ↓ Conv3×3, stride=2，池化pooling=1
特征图1: 160×160  (每个点看 3×3 原图区域)
    ↓
特征图2: 80×80   (每个点看 6×6 原图区域)  
    ↓
...
特征图6: 1×1     (每个点看 320×320 全图)


A：对于输入320x320的图片
早期浅层的时候，特征图大小为20x20,相对原图 1/16， 每个点的感受野为16x16像素， 检测到的目标为小目标（Anchor尺寸大概20px）
而后期深层的时候，特征图大小为2x2,相对原图 1/160, 每个点的感受野为160x160像素，检测到的目标为大目标（Anchor尺寸大概200px）

Anchor尺寸就是预设的候选框大小，用像素表示。
目标大小应该在 Anchor 的 ±50% 范围内，网络才能有效学习偏移



Q：输入图像320×320为什么要先经历Conv卷积stride=2   ？
A：下采样，目的是减少计算量+增大感受野

原图 320×320
    ↓ stride=2 池化
160×160（1/4 计算量）
    ↓ stride=2
80×80（1/16 计算量）
    ↓ ...


stride=2 = 隔点采样，尺寸减半，计算量减1/4
最大值池化 = 区域压缩，保留主要特征，丢弃细节。 比如2x2的输入，取区域内最大值
Conv3×3核，当stride=1时，对于4x4的输入需要滑动4次，才能滑满整个图像，输出为2x2



Mobilenet真正的核心：深度可分离卷积

对于传统的卷积：3x3x3x32
即输入：3通道（RGB），每个通道3x3区域
输出：32通道（32个特征图）

一共27x32=864次乘法


而深度可分离卷积：拆成两步
一、深度卷积（Depthwise）
    每个通道单独卷，不混合
    计算量：3通道 × (3×3) = 27次乘法

二、点卷积（Pointwise）
1×1卷积核，跨通道混合信息

32x1x1x3 = 96       32个1x1的卷积核给3通道

96+27 = 123





### ========================== OpenCV的DNN模块  =====================
定义神经网络对象与加载ONNX模型

onnx作为中间表示格式，跨平台跨框架需要它来加载

还有一些基础操作比如画框、resize、滤波等
Scalar用来表示多通道RGB
也需要cv_bridge来与ROS2桥接。
用Mat进行数据格式的转换


类间做NMS，非极大值抑制


MobileNet作为轻量级的backbone主干网络（负责特征提取），参数量小推理也快
SSD多目标检测也是单阶段检测，实现端对端的训练

也可以换成ResNet或EfficentNet


### ======================== 加速神经网络推理阶段需要TensorRT =====================###
首先ros2读到图像
然后cv_bridge转cv::mat

TensorRT比DNN快
主要是将Conv卷积+BN归一化+ReLU激活函数融合为一个层。

任何的算法模型都是非线性的，ReLU激活函数用来非线性变换
max（0，x），当x大于0，输出x，当x小于0，则为0


网络输出的是目标检测框相对Anchor的偏移量和概率，解码是把偏移转成坐标，NMS 是去重，合起来叫后处理。

Anchor就是图像上预设的参考框，神经网络以此来做预测偏移。就不会像两层for去遍历


感受野Receptive Field，是神经网络种一个神经元能看到的输入图像区域大小


NMS 是去重，只保留置信度Confidence最高的框，删除多余重叠的候选框
IOU交并比

PLA聚乳酸，原料其实是玉米淀粉

召回率Recall用来衡量有没有找全
正确检测出来的目标数 / 实际存在的目标总数

opencv画ROI，感兴趣的区域 Region of interest

 Hough 直线检测与LSD接口，自动计算的




### ========================= CAN2.0差分信号 =============================
ID代表优先级，自动仲裁
没有主从之分
用来广播broadcast的总线

帧格式

ROS2串口通信，不是原生CAN，我只是在上位机上把CAN帧打包成串口数据收发