#!/usr/bin/env python3
import rclpy
from rclpy.node import Node
from sensor_msgs.msg import JointState
from std_msgs.msg import Float64MultiArray, Bool
from std_srvs.srv import SetBool, Trigger
import serial
import threading
import time
from .dm_motor_lib import Motor, MotorControl, DM_Motor_Type, Control_Type
import math

class DMMotorNode(Node):
    def __init__(self):
        super().__init__('dm_motor_driver')
        
        # 声明参数
        self.declare_parameter('serial_port', '/dev/ttyACM0')
        self.declare_parameter('baudrate', 921600)
        self.declare_parameter('control_mode', 'MIT')
        self.declare_parameter('motor_ids', [1])
        self.declare_parameter('motor_types', [0])  # DM4310
        self.declare_parameter('master_ids', [0])
        self.declare_parameter('kp', 10.0)
        self.declare_parameter('kd', 1.0)
        self.declare_parameter('publish_rate', 100.0)
        
        # 获取参数
        port = self.get_parameter('serial_port').value
        baud = self.get_parameter('baudrate').value
        self.control_mode_str = self.get_parameter('control_mode').value
        self.motor_ids = self.get_parameter('motor_ids').value
        self.motor_types = self.get_parameter('motor_types').value
        self.master_ids = self.get_parameter('master_ids').value
        self.default_kp = self.get_parameter('kp').value
        self.default_kd = self.get_parameter('kd').value
        
        # 初始化串口
        try:
            self.ser = serial.Serial(port, baud, timeout=0.05)
            self.get_logger().info(f'已连接串口: {port} @ {baud}')
        except Exception as e:
            self.get_logger().error(f'串口打开失败: {e}')
            raise e
        
        # 初始化电机控制
        self.controller = MotorControl(self.ser)
        self.motors = []
        
        for i, mid in enumerate(self.motor_ids):
            mtype = self.motor_types[i] if i < len(self.motor_types) else 0
            master = self.master_ids[i] if i < len(self.master_ids) else 0
            motor = Motor(mtype, mid, master)
            self.motors.append(motor)
            self.controller.addMotor(motor)
            self.get_logger().info(f'添加电机 ID={mid}, Type={mtype}')
        
        # 创建发布者和订阅者
        self.state_pub = self.create_publisher(JointState, 'joint_states', 10)
        self.cmd_sub = self.create_subscription(
            JointState, 'joint_commands', self.command_callback, 10)
        self.enable_sub = self.create_subscription(
            Bool, 'enable_motor', self.enable_callback_topic, 10)
        
        # 创建服务
        self.srv_enable = self.create_service(SetBool, 'enable_motor_srv', self.enable_callback)
        self.srv_zero = self.create_service(Trigger, 'set_zero', self.zero_callback)
        
        # 定时器发布状态
        pub_period = 1.0 / self.get_parameter('publish_rate').value
        self.timer = self.create_timer(pub_period, self.publish_states)
        
        # 接收线程
        self.running = True
        self.recv_thread = threading.Thread(target=self.receive_loop)
        self.recv_thread.start()
        
    #     self.get_logger().info('达妙电机驱动节点启动完成')
        
    #     ### ============== 自动使能 ========================###
    #     self.auto_enable_timer = self.create_timer(3.0, self.auto_enable_callback)

    #     ### ============= pitch轴摆头运动参数 ======================###
    #     self.sway_amplitude = math.radians(30) # 摆幅±30度   (摆幅（振幅）)
    #     self.sway_period    =  2.0 # 周期2秒
    #     self.sway_enabled = False  # 使能完成后才开始摆头
    #     self.start_time = None

    #     self.get_logger().info('达妙电机驱动节点启动完成,3秒后将自动使能')
        
    # def auto_enable_callback(self):
    #     # 延迟使能回调
    #     self.get_logger().info("执行自动使能..")
    #     success = True
    #     for motor in self.motors:
    #         result = self.controller.enable(motor)
    #         success &= result
    #         if result:
    #             self.get_logger().info(f'电机 {motor.SlaveID} 使能成功')
    #         else:
    #             self.get_logger().info(f'电机 {motor.SlaveID} 使能失败')

    #     # 销毁定时器，防止重复执行
    #     self.destroy_timer(self.auto_enable_timer)

    #     if success:
    #         self.sway_enabled = True
    #         self.start_time   = time.time()
    #         self.get_logger().info("所有电机使能完成，开始摆头运动")
            
    #         # 创建摆头运动定时器，100Hz控制频率
    #         self.sway_timer = self.create_timer(0.01, self.sway_callback)
    #     else:
    #         self.get_logger.error('自动使能失败，请检查电机连接')

    # def sway_callback(self):
    #     # 电机2摆动运动：正弦轨迹
    #     if not self.sway_enabled or self.start_time is None:
    #         return

    #     # 找到电机2 
    #     motor2 = None 
    #     motor_ids = -1
    #     for i, motor in enumerate(self.motors):
    #         if motor.SlaveID == 2:
    #             motor2 = motor
    #             motor2_idx = i
    #             break
        
    #     if motor2 is None or not motor2.isEnable:
    #         return
        
    #     # 计算正弦轨迹(经过时间)
    #     elapsed = time.time() - self.start_time
    #     # 电机2目标位置
    #     omega = 2*math.pi* elapsed / self.sway_period    # 角频率
    #     pos = self.sway_amplitude*math.sin(omega)

    #     # 电机2目标速度是位置的变化率 
    #     vel = self.sway_amplitude * (2 * math.pi / self.sway_period) * math.cos(2 * math.pi * elapsed / self.sway_period)

    #     # 重力前馈（垂直安装必须）
    #     M = 0.3
    #     g = 9.8
    #     L = 0.08
    #     tau = M * g * L * math.sin(motor2.getPosition())

    #     # 发送控制指令
    #     if self.control_mode_str == 'MIT':
    #         self.controller.controlMIT(motor2, self.default_kp, self.default_kd, pos, vel, tau)
    #     elif self.control_mode_str == 'POS_VEL':
    #         self.controller.control_Pos_Vel(motor2,pos,vel)
    #     elif self.control_mode_str == 'VEL':
    #         self.controller.control_Vel(motor2, vel)

    def command_callback(self, msg):
        if len(msg.position) < len(self.motors):
            return
        for i, motor in enumerate(self.motors):
            if not motor.isEnable:
                continue
            pos = msg.position[i] if i < len(msg.position) else 0.0
            vel = msg.velocity[i] if i < len(msg.velocity) else 0.0
            tau = msg.effort[i] if i < len(msg.effort) else 0.0
            
            if self.control_mode_str == 'MIT':
                self.controller.controlMIT(motor, self.default_kp, self.default_kd, pos, vel, tau)
            elif self.control_mode_str == 'POS_VEL':
                self.controller.control_Pos_Vel(motor, pos, vel)
            elif self.control_mode_str == 'VEL':
                self.controller.control_Vel(motor, vel)

    def enable_callback_topic(self, msg):
        for motor in self.motors:
            if msg.data:
                self.controller.enable(motor)
                self.get_logger().info(f'电机 {motor.SlaveID} 已使能')
            else:
                self.controller.disable(motor)

    def enable_callback(self, request, response):
        success = True
        for motor in self.motors:
            if request.data:
                success &= self.controller.enable(motor)
            else:
                success &= self.controller.disable(motor)
        response.success = success
        response.message = 'OK'
        return response

    def zero_callback(self, request, response):
        for motor in self.motors:
            self.controller.set_zero_position(motor)
        response.success = True
        return response

    def publish_states(self):
        msg = JointState()
        msg.header.stamp = self.get_clock().now().to_msg()
        for i, motor in enumerate(self.motors):
            msg.name.append(f'motor_{motor.SlaveID}')
            msg.position.append(motor.getPosition())
            msg.velocity.append(motor.getVelocity())
            msg.effort.append(motor.getTorque())
        self.state_pub.publish(msg)

    def receive_loop(self):
        while self.running and rclpy.ok():
            try:
                self.controller.recv()
                time.sleep(0.001)
            except Exception as e:
                self.get_logger().error(f'接收错误: {e}')

    def destroy_node(self):
        self.running = False
        self.recv_thread.join()
        for motor in self.motors:
            self.controller.disable(motor)
        self.ser.close()
        super().destroy_node()

def main(args=None):
    rclpy.init(args=args)
    node = DMMotorNode()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()

if __name__ == '__main__':
    main()