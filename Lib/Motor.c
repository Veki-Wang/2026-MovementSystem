#include "Motor.h"

/* ---------- 硬件参数：改主频 / 细分 时只改这两处 ---------- */
#define MOTOR_TIM_TICK_HZ    1000000U   /* 定时器计数频率 = 170MHz/(169+1) = 1MHz */
#define MOTOR_PULSES_PER_REV 1600U      /* DM542 拨码细分 = 1600 脉冲/圈 */

void StepperMotor_Init(StepperMotor *motor, TIM_HandleTypeDef *htim, uint32_t tim_channel, GPIO_TypeDef *dir_port, uint16_t dir_pin)
{
    motor->htim = htim;
    motor->tim_channel = tim_channel;
    motor->dir_port = dir_port;
    motor->dir_pin = dir_pin;

    motor->position = 0;
    motor->target = 0;
    motor->steps_to_go = 0;

    motor->edge_toggle = 0;
    motor->running = 0;
    motor->dir = 1; // 默认方向为正向
}

void StepperMotor_SetSpeed(StepperMotor *motor, float rpm)
{
    if (rpm == 0.0f) {
        StepperMotor_Stop(motor);
        return;
    }

    if (rpm < 0.0f) {
        HAL_GPIO_WritePin(motor->dir_port, motor->dir_pin, GPIO_PIN_RESET);
        motor->dir = 0; // 设置为反向
        rpm = -rpm;     // 转为正数计算
    } else {
        HAL_GPIO_WritePin(motor->dir_port, motor->dir_pin, GPIO_PIN_SET);
        motor->dir = 1; // 设置为正向
    }

    /* toggle 模式：每 (ARR+1) 个计数翻转一次 -> 方波周期 = 2*(ARR+1) 个计数
       要 f_out = rpm*PPR/60  ->  ARR+1 = TICK*60/(2*PPR*rpm)
       这里的 30.0f 就是 60/2（已经把 toggle 的 2 倍算进去了） */
    uint32_t period = (uint32_t)((float)MOTOR_TIM_TICK_HZ * 30.0f / (rpm * (float)MOTOR_PULSES_PER_REV));
    if (period < 2U) period = 2U; // 至少 2 个计数，防止 ARR/CCR 变成 0

    motor->htim->Instance->CNT = 0;                                    // 计数归零，新频率立即生效
    __HAL_TIM_SET_AUTORELOAD(motor->htim, period - 1U);                // ARR = 周期-1
    __HAL_TIM_SET_COMPARE(motor->htim, motor->tim_channel, period / 2U); // 50% 占空比

    if (!motor->running)
    {
        motor->running = 1;
        motor->steps_to_go = 0;
        HAL_TIM_OC_Start(motor->htim, motor->tim_channel); // 纯硬件出波，不开中断
    }
}

void StepperMotor_Stop(StepperMotor *motor)
{
    HAL_TIM_OC_Stop_IT(motor->htim, motor->tim_channel); // 关通道+计数器+CC中断，清掉 MoveRel 遗留的中断使能
    motor->running     = 0;
    motor->steps_to_go = 0;
}

/* 本轮「固定调速」不用中断，下面这段是为第 3 步（定长定位）预留的骨架：
   到那一步只要用 HAL_TIM_OC_Start_IT 打开中断，这里就会每半个方波进一次，
   数够 steps_to_go 自动停。注意：不再推进 CCR（硬件方波自己会走）。 */
void StepperMotor_IRQHandler(StepperMotor *motor)
{
    if (motor->htim->Channel != HAL_TIM_ACTIVE_CHANNEL_1) return; // 确保是正确的通道中断

    motor->edge_toggle ^= 1;
    motor->edge_toggle &= 1;

    if (motor->edge_toggle == 1) {
        /* 一个完整脉冲结束：记一步 */
        if (motor->dir == 1) {
            motor->position++;
        } else {
            motor->position--;
        }

        if (motor->steps_to_go > 0) {
            motor->steps_to_go--;
            if (motor->steps_to_go == 0) {
                StepperMotor_Stop(motor);
            }
        }
    }
}

void StepperMotor_MoveRel(StepperMotor *motor, int32_t pulses, float rpm)
{
    StepperMotor_Stop(motor); // 停止当前运动，清除 steps_to_go
    if (pulses == 0 || rpm == 0.0f) return;

    
    if (pulses > 0) {
        HAL_GPIO_WritePin(motor->dir_port, motor->dir_pin, GPIO_PIN_SET);
        motor->dir = 1; // 设置为正向
        motor->steps_to_go = pulses;
    } else {
        HAL_GPIO_WritePin(motor->dir_port, motor->dir_pin, GPIO_PIN_RESET);
        motor->dir = 0; // 设置为反向
        motor->steps_to_go = -pulses;
    }

    motor->target = motor->position + pulses;
    motor->edge_toggle = 0;

    if (rpm < 0.0f) rpm = -rpm;     // 转为正数计算

    /* toggle 模式：每 (ARR+1) 个计数翻转一次 -> 方波周期 = 2*(ARR+1) 个计数
       要 f_out = rpm*PPR/60  ->  ARR+1 = TICK*60/(2*PPR*rpm)
       这里的 30.0f 就是 60/2（已经把 toggle 的 2 倍算进去了） */
    uint32_t period = (uint32_t)((float)MOTOR_TIM_TICK_HZ * 30.0f / (rpm * (float)MOTOR_PULSES_PER_REV));
    if (period < 2U) period = 2U; // 至少 2 个计数，防止 ARR/CCR 变成 0

    motor->htim->Instance->CNT = 0;                                    // 计数归零，新频率立即生效
    __HAL_TIM_SET_AUTORELOAD(motor->htim, period - 1U);                // ARR = 周期-1
    __HAL_TIM_SET_COMPARE(motor->htim, motor->tim_channel, period / 2U); // 50% 占空比

    motor->running = 1;
    HAL_TIM_OC_Start_IT(motor->htim, motor->tim_channel); // 打开比较中断来数步
}

void StepperMotor_MoveAbs(StepperMotor *motor, int32_t target_position, float rpm)
{
    int32_t delta = target_position - motor->position;
    if (delta == 0) return; // 已经在目标位置，无需移动
    StepperMotor_MoveRel(motor, delta, rpm);
}

uint8_t StepperMotor_IsDone(StepperMotor *motor)
{
    return (motor->running == 0);
}


