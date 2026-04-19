from time import sleep
import numpy as np
from enum import IntEnum
from struct import unpack, pack

class Motor:
    def __init__(self, MotorType, SlaveID, MasterID=0):
        self.Pd = float(0)
        self.Vd = float(0)
        self.state_q = float(0)
        self.state_dq = float(0)
        self.state_tau = float(0)
        self.SlaveID = SlaveID
        self.MasterID = MasterID
        self.MotorType = MotorType
        self.isEnable = False
        self.NowControlMode = Control_Type.MIT
        self.temp_param_dict = {}

    def recv_data(self, q: float, dq: float, tau: float):
        self.state_q = q
        self.state_dq = dq
        self.state_tau = tau

    def getPosition(self):
        return self.state_q

    def getVelocity(self):
        return self.state_dq

    def getTorque(self):
        return self.state_tau

    def getParam(self, RID):
        return self.temp_param_dict.get(RID, None)

class DM_Motor_Type(IntEnum):
    DM4310 = 0; DM4310_48V = 1; DM4340 = 2; DM4340_48V = 3
    DM6006 = 4; DM8006 = 5; DM8009 = 6; DM10010L = 7
    DM10010 = 8; DMH3510 = 9; DMH6215 = 10; DMG6220 = 11
    DMJH11 = 12; DM6248P = 13; DM3507 = 14

class Control_Type(IntEnum):
    MIT = 1; POS_VEL = 2; VEL = 3; Torque_Pos = 4
    POS_VEL_CSP = 5; VEL_CSP = 6; Torque_CSP = 7

def LIMIT_MIN_MAX(x, min, max):
    if x <= min: return min
    elif x > max: return max
    return x

def float_to_uint(x, x_min, x_max, bits):
    x = LIMIT_MIN_MAX(x, x_min, x_max)
    span = x_max - x_min
    return np.uint16((x - x_min) / span * ((1 << bits) - 1))

def uint_to_float(x, min, max, bits):
    span = max - min
    return np.float32(float(x) / ((1 << bits) - 1) * span + min)

def float_to_uint8s(value):
    return unpack('4B', pack('f', value))

def data_to_uint8s(value):
    if isinstance(value, int) and (0 <= value <= 0xFFFFFFFF):
        return unpack('4B', pack('I', value))
    raise ValueError("Value must be uint32")

def is_in_ranges(number):
    return (7 <= number <= 10) or (13 <= number <= 16) or (35 <= number <= 36)

def uint8s_to_uint32(b1, b2, b3, b4):
    return unpack('<I', pack('<4B', b1, b2, b3, b4))[0]

def uint8s_to_float(b1, b2, b3, b4):
    return unpack('<f', pack('<4B', b1, b2, b3, b4))[0]

class MotorControl:
    send_data_frame = np.array([
        0x55, 0xAA, 0x1e, 0x03, 0x01, 0x00, 0x00, 0x00, 0x0a, 0x00, 
        0x00, 0x00, 0x00, 0, 0, 0, 0, 0x00, 0x08, 0x00, 0x00, 
        0, 0, 0, 0, 0, 0, 0, 0, 0x00
    ], np.uint8)
    
    Limit_Param = [
        [12.5, 30, 10], [12.5, 50, 10], [12.5, 10, 28], [12.5, 10, 28],
        [12.5, 45, 20], [12.5, 45, 40], [12.5, 45, 54], [12.5, 25, 200],
        [12.5, 20, 200], [12.5, 280, 1], [12.5, 45, 10], [12.5, 45, 10],
        [12.5, 10, 12], [12.566, 20, 120], [12.566, 50, 5]
    ]

    def __init__(self, serial_device):
        self.serial_ = serial_device
        self.motors_map = {}
        self.data_save = bytes()
        if self.serial_.is_open:
            print("Serial port is open")
            serial_device.close()
        self.serial_.open()

    def addMotor(self, Motor):
        self.motors_map[Motor.SlaveID] = Motor
        if Motor.MasterID != 0:
            self.motors_map[Motor.MasterID] = Motor
        return True

    def controlMIT(self, DM_Motor, kp, kd, q, dq, tau):
        if DM_Motor.SlaveID not in self.motors_map:
            return False
        kp_uint = float_to_uint(kp, 0, 500, 12)
        kd_uint = float_to_uint(kd, 0, 5, 12)
        MotorType = DM_Motor.MotorType
        Q_MAX, DQ_MAX, TAU_MAX = self.Limit_Param[MotorType]
        q_uint = float_to_uint(q, -Q_MAX, Q_MAX, 16)
        dq_uint = float_to_uint(dq, -DQ_MAX, DQ_MAX, 12)
        tau_uint = float_to_uint(tau, -TAU_MAX, TAU_MAX, 12)
        data_buf = np.zeros(8, np.uint8)
        data_buf[0] = (q_uint >> 8) & 0xff
        data_buf[1] = q_uint & 0xff
        data_buf[2] = dq_uint >> 4
        data_buf[3] = ((dq_uint & 0xf) << 4) | ((kp_uint >> 8) & 0xf)
        data_buf[4] = kp_uint & 0xff
        data_buf[5] = kd_uint >> 4
        data_buf[6] = ((kd_uint & 0xf) << 4) | ((tau_uint >> 8) & 0xf)
        data_buf[7] = tau_uint & 0xff
        self.__send_data(DM_Motor.SlaveID, data_buf)
        self.recv()
        return True

    def control_Pos_Vel(self, Motor, P_desired, V_desired):
        if Motor.SlaveID not in self.motors_map: return False
        motorid = 0x100 + Motor.SlaveID
        data_buf = np.zeros(8, np.uint8)
        data_buf[0:4] = float_to_uint8s(P_desired)
        data_buf[4:8] = float_to_uint8s(V_desired)
        self.__send_data(motorid, data_buf)
        self.recv()
        return True

    def control_Vel(self, Motor, Vel_desired):
        if Motor.SlaveID not in self.motors_map: return False
        motorid = 0x200 + Motor.SlaveID
        data_buf = np.zeros(8, np.uint8)
        data_buf[0:4] = float_to_uint8s(Vel_desired)
        self.__send_data(motorid, data_buf)
        self.recv()
        return True

    def enable(self, Motor):
        data_buf = np.array([0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfc], np.uint8)
        self.__send_data(Motor.SlaveID, data_buf)
        sleep(0.1)
        self.recv()
        Motor.isEnable = True
        return True

    def disable(self, Motor):
        data_buf = np.array([0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfd], np.uint8)
        self.__send_data(Motor.SlaveID, data_buf)
        sleep(0.01)
        Motor.isEnable = False
        return True

    def set_zero_position(self, Motor):
        data_buf = np.array([0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfe], np.uint8)
        self.__send_data(Motor.SlaveID, data_buf)
        sleep(0.1)
        self.recv()
        return True

    def recv(self):
        import serial
        try:
            data_recv = b''.join([self.data_save, self.serial_.read_all()])
            packets = self.__extract_packets(data_recv)
            for packet in packets:
                data = packet[7:15]
                CANID = (packet[6] << 24) | (packet[5] << 16) | (packet[4] << 8) | packet[3]
                if CANID in self.motors_map:
                    m = self.motors_map[CANID]
                    q_uint = np.uint16((data[1] << 8) | data[2])
                    dq_uint = np.uint16((data[3] << 4) | (data[4] >> 4))
                    tau_uint = np.uint16(((data[4] & 0xf) << 8) | data[5])
                    Q_MAX, DQ_MAX, TAU_MAX = self.Limit_Param[m.MotorType]
                    m.recv_data(
                        uint_to_float(q_uint, -Q_MAX, Q_MAX, 16),
                        uint_to_float(dq_uint, -DQ_MAX, DQ_MAX, 12),
                        uint_to_float(tau_uint, -TAU_MAX, TAU_MAX, 12)
                    )
        except:
            pass

    def __send_data(self, motor_id, data):
        self.send_data_frame[13] = motor_id & 0xff
        self.send_data_frame[14] = (motor_id >> 8) & 0xff
        self.send_data_frame[21:29] = data
        self.serial_.write(bytes(self.send_data_frame))

    def __extract_packets(self, data):
        frames, header, tail, length = [], 0xAA, 0x55, 16
        i, remainder_pos = 0, 0
        while i <= len(data) - length:
            if data[i] == header and data[i + length - 1] == tail:
                frames.append(data[i:i + length])
                i += length
                remainder_pos = i
            else:
                i += 1
        self.data_save = data[remainder_pos:]
        return frames