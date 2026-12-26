#ifndef MOTOR_H
#define MOTOR_H

#include "main.h"

typedef struct{
    TIM_HandleTypeDef   *htim;
    uint32_t             tim_channel;

    GPIO_TypeDef        *dir_port;
    uint16_t             dir_pin;


    volatile int32_t     position;          //当前位置（带正负）
    int32_t              target;            //目标位置（绝对定位用）
    volatile int32_t     steps_to_go;       //还剩多少步要走（中断里减，必须 volatile）

    volatile uint8_t     edge_toggle;       //现在是上升沿还是下降沿（定位时用）
    volatile uint8_t     running;           //转没在转（中断里改，主循环里查）
    volatile uint8_t     dir;               //当前方向（判断 `position` 该加还是该减）
} StepperMotor;

void StepperMotor_Init(StepperMotor *motor, TIM_HandleTypeDef *htim, uint32_t tim_channel, GPIO_TypeDef *dir_port, uint16_t dir_pin);
void StepperMotor_SetSpeed(StepperMotor *motor, float rpm);     //支持负数表示反向
void StepperMotor_Stop(StepperMotor *motor);
void StepperMotor_MoveRel(StepperMotor *motor, int32_t pulses, float rpm); //相对位移
void StepperMotor_MoveAbs(StepperMotor *motor, int32_t target_position, float rpm); //绝对位移
void StepperMotor_IRQHandler(StepperMotor *motor);
uint8_t StepperMotor_IsDone(StepperMotor *motor);

#endif /* MOTOR_H */
