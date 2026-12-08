/**
  ******************************************************************************
  * @file    bmp280.c
  * @brief   Bosch BMP280 temperature/pressure sensor driver (I2C, blocking).
  *
  * Compensation uses the integer reference implementation from the BMP280
  * datasheet (section 8.1). Integer math keeps the hot path free of floating
  * point; values are converted to float only at the public API boundary.
  ******************************************************************************
  */

#include "bmp280.h"

#include <math.h>
#include <stddef.h>

/* Register map -------------------------------------------------------------*/
#define BMP280_REG_CALIB       0x88U
#define BMP280_REG_CHIP_ID     0xD0U
#define BMP280_REG_RESET       0xE0U
#define BMP280_REG_CTRL_MEAS   0xF4U
#define BMP280_REG_CONFIG      0xF5U
#define BMP280_REG_DATA        0xF7U

#define BMP280_RESET_CMD       0xB6U
#define BMP280_CALIB_LEN       24U
#define BMP280_DATA_LEN        6U

/* Low-level bus access -----------------------------------------------------*/

static BMP280_Status bmp280_write_reg(BMP280_Handle *dev, uint8_t reg,
                                      uint8_t value)
{
    /* HAL expects the 7-bit address shifted left by one. */
    if (HAL_I2C_Mem_Write(dev->hi2c, (uint16_t)(dev->addr << 1), reg,
                          I2C_MEMADD_SIZE_8BIT, &value, 1,
                          BMP280_I2C_TIMEOUT_MS) != HAL_OK) {
        return BMP280_ERR_I2C;
    }
    return BMP280_OK;
}

static BMP280_Status bmp280_read_regs(BMP280_Handle *dev, uint8_t reg,
                                      uint8_t *buf, uint16_t len)
{
    if (HAL_I2C_Mem_Read(dev->hi2c, (uint16_t)(dev->addr << 1), reg,
                         I2C_MEMADD_SIZE_8BIT, buf, len,
                         BMP280_I2C_TIMEOUT_MS) != HAL_OK) {
        return BMP280_ERR_I2C;
    }
    return BMP280_OK;
}

static BMP280_Status bmp280_probe(BMP280_Handle *dev)
{
    static const uint8_t addrs[] = {
        BMP280_I2C_ADDR_PRIMARY,
        BMP280_I2C_ADDR_SECONDARY
    };

    for (uint32_t i = 0; i < (sizeof(addrs) / sizeof(addrs[0])); i++) {
        if (HAL_I2C_IsDeviceReady(dev->hi2c, (uint16_t)(addrs[i] << 1), 3,
                                  BMP280_I2C_TIMEOUT_MS) == HAL_OK) {
            dev->addr = addrs[i];
            return BMP280_OK;
        }
    }
    return BMP280_ERR_I2C;
}

/* Public API ---------------------------------------------------------------*/

BMP280_Status BMP280_Init(BMP280_Handle *dev, I2C_HandleTypeDef *hi2c)
{
    if (dev == NULL || hi2c == NULL) {
        return BMP280_ERR_PARAM;
    }

    dev->hi2c  = hi2c;
    dev->addr  = 0U;
    dev->t_fine = 0;

    BMP280_Status st = bmp280_probe(dev);
    if (st != BMP280_OK) {
        return st;
    }

    st = BMP280_Reset(dev);
    if (st != BMP280_OK) {
        return st;
    }

    uint8_t id = 0U;
    st = BMP280_ReadChipId(dev, &id);
    if (st != BMP280_OK) {
        return st;
    }
    if (id != BMP280_CHIP_ID) {
        return BMP280_ERR_CHIP_ID;
    }

    st = BMP280_ReadCalibration(dev);
    if (st != BMP280_OK) {
        return st;
    }

    /* Indoor-navigation style defaults: good resolution, 500 ms standby. */
    return BMP280_Configure(dev,
                            BMP280_OSRS_X2,
                            BMP280_OSRS_X16,
                            BMP280_FILTER_X16,
                            BMP280_STANDBY_500MS,
                            BMP280_MODE_NORMAL);
}

BMP280_Status BMP280_Reset(BMP280_Handle *dev)
{
    BMP280_Status st = bmp280_write_reg(dev, BMP280_REG_RESET, BMP280_RESET_CMD);
    if (st != BMP280_OK) {
        return st;
    }
    HAL_Delay(2);   /* datasheet start-up time */
    return BMP280_OK;
}

BMP280_Status BMP280_ReadChipId(BMP280_Handle *dev, uint8_t *id)
{
    if (id == NULL) {
        return BMP280_ERR_PARAM;
    }
    return bmp280_read_regs(dev, BMP280_REG_CHIP_ID, id, 1U);
}

BMP280_Status BMP280_ReadCalibration(BMP280_Handle *dev)
{
    uint8_t b[BMP280_CALIB_LEN];

    BMP280_Status st = bmp280_read_regs(dev, BMP280_REG_CALIB, b, sizeof(b));
    if (st != BMP280_OK) {
        return st;
    }

    dev->calib.dig_T1 = (uint16_t)((b[1]  << 8) | b[0]);
    dev->calib.dig_T2 = (int16_t) ((b[3]  << 8) | b[2]);
    dev->calib.dig_T3 = (int16_t) ((b[5]  << 8) | b[4]);
    dev->calib.dig_P1 = (uint16_t)((b[7]  << 8) | b[6]);
    dev->calib.dig_P2 = (int16_t) ((b[9]  << 8) | b[8]);
    dev->calib.dig_P3 = (int16_t) ((b[11] << 8) | b[10]);
    dev->calib.dig_P4 = (int16_t) ((b[13] << 8) | b[12]);
    dev->calib.dig_P5 = (int16_t) ((b[15] << 8) | b[14]);
    dev->calib.dig_P6 = (int16_t) ((b[17] << 8) | b[16]);
    dev->calib.dig_P7 = (int16_t) ((b[19] << 8) | b[18]);
    dev->calib.dig_P8 = (int16_t) ((b[21] << 8) | b[20]);
    dev->calib.dig_P9 = (int16_t) ((b[23] << 8) | b[22]);

    return BMP280_OK;
}

BMP280_Status BMP280_Configure(BMP280_Handle *dev,
                               BMP280_Oversampling osrs_t,
                               BMP280_Oversampling osrs_p,
                               BMP280_Filter filter,
                               BMP280_Standby standby,
                               BMP280_Mode mode)
{
    if ((uint32_t)osrs_t > (uint32_t)BMP280_OSRS_X16 ||
        (uint32_t)osrs_p > (uint32_t)BMP280_OSRS_X16 ||
        (uint32_t)filter > (uint32_t)BMP280_FILTER_X16 ||
        (uint32_t)standby > (uint32_t)BMP280_STANDBY_4000MS ||
        (mode != BMP280_MODE_SLEEP &&
         mode != BMP280_MODE_FORCED &&
         mode != BMP280_MODE_NORMAL)) {
        return BMP280_ERR_PARAM;
    }

    uint8_t config = (uint8_t)(((uint8_t)standby << 5) |
                               ((uint8_t)filter  << 2));
    BMP280_Status st = bmp280_write_reg(dev, BMP280_REG_CONFIG, config);
    if (st != BMP280_OK) {
        return st;
    }

    uint8_t ctrl = (uint8_t)(((uint8_t)osrs_t << 5) |
                             ((uint8_t)osrs_p << 2) |
                             (uint8_t)mode);
    st = bmp280_write_reg(dev, BMP280_REG_CTRL_MEAS, ctrl);
    if (st != BMP280_OK) {
        return st;
    }

    dev->osrs_t  = (uint8_t)osrs_t;
    dev->osrs_p  = (uint8_t)osrs_p;
    dev->filter  = (uint8_t)filter;
    dev->standby = (uint8_t)standby;
    dev->mode    = (uint8_t)mode;

    return BMP280_OK;
}

BMP280_Status BMP280_ReadRaw(BMP280_Handle *dev, int32_t *raw_p, int32_t *raw_t)
{
    if (raw_p == NULL || raw_t == NULL) {
        return BMP280_ERR_PARAM;
    }

    uint8_t b[BMP280_DATA_LEN];
    BMP280_Status st = bmp280_read_regs(dev, BMP280_REG_DATA, b, sizeof(b));
    if (st != BMP280_OK) {
        return st;
    }

    *raw_p = ((int32_t)b[0] << 12) | ((int32_t)b[1] << 4) | ((int32_t)b[2] >> 4);
    *raw_t = ((int32_t)b[3] << 12) | ((int32_t)b[4] << 4) | ((int32_t)b[5] >> 4);

    return BMP280_OK;
}

/* Bosch integer compensation (datasheet 8.1) -------------------------------*/

static int32_t bmp280_compensate_temperature(BMP280_Handle *dev, int32_t adc_t)
{
    int32_t var1;
    int32_t var2;

    var1 = ((((adc_t >> 3) - ((int32_t)dev->calib.dig_T1 << 1))) *
            ((int32_t)dev->calib.dig_T2)) >> 11;
    var2 = (((((adc_t >> 4) - ((int32_t)dev->calib.dig_T1)) *
              ((adc_t >> 4) - ((int32_t)dev->calib.dig_T1))) >> 12) *
            ((int32_t)dev->calib.dig_T3)) >> 14;

    dev->t_fine = var1 + var2;

    /* Result is in 0.01 degC. */
    return (dev->t_fine * 5 + 128) >> 8;
}

static uint32_t bmp280_compensate_pressure(BMP280_Handle *dev, int32_t adc_p)
{
    int64_t var1;
    int64_t var2;
    int64_t p;

    var1 = ((int64_t)dev->t_fine) - 128000;
    var2 = var1 * var1 * (int64_t)dev->calib.dig_P6;
    var2 = var2 + ((var1 * (int64_t)dev->calib.dig_P5) << 17);
    var2 = var2 + (((int64_t)dev->calib.dig_P4) << 35);
    var1 = ((var1 * var1 * (int64_t)dev->calib.dig_P3) >> 8) +
           ((var1 * (int64_t)dev->calib.dig_P2) << 12);
    var1 = (((((int64_t)1) << 47) + var1) * ((int64_t)dev->calib.dig_P1)) >> 33;

    if (var1 == 0) {
        return 0U;   /* avoid division by zero */
    }

    p = 1048576 - adc_p;
    p = (((p << 31) - var2) * 3125) / var1;
    var1 = (((int64_t)dev->calib.dig_P9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (((int64_t)dev->calib.dig_P8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (((int64_t)dev->calib.dig_P7) << 4);

    /* Result is in Q24.8 Pa. */
    return (uint32_t)p;
}

BMP280_Status BMP280_Read(BMP280_Handle *dev, float *temp_c, float *press_pa)
{
    if (temp_c == NULL || press_pa == NULL) {
        return BMP280_ERR_PARAM;
    }

    int32_t raw_p;
    int32_t raw_t;
    BMP280_Status st = BMP280_ReadRaw(dev, &raw_p, &raw_t);
    if (st != BMP280_OK) {
        return st;
    }

    int32_t  t = bmp280_compensate_temperature(dev, raw_t);
    uint32_t p = bmp280_compensate_pressure(dev, raw_p);

    *temp_c   = (float)t / 100.0f;
    *press_pa = (float)p / 256.0f;

    return BMP280_OK;
}

float BMP280_Altitude(float press_pa, float sea_level_pa)
{
    if (press_pa <= 0.0f || sea_level_pa <= 0.0f) {
        return 0.0f;
    }
    return 44330.0f * (1.0f - powf(press_pa / sea_level_pa, 0.1903f));
}
