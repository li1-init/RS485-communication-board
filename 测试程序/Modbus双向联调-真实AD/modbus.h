#ifndef MODBUS_H
#define MODBUS_H

#define MODBUS_FIRMWARE_VERSION 0x0301U /* 真实 ADC、模拟动作联调版；不驱动 OUT。 */
#define MODBUS_SLAVE_DEFAULT 1
#define MODBUS_FAILSAFE_DEFAULT_MS 5000U

void modbus_init(void);
void modbus_task(void);
void modbus_poll(unsigned char port);

#endif
