import sys
if sys.prefix == '/usr':
    sys.real_prefix = sys.prefix
    sys.prefix = sys.exec_prefix = '/home/phj/Desktop/gimbal_ws/install/dm_motor_driver'
