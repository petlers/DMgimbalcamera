# launch/dm_motor_launch.py
from launch import LaunchDescription
from launch_ros.actions import Node

def generate_launch_description():
    return LaunchDescription([
        Node(
            package='dm_motor_driver',
            executable='dm_motor_node',
            name='dm_motor_driver',
            parameters=[{
                'serial_port': '/dev/ttyACM0',
                'baudrate': 921600,
                'control_mode': 'MIT',
                'motor_ids': [0x01, 0x02],      # SlaveID: 1, 2
                'motor_types': [0, 0],          # DM4310
                'master_ids': [0x11, 0x08],     # MasterID: 必须非零！与原始代码一致
                'kp': 50.0,                     # 与原始代码一致
                'kd': 0.3,                      # 与原始代码一致
            }],
            output='screen'
        ),
    ])