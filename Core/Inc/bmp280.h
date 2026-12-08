/**
  ******************************************************************************
  * @file    bmp280.h
  * @brief   Bosch BMP280 temperature/pressure sensor driver (I2C, blocking).
  *
  * The driver is intentionally independent of the application: it only needs a
  * pointer to an initialized I2C_HandleTypeDef. All register access goes through
  * two small static helpers in bmp280.c, so porting to SPI later only requires
  * changing those two functions.
  ******************************************************************************
  */

#ifndef BMP280_H
#define BMP280_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"
#include <stdint.h>

/* 7-bit I2C addresses. The 4-pin breakout fixes SDO, so probe both. */
#define BMP280_I2C_ADDR_PRIMARY    0x76U
#define BMP280_I2C_ADDR_SECONDARY  0x77U

/* Register 0xD0 returns this for a genuine BMP280. */
#define BMP280_CHIP_ID             0x58U

/* Timeout for a single I2C transfer, in milliseconds. */
#define BMP280_I2C_TIMEOUT_MS      100U

typedef enum {
    BMP280_OK = 0,
    BMP280_ERR_I2C,       /* bus error / no ACK / timeout            */
    BMP280_ERR_CHIP_ID,   /* device answered but is not a BMP280     */
    BMP280_ERR_PARAM      /* invalid argument or configuration       */
} BMP280_Status;

typedef enum {
    BMP280_OSRS_SKIP = 0,
    BMP280_OSRS_X1   = 1,
    BMP280_OSRS_X2   = 2,
    BMP280_OSRS_X4   = 3,
    BMP280_OSRS_X8   = 4,
    BMP280_OSRS_X16  = 5
} BMP280_Oversampling;

typedef enum {
    BMP280_FILTER_OFF = 0,
    BMP280_FILTER_X2  = 1,
    BMP280_FILTER_X4  = 2,
    BMP280_FILTER_X8  = 3,
    BMP280_FILTER_X16 = 4
} BMP280_Filter;

typedef enum {
    BMP280_STANDBY_0_5MS  = 0,
    BMP280_STANDBY_62_5MS = 1,
    BMP280_STANDBY_125MS  = 2,
    BMP280_STANDBY_250MS  = 3,
    BMP280_STANDBY_500MS  = 4,
    BMP280_STANDBY_1000MS = 5,
    BMP280_STANDBY_2000MS = 6,
    BMP280_STANDBY_4000MS = 7
} BMP280_Standby;

typedef enum {
    BMP280_MODE_SLEEP  = 0,
    BMP280_MODE_FORCED = 1,
    BMP280_MODE_NORMAL = 3
} BMP280_Mode;

/* Factory calibration, read once at init from 0x88..0x9F. */
typedef struct {
    uint16_t dig_T1;
    int16_t  dig_T2;
    int16_t  dig_T3;
    uint16_t dig_P1;
    int16_t  dig_P2;
    int16_t  dig_P3;
    int16_t  dig_P4;
    int16_t  dig_P5;
    int16_t  dig_P6;
    int16_t  dig_P7;
    int16_t  dig_P8;
    int16_t  dig_P9;
} BMP280_Calib;

typedef struct {
    I2C_HandleTypeDef *hi2c;   /* bus the sensor is attached to          */
    uint8_t  addr;             /* 7-bit address actually found (0x76/77) */
    BMP280_Calib calib;        /* factory trimming values                */
    int32_t  t_fine;           /* intermediate value shared T/P math     */
    uint8_t  osrs_t;           /* cached configuration                   */
    uint8_t  osrs_p;
    uint8_t  filter;
    uint8_t  standby;
    uint8_t  mode;
} BMP280_Handle;

/**
  * @brief  Probe, reset, verify chip ID, read calibration and start measuring.
  * @param  dev  driver handle, caller-owned
  * @param  hi2c initialized I2C handle (e.g. &hi2c1)
  * @retval BMP280_OK on success, otherwise the first failing step
  */
BMP280_Status BMP280_Init(BMP280_Handle *dev, I2C_HandleTypeDef *hi2c);

/** @brief Issue a soft reset and wait for the 2 ms start-up time. */
BMP280_Status BMP280_Reset(BMP280_Handle *dev);

/** @brief Read register 0xD0. A BMP280 returns BMP280_CHIP_ID (0x58). */
BMP280_Status BMP280_ReadChipId(BMP280_Handle *dev, uint8_t *id);

/** @brief Read and decode the 24 bytes of factory calibration. */
BMP280_Status BMP280_ReadCalibration(BMP280_Handle *dev);

/**
  * @brief  Write the config and ctrl_meas registers.
  * @param  osrs_t   temperature oversampling
  * @param  osrs_p   pressure oversampling
  * @param  filter   IIR filter coefficient
  * @param  standby  standby time between measurements (normal mode)
  * @param  mode     sleep / forced / normal
  */
BMP280_Status BMP280_Configure(BMP280_Handle *dev,
                               BMP280_Oversampling osrs_t,
                               BMP280_Oversampling osrs_p,
                               BMP280_Filter filter,
                               BMP280_Standby standby,
                               BMP280_Mode mode);

/** @brief Burst-read the 6 data registers and return the 20-bit raw values. */
BMP280_Status BMP280_ReadRaw(BMP280_Handle *dev, int32_t *raw_p, int32_t *raw_t);

/**
  * @brief  Read raw data and apply the Bosch integer compensation.
  * @param  temp_c    temperature in degrees Celsius
  * @param  press_pa  pressure in pascals
  */
BMP280_Status BMP280_Read(BMP280_Handle *dev, float *temp_c, float *press_pa);

/** @brief Convert pressure to altitude using the standard atmosphere. */
float BMP280_Altitude(float press_pa, float sea_level_pa);

#ifdef __cplusplus
}
#endif

#endif /* BMP280_H */
