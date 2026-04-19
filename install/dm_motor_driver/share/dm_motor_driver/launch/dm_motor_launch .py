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
                'motor_ids': [1, 2],
                'motor_types': [0, 0],
                'master_ids': [0, 0],
                'kp': 10.0,
                'kd': 1.0,
            }],
            output='screen'
        ),
    ])