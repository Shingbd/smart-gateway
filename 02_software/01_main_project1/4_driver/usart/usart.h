#ifndef _USART_H_
#define _USART_H_

#include <stdint.h>

#define USART_FD "/dev/ttyS3"

int uart_init(int fd,int speed, int bits,char check,int stop);
int uart_read(int fd, uint8_t *buf, int len);
int uart_write(int fd, const uint8_t* buf, int len);

#endif /* _USART_H_ */