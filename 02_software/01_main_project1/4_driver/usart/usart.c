#include "usart.h"
#include <stdio.h>
#include <termios.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>



int uart_init(int fd,int speed, int bits,char check,int stop){
    struct termios newtio, oldtio;
    if(tcgetattr(fd, &oldtio) != 0){
        return -1;
    }
    bzero(&newtio, sizeof(newtio));//清零新的终端参数结构体

    // 设置控制位 本地模式 使能接受 清空数据位掩码
    newtio.c_cflag |= CLOCAL | CREAD;
    newtio.c_cflag &= ~CSIZE;


    switch (speed)
    {
    case 9600:
        cfsetispeed(&newtio, B9600);
        cfsetospeed(&newtio, B9600);
        break;

    case 115200:
        cfsetispeed(&newtio, B115200);
        cfsetospeed(&newtio, B115200);
        break;
    
    default:
        break;
    }

    // 设置数据位
    switch(bits){
        case 7:
            newtio.c_cflag |= CS7;
            break;
        case 8:
            newtio.c_cflag |= CS8;
            break;
        default:
            return -1;
            break;
    }

    // 设置校验位
    switch(check){
        case 'O': // 奇校验
            newtio.c_cflag |= PARENB; //启用输入输出端的奇偶校验
            newtio.c_cflag |= PARODD; //启用奇校验
            break;
        case 'E': // 偶校验
            newtio.c_cflag |= PARENB;
            newtio.c_cflag &= ~PARODD;
            break;
        case 'N': // 无校验
            newtio.c_cflag &= ~PARENB;
            break;
        default:
            return -1;
            break;
    }

    switch(stop){
        case 1:
            newtio.c_cflag &= ~CSTOPB; //1位停止位
            break;
        case 2:
            newtio.c_cflag |= CSTOPB; //2位停止位
            break;
        default:
            return -1;
            break;
    }

    tcflush(fd, TCIFLUSH); //刷新输入缓冲区
    tcsetattr(fd, TCSANOW, &newtio); //激活新配置
    return 0;
           
}

int uart_read(int fd, uint8_t *buf, int len){
    return read(fd, buf, len);

}

int uart_write(int fd, const uint8_t* buf, int len){
    return write(fd, buf, len);
}